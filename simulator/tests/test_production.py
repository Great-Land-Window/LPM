"""Production workflow and schema compatibility using a virtual clock."""
from pathlib import Path
from types import SimpleNamespace
import unittest

from lpm_api import decode
from simulator.__main__ import handle_input
from . import test_machine as base


class Production(unittest.TestCase):
    setUp = base.MachineTests.setUp
    ask = base.MachineTests.ask
    check = base.MachineTests.check
    advance = base.MachineTests.advance
    ready = base.MachineTests.ready
    load = base.MachineTests.load

    def test_bounds(self):
        for profile, minimum, angle in (("frame", 400, 45), ("sash", 450, -45),
                                        ("doorSash", 500, -45), ("mullion", 350, 0)):
            with self.subTest(profile=profile):
                self.setUp()
                self.ready()
                p = dict(profile=profile, leadingAngleDeg=angle, trailingAngleDeg=-angle)
                self.check("loadAndMeasure", "OUT_OF_RANGE", expectedLengthMm=minimum-.001, **p)
                if angle:
                    self.check("loadAndMeasure", "UNSUPPORTED_CUT", profile=profile,
                               leadingAngleDeg=-angle, trailingAngleDeg=angle)
                self.m.stock_mm = minimum
                self.check("loadAndMeasure", "accepted", expectedLengthMm=minimum, **p)
                self.assertEqual(self.advance(2)[0]["measuredLengthMm"], minimum)
                self.check("drill", "JOB_CHANGED", **dict(base.HOLE, expectedLengthMm=minimum+1))

    def test_target_survives_empty_retry(self):
        self.ready()
        self.m.stock_mm = 1998
        self.m.stock_available = False
        self.check("loadAndMeasure", "accepted", expectedLengthMm=1998, **base.LOAD)
        self.advance(61)
        self.m.stock_mm = 2000
        self.m.stock_available = True
        self.check("resume")
        self.assertEqual(self.advance(4)[0]["measuredLengthMm"], 2000)
        self.assertTrue(self.m.status()["lengthRejected"])
        self.check("drill", "LENGTH_MISMATCH", **base.HOLE)
        self.m.disconnect()
        self.check("resume", "LENGTH_MISMATCH")
        self.check("eject", "accepted", loadId=1)
        self.advance(4)
        self.assertFalse(self.m.status()["lengthRejected"])

    def test_reference_and_reconnect(self):
        self.ready()
        self.load()
        handle_input(SimpleNamespace(machine=self.m), "slip -2")
        self.check("drill", "accepted", **dict(base.HOLE, xMm=1000))
        self.assertEqual(self.advance(6)[0]["result"], "complete")
        self.check("drill", "accepted", **dict(base.HOLE, xMm=1000.001))
        self.advance(.15)
        self.assertEqual(self.m.status()["phase"], "reference")
        self.assertIsNone(self.m.tool)
        self.assertEqual(self.advance(4)[0]["reason"], "TRAILING_MISMATCH")
        self.m.disconnect()
        snapshot = self.m.status()
        self.assertEqual(snapshot["trailingErrorMm"], -2)
        self.assertTrue(snapshot["ejectRequired"])
        self.assertEqual(snapshot["state"], "paused")
        self.check("resume", "EJECT_REQUIRED")
        self.check("eject", "accepted", loadId=1)
        self.assertEqual(self.advance(4)[0]["result"], "complete")
        self.assertNotIn("trailingErrorMm", self.m.status())

    def test_trailing_once_and_clamp_priority(self):
        self.ready()
        self.load()
        self.m.slip_mm = 1
        self.check("findEnd", "accepted", end="trailing")
        self.advance(4)
        self.assertEqual(self.m.pos["x"], 1988.5)
        self.m.slip_mm = 4
        self.check("drill", "accepted", **dict(base.HOLE, xMm=1500))
        self.assertEqual(self.advance(6)[0]["result"], "complete")
        self.advance(11)
        self.check("findEnd", "accepted", end="leading")
        self.advance(4)
        self.check("drill", "accepted", **dict(base.HOLE, xMm=1500))
        self.assertEqual(self.advance(6)[0]["reason"], "CLAMP")
        self.assertIsNone(self.m.load_id)

    def test_io_timing_and_square_reference(self):
        self.ready()
        self.check("loadAndMeasure", "accepted", profile="mullion", leadingAngleDeg=0, trailingAngleDeg=0)
        self.advance(.65)
        self.assertEqual(self.m.status()["beamBlocked"], [True, False, False])
        self.assertEqual(self.m.status()["clampCommandedDown"], [False, True, False, False])
        self.advance(.1)
        self.assertEqual(self.m.status()["beamBlocked"], [True]*3)
        measurement = self.advance(3)[0]
        self.assertEqual(measurement["referenceTravelMm"],
                         dict(beam1Span=2000, beam1To2=200, beam1To3=200))
        self.assertFalse(self.m.status()["beamBlocked"][0])
        self.assertTrue(self.m.clamps[0])
        self.check("eject", "accepted", loadId=1)
        self.advance(.05)
        self.assertEqual(self.m.phase.speed, 1000)
        self.advance(.3)
        self.assertEqual(self.m.phase.speed, 500)
        self.advance(2)
        self.assertEqual(self.m.io(), ([False]*4, [False]*3))

    def test_blocked_checkpoint_and_recovery(self):
        self.ready()
        self.load()
        self.check("eject", "accepted", loadId=1)
        self.m.beam_blocked = True
        self.assertEqual(self.advance(3)[0]["reason"], "BEAM_ORDER")
        self.m.beam_blocked = False
        self.check("acknowledge")
        s = self.m.status()
        self.assertTrue(s["recovering"])
        self.assertEqual(s["state"], "paused")
        self.assertIsNone(s["activeId"])
        self.assertIsNone(s["commandedMm"]["x"])
        self.assertEqual(s["axes"]["z"]["state"], "moving")
        for command in ("startup", "resume"):
            self.check(command, "BUSY")
        self.advance(.51)
        self.assertTrue(self.m.homed)
        self.assertIsNone(self.m.load_id)

    def test_s2_display_only(self):
        self.ready()
        self.check("spindle", tool=2, rpm=99, direction="cw")
        self.assertEqual(self.m.status()["spindleRpm"], [None, 0, None])
        self.assertEqual(self.m.rpm, 99)
        self.check("spindle", tool=2, rpm=100, direction="cw")
        self.assertEqual(self.m.status()["spindleRpm"], [None, 100, None])

    def test_jog_renewal(self):
        self.ready()
        self.m.cfg["motionTimeoutMs"] = 700
        p = dict(axis="x", velocityMmPerSec=10)
        self.check("jogStart", **p)
        self.advance(.4)
        self.check("jogStart", **p)
        self.advance(.4)
        self.assertEqual(self.m.pos["x"], 7)
        self.assertIsNone(self.m.jog)

    def test_failed_geometry_preserves_revision(self):
        from .test_extensions import Extensions
        for p in Extensions.records(self):
            self.check(**p)
        for p in Extensions.records(self, 3):
            if p.get("section") == "layout":
                p["tail2Mm"] = 80  # No lift room after B1, despite valid length.
            self.check(**p, expected="INVALID_CONFIG" if p["cmd"] == "configCommit" else "complete")
        self.assertEqual(self.check("configStatus")["revision"], 2)

    def test_controller_records(self):
        path = Path(__file__).resolve().parents[2]/"controller/tests/synthetic-config.ndjson"
        if not path.exists():
            path = Path(__file__).with_name("schema2.ndjson")
        for modern in (False, True):
            self.setUp()
            for line in path.read_bytes().splitlines():
                p = decode(line)
                del p["id"], p["v"]
                if modern:
                    section = p.get("section")
                    if section == "wheel":
                        p.pop("halfFootprintMm")
                        self.check(**dict(p, safetyMarginMm=0), expected="OUT_OF_RANGE")
                    if section == "eject":
                        p.update(ejectReleaseVelocityMmPerSec=100, ejectReleaseMarginMm=10)
                        self.check(**p, expected="INVALID_FIELDS")
                        del p["ejectAdvanceVelocityMmPerSec"]
                    if section == "clamps":
                        p["exitXmm"] = 400
                    if section == "layout":
                        p["overallHeightMm"] = 79
                        for key in list(p):
                            if "AtBeam" in key:
                                del p[key]
                        self.check(**dict(p, leadingAtBeam1Mm=1), expected="INVALID_FIELDS")
                result = self.check(**p)
            for flag in ("profileHeights", "leadingTipX", "trackedEject", "expectedLoadLength", "continuousX"):
                self.assertTrue(result["features"][flag])
            self.assertEqual(result["profileHeights"]["sash"],
                             dict(heightMm=52, overallHeightMm=79 if modern else None))
            self.assertEqual(result["profileHeights"], self.check("configStatus")["profileHeights"])
