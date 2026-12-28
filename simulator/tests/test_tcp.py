"""Exercise the actual stream, including framing, timers and reconnection."""
import asyncio
from pathlib import Path
from contextlib import redirect_stdout
from io import StringIO
import unittest

from lpm_api import decode, encode
from simulator import demo
from simulator.server import Server
from .test_machine import HOLE, LOAD


class TcpTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.server = Server()
        self.port = await self.server.start(0)
        self.addAsyncCleanup(self.server.close)
        self.reader, self.writer = await self.connect()
        hello = await self.receive()
        self.assertEqual(hello["state"], "unconfigured")
        self.assertEqual(hello["source"], "simulator")

    async def connect(self):
        reader, writer = await asyncio.open_connection("127.0.0.1", self.port)
        self.addAsyncCleanup(writer.close)
        return reader, writer

    async def receive(self, reader=None):
        line = await asyncio.wait_for((reader or self.reader).readline(), 2)
        self.assertTrue(line.endswith(b"\n"))
        return decode(line)

    async def response(self):
        while True:
            msg = await self.receive()
            if "result" in msg:
                return msg

    async def drop(self):
        self.writer.close()
        await self.writer.wait_closed()
        for _ in range(100):
            if self.server.writer is None:
                return
            await asyncio.sleep(.01)
        self.fail("Server failed to notice EOF")

    async def test_split_and_joined_frames_and_periodic_updates(self):
        self.writer.write(b'{"v":1,')
        first = await self.receive()
        self.assertEqual(first["type"], "status")
        self.writer.write(b'"id":1,"cmd":"getPosition"}\r\n{"v":1,"id":2,"cmd":"getPosition"}\n')
        one = await self.receive()
        two = await self.receive()
        self.assertEqual([one["id"], two["id"]], [1, 2])
        second = await self.receive()
        self.assertAlmostEqual(second["sampleTimeMs"] - first["sampleTimeMs"], 1000, delta=150)

    async def test_mast_across_reconnect(self):
        self.writer.write(encode(dict(v=1, id=1, cmd="indicator", pulse="buzzer",
                                      onMs=10000, offMs=500, count=0)))
        self.assertEqual((await self.response())["result"], "complete")
        await self.drop()
        self.reader, self.writer = await self.connect()
        self.assertTrue((await self.receive())["indicator"]["buzzer"])
        self.writer.write(encode(dict(v=1, id=1, cmd="indicator", stopPulse="buzzer")))
        self.assertEqual((await self.response())["result"], "complete")
        self.assertFalse((await self.receive())["indicator"]["buzzer"])

    async def test_schema2_job(self):
        self.server.machine.stock_mm = 500
        for line in Path(__file__).with_name("schema2.ndjson").read_bytes().splitlines():
            self.writer.write(line + b"\n")
            reply = await self.response()
            self.assertEqual(reply["id"], decode(line)["id"])
            self.assertEqual(reply["result"], "complete", reply)
        self.assertTrue(reply["commissioned"])
        for rid, cmd, params in [
                (28, "startup", {}),
                (29, "loadAndMeasure", dict(profile="sash", leadingAngleDeg=0, trailingAngleDeg=0)),
                (30, "drill", dict(HOLE, expectedLengthMm=500, tool=1, spindleRpm=9000, feedMmPerSec=10))]:
            self.writer.write(encode(dict(v=1, id=rid, cmd=cmd, **params)))
            self.assertEqual((await self.response())["result"], "accepted")
            self.assertEqual((await self.response())["result"], "complete")
            if cmd == "startup":
                self.assertEqual(self.server.machine.pos["z"], -5)
        self.writer.write(encode(dict(v=1, id=31, cmd="getPosition")))
        self.assertEqual((await self.response())["commandedMm"]["z"], HOLE["zStartMm"] + .5)

    async def test_invalid_then_valid(self):
        self.writer.write(b'nope\n{"v":2,"id":1,"cmd":"startup"}\n'
                          b'{"v":1,"id":1,"cmd":"startup"}\n{"v":1,"id":2,"cmd":"getPosition"}\n')
        expected = ["INVALID_JSON", "UNSUPPORTED_VERSION", "INVALID_ID", "complete"]
        for key in expected:
            msg = await self.response()
            self.assertEqual(msg.get("reason", msg["result"]), key)
        self.writer.write(b'x' * 513 + b'\n')
        self.assertEqual(await asyncio.wait_for(self.reader.read(), 1), b"")

    async def test_second_client_cannot_displace_first(self):
        other, _ = await self.connect()
        self.assertEqual((await self.receive(other))["reason"], "BUSY")
        self.assertEqual(await asyncio.wait_for(other.read(), 1), b"")
        self.writer.write(encode(dict(v=1, id=1, cmd="indicator", beepMs=25)))
        self.assertEqual((await self.response())["result"], "complete")

    async def test_reconnect_after_trailing_mismatch(self):
        self.server.machine.slip_mm = 2
        for rid, (cmd, params) in enumerate([
                ("configure", {"revision": 1}), ("startup", {}),
                ("loadAndMeasure", dict(LOAD, expectedLengthMm=2000)),
                ("drill", dict(HOLE, xMm=1500))], 1):
            self.writer.write(encode(dict(v=1, id=rid, cmd=cmd, **params)))
            result = await self.response()
            if cmd != "configure":
                self.assertEqual(result["result"], "accepted")
                result = await self.response()
            self.assertEqual(result["id"], rid)
            if cmd == "drill":
                self.assertEqual(result["reason"], "TRAILING_MISMATCH")
            else:
                self.assertEqual(result["result"], "complete")
        await self.drop()
        self.reader, self.writer = await self.connect()
        status = await self.receive()
        self.assertTrue(status["ejectRequired"])
        self.assertEqual(status["trailingErrorMm"], 2)
        self.writer.write(encode(dict(v=1, id=1, cmd="resume")))
        self.assertEqual((await self.response())["reason"], "EJECT_REQUIRED")

    async def test_reconnect_during_drill(self):
        for rid, (cmd, params) in enumerate([
                ("configure", {"revision": 1}), ("startup", {}),
                ("loadAndMeasure", LOAD), ("drill", HOLE)], 1):
            self.writer.write(encode(dict(v=1, id=rid, cmd=cmd, **params)))
            result = await self.response()
            if cmd == "drill":
                self.assertEqual(result["result"], "accepted")
                break
            if result["result"] == "accepted":
                result = await self.response()
            self.assertEqual(result["result"], "complete")
        await self.drop()
        self.reader, self.writer = await self.connect()
        self.assertTrue((await self.receive())["pausePending"])
        self.writer.write(encode(dict(v=1, id=1, cmd="getPosition")))
        self.assertEqual((await self.response())["id"], 1)
        # Phase transitions add snapshots between heartbeats.
        deadline = asyncio.get_running_loop().time() + 7
        while asyncio.get_running_loop().time() < deadline:
            state = await self.receive()
            self.assertEqual(state["type"], "status")
            if state["state"] == "paused":
                break
        self.assertEqual(state["state"], "paused")
        self.assertIsNone(state["activeTool"])
        self.assertEqual(state["commandedMm"]["z"], 5)
        self.writer.write(encode(dict(v=1, id=2, cmd="resume")))
        self.assertEqual((await self.response())["result"], "complete")

    async def test_miscut_demo_requires_operator_eject(self):
        await self.drop()
        self.server.machine.stock_mm = 1998.5
        prompts = []

        def operator(prompt):
            prompts.append(prompt)
            return "Eject"

        log = StringIO()
        with redirect_stdout(log):
            await asyncio.wait_for(asyncio.to_thread(demo.run, self.port, 2000, 1, operator), 8)
        self.assertEqual(len(prompts), 1)
        self.assertNotIn('"cmd":"drill"', log.getvalue())
        self.assertIn('"cmd":"eject"', log.getvalue())
        self.assertIsNone(self.server.machine.load_id)
