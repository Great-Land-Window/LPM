from pathlib import Path
from types import SimpleNamespace
import unittest

from lpm_api import decode, encode, MAX_REQUEST
from simulator.__main__ import handle_input
from . import test_machine as base


class Extensions(unittest.TestCase):
    setUp = base.MachineTests.setUp
    ask = base.MachineTests.ask
    check = base.MachineTests.check
    advance = base.MachineTests.advance
    ready = base.MachineTests.ready
    load = base.MachineTests.load

    def test_empty_pause_and_retry(self):
        self.ready()
        self.m.stock_available = False
        rid = self.check("loadAndMeasure", "accepted", **base.LOAD)["id"]
        pause = self.check("pause", "accepted")["id"]
        final, status = self.advance(60)
        self.assertEqual(final["id"], pause)
        self.assertEqual((status["activeId"], status["state"], status["phase"]),
                         (rid, "paused", "awaitStock"))
        self.advance(180)
        self.m.beam_blocked = True
        self.check("resume", "CAUSE_ACTIVE")
        self.m.beam_blocked = False
        self.check("resume")
        self.advance(60)
        self.assertTrue(self.m.retry_hold)
        self.m.stock_available = True
        self.check("resume")
        self.assertEqual(self.advance(4)[0]["id"], rid)
        self.assertEqual(self.m.length, 2000)

    def test_empty_cancel_and_disconnect(self):
        self.ready()
        self.m.stock_available = False
        for action in ("cancel", "disconnect"):
            self.check("loadAndMeasure", "accepted", **base.LOAD)
            self.advance(60)
            if action == "cancel":
                self.assertEqual([e["result"] for e in self.ask(action)], ["cancelled", "complete"])
            else:
                self.m.disconnect()
                self.assertIsNone(self.m.status()["activeId"])
                self.check("resume")
            self.assertIsNone(self.m.fault)
            self.assertIsNone(self.m.cmd)

    def test_eject_only(self):
        self.ready()
        self.load()
        self.check("pause")
        self.check("cancel")
        self.assertTrue(self.m.status()["ejectRequired"])
        self.m.disconnect()
        self.check("resume", "EJECT_REQUIRED")
        self.check("drill", "EJECT_REQUIRED", **base.HOLE)
        self.check("eject", "accepted", loadId=1)
        self.advance(5)
        self.assertFalse(self.m.cancelled)

    def test_disconnected_job_requires_resume(self):
        self.ready()
        self.load()
        self.m.disconnect()
        self.check("cancel", "PAUSED")
        self.check("resume")

    def test_jog_test(self):
        self.ready()
        jog = dict(axis="y", velocityMmPerSec=1, spindleTest=True)
        self.check("jogStart", "BUSY", **jog)
        for action in ("lease", "pause", "spindle", "jogStop", "cancel", "disconnect"):
            self.check("spindle", tool=1, rpm=5000, direction="cw")
            self.check("jogStart", "BUSY", **jog)
            self.advance(.3)
            self.check("jogStart", **jog)
            self.advance(.2)
            self.check("jogStart", **jog)
            self.check("jogStart", "SPINDLE_ACTIVE", axis="y", velocityMmPerSec=1)
            if action == "lease":
                self.advance(.51)
            elif action == "disconnect":
                self.m.disconnect()
            elif action == "spindle":
                self.check(action, tool=1, rpm=0)
            else:
                self.check(action)
            self.assertIsNone(self.m.jog)
            self.assertIsNone(self.m.tool)
            if action == "pause":
                self.check("resume")

    def test_touch(self):
        self.ready()
        self.assertEqual(self.m.pos["z"], -5)
        self.check("loadAndMeasure", "accepted", profile="frame", leadingAngleDeg=0, trailingAngleDeg=0)
        self.advance(4)
        move = dict(axis="x", deltaMm=-.5, speedMmPerSec=1, loadId=1, tool=2)
        self.check("move", "OUT_OF_RANGE", **dict(move, deltaMm=2))
        self.check("move", "accepted", **move)
        self.advance(1)
        self.assertEqual(self.check("getPosition")["lineal"]["leadingXmm"], 1802.5)
        self.check("drill", "JOB_CHANGED", **base.HOLE)
        self.check("findEnd", "JOB_CHANGED", end="leading")
        self.check("move", "accepted", **move)
        self.ask("cancel")
        self.assertIsNone(self.m.load_id)
        self.assertEqual(self.m.fault, "INTERRUPTED")

    def test_io(self):
        handle_input(SimpleNamespace(machine=self.m), "io 10?0 011")
        self.assertEqual(self.m.status()["clampCommandedDown"], [True, False, None, False])
        self.assertEqual(self.m.status()["beamBlocked"], [False, True, True])
        self.m.trip("ESTOP")
        self.assertEqual(self.m.status()["beamBlocked"], [None]*3)
        self.assertEqual(self.m.status()["clampCommandedDown"], [None]*4)

    def records(self, revision=2):
        for line in Path(__file__).with_name("schema2.ndjson").read_bytes().splitlines():
            record = decode(line)
            encode(record, MAX_REQUEST)
            del record["v"], record["id"]
            record["revision"] = revision
            yield record

    def test_continuous_feed_schema(self):
        self.assertTrue(self.check("configStatus")["features"]["continuousX"])
        for record in self.records():
            if record.get("axis") == "x":
                record.update(minPositionMm=-1, maxPositionMm=1)
            if record.get("axis") in ("y", "z"):
                missing = record.copy()
                del missing["minPositionMm"]
                self.check(**missing, expected="INVALID_FIELDS")
            self.check(**record)
        self.assertGreater(self.m.cfg["axes"]["x"]["maxMm"], 1000)

    def test_transfer(self):
        self.assertIsNone(self.check("configStatus")["revision"])
        begin, *sets, commit = self.records()
        self.check(**begin)
        self.check(**begin, expected="BUSY")
        self.check("getPosition")
        self.check(**commit, expected="CONFIG_INCOMPLETE")
        self.check(**sets[1], expected="CONFIG_ORDER")
        self.check(**dict(sets[0], enableIndicators=1), expected="INVALID_FIELDS")
        for record in sets:
            if record["section"] == "tool" and record["tool"] == 1:
                record["toolLengthOffsetMm"] = -2
            self.check(**record)
        self.assertTrue(self.check(**commit)["commissioned"])
        self.assertEqual(self.m.cfg["clearanceMm"], -6)
        self.check("configure", revision=3)
        self.assertEqual(self.check("configStatus")["physicalRevision"], 2)
        self.check(**begin, expected="STALE_REVISION")
        for record in self.records(4):
            if record.get("section") == "startup":
                record["zClearanceMm"] = 0
            self.check(**record, expected="INVALID_CONFIG" if record["cmd"]=="configCommit" else "complete")
        self.assertEqual(self.check("configStatus")["revision"], 3)
        self.assertEqual(self.m.cfg["clearanceMm"], -6)

    def test_staging_timeout_and_lock(self):
        begin = next(self.records())
        for action in ("timeout", "disconnect", "abort", "beam"):
            self.check(**begin)
            if action == "timeout":
                self.advance(29)
                self.check("configStatus")
                self.advance(1)
            elif action == "disconnect":
                self.m.disconnect()
            elif action == "beam":
                self.m.beam_blocked = True
                self.advance(.1)
                self.m.beam_blocked = False
            else:
                self.check("configAbort", revision=2)
            self.check("configCommit", "NO_TRANSFER", revision=2)
        self.m.approve_config = False
        for record in self.records():
            self.check(**record)
        self.assertFalse(self.check("configStatus")["commissioned"])
        self.check("startup", "NOT_CONFIGURED")

    def test_wrong_tool_rpm_and_idle_expiry(self):
        for record in self.records():
            self.check(**record)
        self.check("configure", revision=3, spindleIdleMs=500)
        self.check("startup", "accepted")
        self.advance(.5)
        self.check("spindle", "OUT_OF_RANGE", tool=1, rpm=18000, direction="cw")
        self.check("spindle", tool=1, rpm=9000, direction="cw")
        self.advance(.3)
        self.check("jogStart", axis="x", velocityMmPerSec=1, spindleTest=True)
        self.advance(.25)
        self.assertIsNone(self.m.tool)
        self.assertIsNone(self.m.jog)

    def test_schema_matches_controller_when_present(self):
        path = Path(__file__).with_name("schema2.ndjson")
        controller = path.parents[2] / "controller/tests/synthetic-config.ndjson"
        if not controller.exists():
            self.skipTest("controller fixture unavailable")
        self.assertEqual(path.read_bytes().splitlines(), controller.read_bytes().splitlines())

    def test_cancel_finishes_hole(self):
        self.ready()
        self.load()
        drill = self.check("drill", "accepted", **base.HOLE)["id"]
        pause = self.check("pause", "accepted")["id"]
        cancel = self.check("cancel", "accepted")["id"]
        self.assertTrue(self.m.status()["cancelPending"])
        self.check("cancel", "BUSY")
        self.assertEqual([e["id"] for e in self.advance(6)], [drill, pause, cancel])
        self.assertTrue(self.m.paused and self.m.cancelled)
        self.assertEqual(self.m.pos["z"], base.HOLE["zStartMm"])
        self.assertIsNone(self.m.tool)
        self.check("resume", "EJECT_REQUIRED")

    def test_cancel_disconnect(self):
        self.ready()
        self.load()
        self.check("drill", "accepted", **base.HOLE)
        self.check("cancel", "accepted")
        self.m.disconnect()
        self.assertEqual(self.advance(6), [])
        self.check("resume", "EJECT_REQUIRED")
        self.check("eject", "accepted", loadId=1)
