import asyncio
import unittest

from lpm_api import encode
from lpm_api.check import observe
from lpm_api.diagnostics import validate_status
from simulator.__main__ import handle_input
from simulator.server import Server


class Diagnostics(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.server = Server()
        self.m = self.server.machine
        self.m.bench = True

    def test_version_reporting(self):
        msg = self.m.status()
        for key in ("firmwareVersion", "firmwareBuild", "configSchemaVersion"):
            self.assertIsNone(msg[key])
        self.m.bench = False
        msg = self.m.status()
        self.assertEqual(msg["configSchemaVersion"], 2)
        hardware = dict(msg, source="clearcore", firmwareVersion="0.0.0-dev", firmwareBuild="test")
        validate_status(hardware, "clearcore")
        for change in (dict(firmwareBuild=""), dict(configSchemaVersion=True)):
            with self.assertRaises(ValueError):
                validate_status(dict(hardware, **change), "clearcore")
        for key in ("firmwareVersion", "firmwareBuild", "configSchemaVersion"):
            del hardware[key]
        validate_status(hardware, "clearcore")

    async def test_bench(self):
        self.m.request(dict(v=1, id=1, cmd="startup"), self.m.now)
        self.assertEqual(self.m.take_events()[0]["reason"], "READ_ONLY")
        self.m.request(dict(v=1, id=2, cmd="getPosition"), self.m.now)
        self.assertEqual(self.m.take_events()[0]["result"], "complete")
        for line in ("mv ?", "ccio down", "alarms 01?", "estop on"):
            handle_input(self.server, line)
        d = self.m.status()["diagnostics"]
        self.assertIsNone(d["pressureMv"])
        self.assertFalse(d["ccioLink"])
        self.assertFalse(d["estopInput"])
        self.assertEqual(d["spindleAlarmInput"], [False, True, None])
        validate_status(self.m.status(), "simulator", True, True)

    async def test_reject_bad_samples(self):
        for change in (dict(source="clearcore"), dict(readOnly=False),
                       dict(beamBlocked=[0, 1, 1]), dict(diagnostics=None),
                       dict(sampleTimeMs=True), dict(v=2)):
            with self.assertRaises(ValueError):
                validate_status(dict(self.m.status(), **change), "simulator", True, True)
        self.m.bench = False
        validate_status(self.m.status(), "simulator")
        with self.assertRaises(ValueError):
            validate_status(self.m.status(), "simulator", diagnostics=True)

    async def test_live_check(self):
        port = await self.server.start(0)
        self.addAsyncCleanup(self.server.close)
        count, gap = await observe("127.0.0.1", port, "simulator", 2, 1.8, True, True, lambda _: None)
        self.assertGreaterEqual(count, 2)
        self.assertLess(gap, 1.8)

    async def test_receive_only(self):
        received = asyncio.get_running_loop().create_future()

        async def peer(reader, writer):
            line = encode(self.m.status())
            writer.write(line[:7])
            await asyncio.sleep(.01)
            writer.write(line[7:])
            received.set_result(await reader.read())
            writer.close()

        listener = await asyncio.start_server(peer, "127.0.0.1", 0)
        async with listener:
            with self.assertRaises(asyncio.TimeoutError):
                await observe("127.0.0.1", listener.sockets[0].getsockname()[1],
                              "simulator", 2, .15, emit=lambda _: None)
            self.assertEqual(await asyncio.wait_for(received, 1), b"")
