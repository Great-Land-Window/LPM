from pathlib import Path
import re
import unittest

from lpm_api import decode, encode, MAX_REQUEST, Rejected
from simulator.machine import Machine


LOAD = dict(profile="frame", leadingAngleDeg=45, trailingAngleDeg=-45)
HOLE = dict(loadId=1, expectedLengthMm=2000, tool=2, xMm=250, yMm=32.5,
            zStartMm=5, zStopMm=22, spindleRpm=18000, feedMmPerSec=12)


class MachineTests(unittest.TestCase):
    def setUp(self):
        self.m = Machine()
        self.seq = 0

    def ask(self, cmd, **fields):
        self.seq += 1
        self.m.request(dict(v=1, id=self.seq, cmd=cmd, **fields), self.m.now)
        return self.m.take_events()

    def check(self, cmd, expected="complete", **fields):
        events = self.ask(cmd, **fields)
        result, = [e for e in events if e.get("id") == self.seq]
        self.assertEqual(result.get("reason", result["result"]), expected, events)
        return result

    def advance(self, seconds):
        self.m.tick(self.m.now + seconds)
        return self.m.take_events()

    def ready(self, **fields):
        self.check("configure", revision=1, **fields)
        self.check("startup", "accepted")
        self.assertEqual(self.advance(.5)[0]["result"], "complete")

    def test_pneumatic_outputs(self):
        cmd = "pneumaticTest"
        self.check(cmd, "INVALID_FIELDS", output=True, on=True)
        self.check(cmd, "INVALID_FIELDS", output=1, on=1)
        self.check(cmd, "OUT_OF_RANGE", output=10, on=True)
        for n in range(1, 10):
            self.check(cmd, output=n, on=True)
        self.assertEqual(self.m.status()[cmd], [True]*9)
        self.check(cmd, output=8, on=False)
        self.advance(2)
        self.check(cmd, output=0, on=True)
        self.advance(2)
        self.assertEqual(self.m.status()[cmd], [True]*7+[False, True])
        self.check("startup", "BUSY")
        self.advance(1)
        self.check(cmd, output=0, on=True)
        self.assertFalse(any(self.m.status()[cmd]))
        self.check(cmd, output=9, on=True)
        self.m.disconnect()
        self.assertFalse(any(self.m.status()[cmd]))
        self.ready()
        self.check(cmd, output=3, on=True)
        self.check(cmd, output=0, on=False)
        self.load()
        self.check(cmd, "LOADED", output=3, on=True)

    def load(self, length=2000):
        self.m.stock_mm = length
        self.check("loadAndMeasure", "accepted", **LOAD)
        event, = self.advance(4)
        self.assertEqual(event["measuredLengthMm"], length)
        return event["loadId"]

    def test_examples_from_spec(self):
        path = Path(__file__).resolve().parents[2] / "docs/ethernet-api.md"
        example = re.search(r"```json\n(.*?)\n```", path.read_text(), re.S).group(1)
        for line in example.splitlines():
            request = decode(line.encode())
            self.assertLessEqual(len(encode(request, MAX_REQUEST)), MAX_REQUEST)
            self.m.request(request, self.m.now)
            events = self.advance(8)
            self.assertEqual(events[-1]["id"], request["id"])
            self.assertEqual(events[-1]["result"], "complete", events)
        self.assertIsNone(self.m.load_id)

    def test_documented_status_matches_machine(self):
        path = Path(__file__).resolve().parents[2] / "docs/ethernet-api.md"
        blocks = re.findall(r"```json\n(.*?)\n```", path.read_text(), re.S)
        snapshot = decode(blocks[-1].encode())
        self.ready()
        self.load()
        self.check("drill", "accepted", **HOLE)
        self.advance(4)
        self.assertEqual(self.m.status(), snapshot)

    def test_contract_rejects_invalid_frames(self):
        for blob in [b'[]', b'{"v":1,"v":1}', b'{"x":NaN}', b'{"v":1e500}',
                     b'{"x":Infinity}', b'\xff', b'{', b'[' * 500]:
            with self.assertRaises(Rejected, msg=blob):
                decode(blob)
        with self.assertRaises(Rejected):
            encode({"x": "a" * 512}, MAX_REQUEST)

    def test_configuration_is_atomic_and_startup_explicit(self):
        self.check("startup", "NOT_CONFIGURED")
        self.check("configure", revision=3)
        self.check("configure", "STALE_REVISION", revision=2)
        self.check("configure", "OUT_OF_RANGE", revision=4, spindleIdleMs=0)
        self.assertEqual(self.m.revision, 3)
        self.check("move", "NOT_HOMED", axis="X", positionMm=20)
        self.assertEqual(self.check("getPosition")["commandedMm"]["x"], None)
        self.check("configure", "INVALID_FIELDS", revision=True)
        self.check("indicator", "INVALID_FIELDS", beepMs=True)
        self.check("indicator", "INVALID_FIELDS", buzzer=True)
        self.check("unknown", "UNKNOWN_COMMAND")

    def test_position_before_during_after_measurement(self):
        self.ready()
        self.check("drill", "NO_LOAD", **HOLE)
        self.check("loadAndMeasure", "accepted", **LOAD)
        self.advance(1)
        pos = self.check("getPosition")
        self.assertGreater(pos["lineal"]["leadingXmm"], 0)
        self.assertIsNone(pos["lineal"]["trailingXmm"])
        self.assertIsNone(pos["lineal"]["measuredLengthMm"])
        self.check("drill", "BUSY", **HOLE)
        self.advance(2)
        pos = self.check("getPosition")
        self.assertEqual(pos["lineal"], dict(leadingXmm=1777.5, trailingXmm=-222.5, measuredLengthMm=2000))
        self.check("findEnd", "accepted", end="leading")
        self.advance(3)
        self.assertEqual(self.m.status()["lineal"]["trailingXmm"], -1963.5)
        self.check("findEnd", "accepted", end="trailing")
        self.advance(3)
        self.assertEqual(self.m.status()["lineal"]["trailingXmm"], -11.5)

    def test_job_tolerance_and_stale_load(self):
        for measured in [1999, 2001, 1998.99, 2001.01]:
            with self.subTest(measured=measured):
                self.setUp()
                self.ready()
                self.load(measured)
                if abs(measured - 2000) <= 1:
                    self.check("drill", "accepted", **HOLE)
                    self.advance(6)
                else:
                    self.check("drill", "LENGTH_MISMATCH", **HOLE)
                    self.assertTrue(self.m.status()["lengthRejected"])
                    self.advance(15)
                    self.assertIsNone(self.m.tool)
                    self.check("drill", "LENGTH_MISMATCH", **dict(HOLE, expectedLengthMm=measured))
                self.check("eject", "accepted", loadId=1)
                self.advance(4)
                self.assertIsNone(self.m.length)
                self.assertEqual(self.load(), 2)
                self.check("drill", "WRONG_LOAD", **HOLE)

    def test_custom_tolerance_and_profile_limits(self):
        self.ready(lengthToleranceMm=.1)
        self.check("loadAndMeasure", "UNSUPPORTED_CUT", **dict(LOAD, profile="doorSash"))
        self.check("loadAndMeasure", "UNSUPPORTED_CUT", **dict(LOAD, leadingAngleDeg=30))
        self.load(2000.1)
        self.check("drill", "accepted", **HOLE)
        self.advance(6)
        self.check("drill", "JOB_CHANGED", **dict(HOLE, expectedLengthMm=2100))
        self.check("eject", "accepted", loadId=1)
        self.advance(4)
        self.m.stock_mm = 399
        self.check("loadAndMeasure", "accepted", **LOAD)
        self.assertEqual(self.advance(2)[0]["reason"], "STOCK_LIMIT")
        self.assertEqual(self.m.fault, "STOCK_LIMIT")

    def test_drill_preview_follows_tip_to_depth_and_back(self):
        self.ready()
        self.assertEqual(self.m.status()["commandedMm"]["z"], -5)
        self.load()
        self.check("drill", "accepted", **HOLE)
        self.advance(2.5)
        self.assertEqual(self.m.status()["zMotion"],
                         dict(velocityMmPerSec=HOLE["feedMmPerSec"], targetZmm=HOLE["zStopMm"]))
        self.advance(self.m.started + self.m.phase.seconds - self.m.now + .01)
        retract = self.m.status()["zMotion"]
        self.assertLess(retract["velocityMmPerSec"], 0)
        self.assertEqual(retract["targetZmm"], HOLE["zStartMm"])
        self.advance(1)
        self.assertNotIn("zMotion", self.m.status())
        self.assertEqual(self.m.status()["commandedMm"]["z"], HOLE["zStartMm"])

    def test_preview_motion_is_signed_and_hides_unmeasured_target(self):
        self.ready()
        self.check("loadAndMeasure", "accepted", **LOAD)
        self.assertNotIn("linealMotion", self.m.status())
        self.advance(.75)
        speed = self.m.cfg["axes"]["x"]["speedMmPerSec"]
        self.assertEqual(self.m.status()["linealMotion"],
                         dict(velocityMmPerSec=speed, targetLeadingXmm=None))
        self.advance(3)
        self.assertNotIn("linealMotion", self.m.status())
        self.check("drill", "accepted", **HOLE)
        self.advance(.5)
        self.assertEqual(self.m.status()["linealMotion"],
                         dict(velocityMmPerSec=-speed, targetLeadingXmm=HOLE["xMm"]))
        self.advance(2)
        self.assertNotIn("linealMotion", self.m.status())
        self.advance(3)
        self.check("eject", "accepted", loadId=1)
        self.advance(.2)
        self.assertEqual(self.m.status()["linealMotion"]["velocityMmPerSec"], speed)
        self.advance(4)
        self.assertNotIn("linealMotion", self.m.status())

    def test_pause_and_resume(self):
        self.ready()
        self.load()
        self.check("drill", "accepted", **HOLE)
        hole_id = self.seq
        self.advance(2.5)
        self.assertEqual(self.m.phase.name, "feed")
        self.check("pause", "accepted")
        self.assertTrue(self.m.status()["pausePending"])
        self.check("resume", "BUSY")
        events = self.advance(4)
        self.assertEqual([e["id"] for e in events], [hole_id, hole_id + 1])
        self.assertEqual(self.m.pos["z"], HOLE["zStartMm"])
        self.assertEqual(self.m.status()["state"], "paused")
        self.assertIsNone(self.m.tool)
        self.check("drill", "PAUSED", **HOLE)
        self.check("resume")
        self.assertEqual(self.m.status()["state"], "idle")
        self.check("drill", "accepted", **HOLE)

    def test_pause_jog_requires_new_hold(self):
        self.ready()
        self.check("jogStart", axis="x", velocityMmPerSec=15)
        self.advance(.1)
        self.check("pause")
        self.check("jogStart", "PAUSED", axis="x", velocityMmPerSec=15)
        self.check("resume")
        self.advance(1)
        self.assertAlmostEqual(self.m.pos["x"], 1.5)

    def test_pause_every_finite_operation(self):
        self.check("configure", revision=1)
        for cmd, params in [
                ("startup", {}),
                ("move", dict(axis="y", deltaMm=100)),
                ("loadAndMeasure", LOAD),
                ("findEnd", dict(end="leading")),
                ("eject", dict(loadId=1))]:
            self.check(cmd, "accepted", **params)
            active = self.seq
            self.check("pause", "accepted")
            self.assertTrue(self.m.status()["pausePending"])
            self.check("pause", "BUSY")
            events = self.advance(10)
            self.assertEqual([(e["id"], e["result"]) for e in events],
                             [(active, "complete"), (active+1, "complete")])
            self.assertEqual(self.m.status()["state"], "paused")
            self.assertFalse(self.m.status()["pausePending"])
            self.check("resume")
            self.assertEqual(self.m.status()["state"], "idle")

    def test_disconnect_finishes_one_hole_unless_faulted(self):
        self.ready()
        self.load()
        self.check("drill", "accepted", **HOLE)
        self.advance(2.5)
        self.m.disconnect()
        self.assertEqual(self.advance(3), [])
        self.assertTrue(self.m.paused)
        self.check("resume")
        self.check("drill", "accepted", **HOLE)
        self.m.disconnect()
        self.m.set_inputs(estop=True)
        self.assertTrue(self.m.status()["indicator"]["red"])
        self.assertIsNone(self.m.length)
        self.assertIsNone(self.m.tool)
        self.check("acknowledge", "CAUSE_ACTIVE")
        self.m.set_inputs(estop=False)
        self.check("drill", "FAULT", **HOLE)
        self.check("acknowledge")
        self.advance(.51)
        self.check("drill", "NO_LOAD", **HOLE)

    def test_stop_priority_and_cancellation(self):
        self.ready()
        self.load()
        self.check("drill", "accepted", **HOLE)
        self.check("pause", "accepted")
        self.check("cancel", "accepted")
        self.m.set_inputs(pressure=30)
        events = self.m.take_events()
        self.assertEqual([e["result"] for e in events if "id" in e], ["failed"]*3)
        self.assertEqual(self.m.fault, "LOW_PRESSURE")
        self.check("acknowledge", "CAUSE_ACTIVE")
        self.m.set_inputs(pressure=50)
        self.check("acknowledge", "CAUSE_ACTIVE")
        self.advance(.11)
        self.check("acknowledge")
        self.advance(.51)
        self.check("eject", "NO_LOAD", loadId=1)

    def test_spindle_reuse_idle_timer_and_switch(self):
        self.ready()
        self.load()
        self.check("drill", "accepted", **dict(HOLE, feedMmPerSec=1))
        self.advance(12)
        self.assertEqual(self.m.phase.name, "feed")
        self.assertEqual(self.m.tool, 2)
        self.advance(9)
        self.assertEqual(self.m.status()["spindleRpm"], [None, 18000, None])
        self.advance(self.m.spindle_deadline - self.m.now - .25)
        self.check("getPosition")
        self.check("drill", "accepted", **HOLE)
        self.assertEqual(self.m.tool, 2)
        self.advance(2)
        self.assertEqual(self.m.tool, 2)
        self.check("drill", "accepted", **dict(HOLE, tool=3))
        self.assertIsNone(self.m.tool)
        self.advance(3)
        self.assertEqual(self.m.tool, 3)
        self.advance(10)
        self.assertIsNone(self.m.tool)
        self.assertEqual(self.m.load_id, 1)

    def test_motion_jog_and_spindle_exclusion(self):
        self.ready()
        self.check("move", "OUT_OF_RANGE", axis="X", positionMm=0, speedMmPerSec=1001)
        self.check("move", "INVALID_FIELDS", axis="y", positionMm=2, deltaMm=1)
        self.check("move", "accepted", axis="Y", deltaMm=20, speedMmPerSec=10)
        self.advance(1)
        self.assertEqual(self.check("getPosition")["commandedMm"]["y"], 10)
        self.advance(1)
        self.check("jogStart", axis="y", velocityMmPerSec=-10)
        self.check("spindle", "BUSY", tool=1, rpm=3000, direction="cw")
        self.advance(.25)
        self.check("jogStart", axis="y", velocityMmPerSec=-10)
        self.advance(1)
        self.assertIsNone(self.m.jog)
        self.assertEqual(self.m.pos["y"], 12.5)
        self.check("spindle", tool=1, rpm=3000, direction="ccw")
        self.check("jogStart", "SPINDLE_ACTIVE", axis="y", velocityMmPerSec=10)
        self.check("spindle", tool=1, rpm=0)
        self.check("jogStart", axis="y", velocityMmPerSec=10)
        self.check("jogStop")
        self.assertIsNone(self.m.jog)

    def test_motion_timeout_and_idle_time_jump(self):
        self.ready()
        self.check("move", "accepted", axis="y", positionMm=100, speedMmPerSec=.1)
        self.assertEqual(self.advance(121)[0]["reason"], "TIMEOUT")
        self.check("acknowledge")
        self.advance(.51)
        self.load()
        self.check("drill", "accepted", **HOLE)
        self.assertEqual(self.advance(30)[0]["result"], "complete")
        self.assertIsNone(self.m.tool)
        self.assertEqual(self.m.load_id, 1)

    def test_configured_timer_and_limits(self):
        self.ready(spindleIdleMs=1000)
        self.check("spindle", tool=2, rpm=9000, direction="cw")
        self.advance(.999)
        self.assertEqual(self.m.tool, 2)
        self.advance(.002)
        self.assertIsNone(self.m.tool)
        self.load()
        for key, value in (("spindleRpm", 25000), ("zStopMm", 5), ("tool", 4),
                           ("xMm", 2001), ("feedMmPerSec", 0)):
            self.check("drill", "OUT_OF_RANGE", **dict(HOLE, **{key: value}))
        self.assertIsNone(self.m.tool)
        self.assertIsNone(self.m.cmd)

    def test_independent_mast_pulses(self):
        self.check("indicator", green=True)
        self.check("indicator", pulse="yellow", onMs=250, offMs=750, count=0)
        self.check("indicator", pulse="buzzer", onMs=100, offMs=100, count=2)
        for t, yellow, buzzer in [(0, True, True), (.1, True, False), (.2, True, True),
                                  (.25, False, True), (.3, False, False), (1, True, False)]:
            self.m.tick(t)
            self.assertEqual(self.m.status()["indicator"],
                             dict(red=False, green=True, yellow=yellow, buzzer=buzzer))
        self.m.disconnect()
        self.advance(600)
        self.assertTrue(self.m.status()["indicator"]["yellow"])
        self.check("indicator", stopPulse="yellow")
        self.advance(1)
        self.assertFalse(self.m.status()["indicator"]["yellow"])

    def test_mast_replacement_and_fault_priority(self):
        timing = dict(onMs=100, offMs=100, count=0)
        for output in ("green", "buzzer", "red"):
            self.check("indicator", pulse=output, **timing)
        self.advance(.15)
        self.check("indicator", pulse="green", **timing)
        self.assertTrue(self.m.status()["indicator"]["green"])
        self.check("indicator", green=True, beepMs=10)
        self.advance(.1)
        self.assertFalse(self.m.status()["indicator"]["buzzer"])
        self.assertTrue(self.m.status()["indicator"]["green"])
        self.m.set_inputs(estop=True)
        self.check("indicator", "FAULT", pulse="red", **timing)
        self.advance(.1)
        self.assertTrue(self.m.status()["indicator"]["red"])
        self.m.set_inputs(estop=False)
        self.check("acknowledge")
        self.advance(.51)
        self.advance(.1)
        self.assertFalse(self.m.status()["indicator"]["red"])

    def test_mast_validation(self):
        valid = dict(pulse="green", onMs=1, offMs=60000, count=65535)
        self.check("indicator", **valid)
        for change in (dict(onMs=0), dict(offMs=60001), dict(count=-1), dict(count=65536)):
            self.check("indicator", "OUT_OF_RANGE", **{**valid, **change})
        for change in (dict(count=False), dict(onMs=1.0), dict(pulse="blue"),
                       dict(stopPulse="green"), dict(green=False), dict(beepMs=10)):
            self.check("indicator", "INVALID_FIELDS", **{**valid, **change})
        self.check("indicator", "INVALID_FIELDS", pulse="red", onMs=1, offMs=1)
        self.check("indicator", "INVALID_FIELDS", stopPulse="all")
        self.check("indicator", "INVALID_FIELDS", count=0)
        self.assertTrue(self.m.status()["indicator"]["green"])

    def test_beep_lifetime(self):
        self.check("indicator", green=True, beepMs=250)
        self.m.disconnect()
        self.advance(.24)
        self.assertTrue(self.m.status()["indicator"]["buzzer"])
        self.advance(.01)
        self.assertFalse(self.m.status()["indicator"]["buzzer"])
        self.assertTrue(self.m.status()["indicator"]["green"])
        self.m.set_inputs(pressure=20)
        self.check("indicator", red=False)
        self.assertTrue(self.m.status()["indicator"]["red"])
