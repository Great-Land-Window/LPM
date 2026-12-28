"""Calculate review-only X calibration from square loadAndMeasure completions."""
import argparse
import json
import math
from pathlib import Path
from statistics import mean


def number(v):
    if type(v) not in (int, float) or not math.isfinite(v):
        raise ValueError("Expected a finite measurement")
    return v


def calibration(replies, length_mm, counts_per_mm, spread_mm, beam1_x_mm=None):
    """One known lineal, unchanged configuration, rightward feed. No machine writes."""
    length, scale, spread = map(number, (length_mm, counts_per_mm, spread_mm))
    if length <= 0 or scale <= 0 or spread < 0:
        raise ValueError("Check length, X scale and allowed repeat spread")
    spans, pairs, ids = [], [], set()
    for r in replies:
        if (r.get("v") != 1 or r.get("result") != "complete" or
                type(r.get("loadId")) is not int or r["loadId"] <= 0 or r["loadId"] in ids):
            raise ValueError("Provide distinct, successful loads from one controller session")
        ids.add(r["loadId"])
        travel = r["referenceTravelMm"]
        span, b2, b3 = (number(travel[k]) for k in ("beam1Span", "beam1To2", "beam1To3"))
        if min(span, b2, b3, number(r["measuredLengthMm"])) <= 0:
            raise ValueError("Missing beam travel")
        spans.append(span)
        pairs.append((b2, b3))
    if len(spans) < 2:
        raise ValueError("Repeat the reference pass before proposing changes")
    factor = length / mean(spans)
    for readings in (spans, *zip(*pairs)):
        if (max(readings) - min(readings)) * factor > spread:
            raise ValueError("Check slip, optical transitions and seating before repeating")
    d2, d3 = (mean(values) * factor for values in zip(*pairs))
    result = dict(reviewOnly=True, loadIds=sorted(ids), knownLengthMm=length,
                  originalCountsPerMm=scale, proposedCountsPerMm=round(scale / factor, 8),
                  beam1To2Mm=round(d2, 3), beam1To3Mm=round(d3, 3),
                  beam2Minus3Mm=round(d2 - d3, 3))
    if beam1_x_mm is not None:
        anchor = number(beam1_x_mm)
        result["geometry"] = dict(beam1Xmm=anchor, beam2Xmm=round(anchor + d2, 3),
                                  beam3Xmm=round(anchor + d3, 3))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("replies", type=Path, help="NDJSON containing only square load completions")
    parser.add_argument("--length-mm", required=True, type=float)
    parser.add_argument("--counts-per-mm", required=True, type=float)
    parser.add_argument("--spread-mm", required=True, type=float)
    parser.add_argument("--beam1-x-mm", type=float, help="Independently measured B1 X from spindle 2")
    args = parser.parse_args()
    try:
        with args.replies.open(encoding="utf8") as src:
            data = calibration((json.loads(line) for line in src), args.length_mm,
                               args.counts_per_mm, args.spread_mm, args.beam1_x_mm)
        print(json.dumps(data, indent=2, allow_nan=False))
    except (ValueError, KeyError, TypeError, AttributeError, ArithmeticError, OSError) as exc:
        parser.error(str(exc))
