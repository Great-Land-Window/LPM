import unittest
from controller.reference_lineal import calibration


def reply(i, span=990):
    return dict(v=1, result="complete", loadId=i, measuredLengthMm=986,
                referenceTravelMm=dict(beam1Span=span, beam1To2=341.55, beam1To3=342.54))


class CalibrationTests(unittest.TestCase):
    def test_scale_and_spacing(self):
        result = calibration([reply(1), reply(2)], 1000, 26, 0.1, -308)
        self.assertEqual(result["proposedCountsPerMm"], 25.74)
        self.assertEqual(result["geometry"], dict(beam1Xmm=-308, beam2Xmm=37, beam3Xmm=38))
        self.assertEqual(result["beam2Minus3Mm"], -1)
        self.assertNotIn("geometry", calibration([reply(1), reply(2)], 1000, 26, 0.1))

    def test_invalid_runs(self):
        for sample in ([], [reply(1)], [reply(1), reply(1)], [reply(1), reply(2, 995)],
                       [reply(1), reply(2, 0)], [reply(1), reply(2, float("nan"))],
                       [reply(1), dict(reply(2), result="failed")]):
            with self.assertRaises(ValueError):
                calibration(sample, 1000, 26, 0.1)
