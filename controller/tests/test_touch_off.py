import unittest
from controller.touch_off import proposal, wizard


class TouchTests(unittest.TestCase):
    def test_trailing_negative_side_and_reference_length(self):
        data = dict(x=[12, 12], y=[1, 1], z=[-2, -2])
        result = proposal(3, 4, "trailing", 0, "-", "length", -1.5, 0, data)
        self.assertEqual(result["proposed"], dict(offsetXmm=10, offsetYmm=3,
                                                 offsetZmm=-0.5, toolLengthOffsetMm=-1.5))

    def test_datum_and_invalid_inputs(self):
        data = dict(x=[-2, -2.01], y=[7, 7], z=[1, 1])
        def check(diameter=4, tol=0.01):
            return proposal(2, diameter, "leading", 5, "+", "mount", 2, tol, data)
        self.assertEqual(check()["proposed"]["offsetXmm"], 0)
        self.assertEqual(check()["measuredCenterXmm"], -0.005)
        for diameter in (0, -1, 5, "nan", "inf"):
            with self.assertRaises(ValueError):
                check(diameter)
        with self.assertRaises(ValueError):
            check(tol=0.009)

    def run_script(self, refuse=False):
        inputs = iter(["1", "frame", "leading", "5", "+", "4", "mount", "2", "0.01",
                       "0.5", "LOAD"] + [item for a in "xyz" for item in
                       [a+" 0.1", "touch", a+" -0.1", a+" 0.1", "touch"]])
        self.commands = []
        def request(cmd, **fields):
            self.commands.append(cmd)
            if cmd == "loadAndMeasure":
                self.assertEqual(fields, dict(profile="frame", leadingAngleDeg=0, trailingAngleDeg=0))
                return dict(result="complete", loadId=7, measuredLengthMm=500)
            if cmd == "move":
                self.assertEqual((fields["loadId"], fields["tool"], fields["speedMmPerSec"]), (7, 1, 0.5))
                return dict(result="rejected" if refuse else "complete", reason="NOT_CONFIGURED")
            self.assertEqual(cmd, "getPosition")
            return dict(result="complete", lineal=dict(measuredLengthMm=500, leadingXmm=21),
                        commandedMm=dict(x=500, y=8, z=-1))
        return wizard(request, lambda _: next(inputs))

    def test_guided_capture(self):
        result = self.run_script()
        self.assertTrue(result["reviewOnly"])
        self.assertEqual(result["proposed"], dict(offsetXmm=23, offsetYmm=1,
                                                 offsetZmm=2, toolLengthOffsetMm=-3))
        self.assertEqual(self.commands.count("getPosition"), 6)

    def test_no_replay(self):
        with self.assertRaisesRegex(ValueError, "NOT_CONFIGURED"):
            self.run_script(True)
        self.assertEqual(self.commands, ["loadAndMeasure", "move"])
