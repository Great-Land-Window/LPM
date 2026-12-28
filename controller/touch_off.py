"""Guided square-stock commissioning. The CLI rehearses offline, with no socket."""
import argparse
import json
from decimal import Decimal, ROUND_HALF_UP
from pathlib import Path


def mm(value):
    number = Decimal(str(value))
    if not number.is_finite() or abs(number) > 1000000 or number != number.quantize(Decimal(".001")):
        raise ValueError("Expected finite mm with at most three decimal places")
    return number


def rounded(number):
    return float(number.quantize(Decimal(".001"), rounding=ROUND_HALF_UP))


def proposal(tool, diameter, end, edge_y, side, known, correction, tolerance, contacts):
    """Two stopped captures per face. LPM feeds in positive machine X."""
    diameter, edge_y, correction, tolerance = map(mm, (diameter, edge_y, correction, tolerance))
    if tool not in (1, 2, 3) or diameter <= 0 or tolerance < 0:
        raise ValueError("Check tool, diameter and repeatability tolerance")
    if end not in ("leading", "trailing") or side not in ("+", "-") or known not in ("mount", "length"):
        raise ValueError("Unknown contact face or Z reference")
    values = {}
    for axis in "xyz":
        a, b = map(mm, contacts[axis])
        if abs(a - b) > tolerance:
            raise ValueError(f"Repeat {axis.upper()} touches after checking the setup")
        values[axis] = (a + b) / 2
    x = values["x"] + (diameter / 2 if end == "leading" else -diameter / 2)
    y = values["y"] - edge_y - (diameter / 2 if side == "+" else -diameter / 2)
    z = rounded(values["z"])
    if tool == 2 and abs(x) > tolerance:
        raise ValueError("Spindle 2 disagrees with X zero. Check the lineal reference")
    other = mm(z) - correction
    offsets = dict(offsetXmm=0 if tool == 2 else rounded(x), offsetYmm=rounded(y),
                   offsetZmm=rounded(correction if known == "mount" else other),
                   toolLengthOffsetMm=rounded(other if known == "mount" else correction))
    for value in offsets.values():
        mm(value)  # enforce the schema distance bound after compensation
    return dict(reviewOnly=True, tool=tool, proposed=offsets, measuredCenterXmm=rounded(x),
                diameterMm=float(diameter), end=end, edgeYmm=float(edge_y), centerSideY=side,
                knownZ=known, knownCorrectionMm=float(correction), toleranceMm=float(tolerance),
                contactsMm={k: [float(mm(v)) for v in contacts[k]] for k in "xyz"})


def wizard(request, ask=input):
    """request(cmd, **fields) must return only matching final v1 replies."""
    def call(command, **fields):
        reply = request(command, **fields)
        if reply.get("result") != "complete":
            raise ValueError(reply.get("reason", "Unfinished operation"))
        return reply

    tool = int(ask("Tool number (1/2/3) > "))
    profile = ask("Square test stick profile (frame/mullion/sash/doorSash) > ")
    end = ask("X contact end (leading/trailing) > ")
    edge = mm(ask("Known machine Y of contacted face, mm > "))
    side = ask("Tool center on + or - Y side of that face > ")
    diameter = mm(ask("Measured cylindrical contact diameter, mm > "))
    known = ask("Known Z correction (mount/length) > ")
    correction = mm(ask("Signed known correction, mm > "))
    tolerance = mm(ask("Allowed repeat spread and spindle 2 X residual, mm > "))
    speed = mm(ask("Reviewed increment speed, mm/s > "))
    if (tool not in (1, 2, 3) or profile not in ("frame", "mullion", "sash", "doorSash")
            or end not in ("leading", "trailing") or side not in ("+", "-")
            or known not in ("mount", "length") or diameter <= 0 or tolerance < 0 or speed <= 0):
        raise ValueError("Invalid setup")
    if ask("Confirm both ends square, drives stopped, path reviewed. Type LOAD > ") != "LOAD":
        raise ValueError("Cancelled")
    load = call("loadAndMeasure", profile=profile, leadingAngleDeg=0, trailingAngleDeg=0)
    key = load["loadId"]
    length = mm(load["measuredLengthMm"])
    if type(key) is not int or key <= 0 or length <= 0:
        raise ValueError("Invalid measured load")
    print(f"Load {key}, {length} mm. Verify seating and length before moving.")
    print("Enter one signed increment such as y -0.1, touch, or abort. Back off between touches.")
    contacts = {}
    for axis, label in zip("xyz", (end + " end", "Y face", "underside at roller zero")):
        contacts[axis] = []
        for trial in (1, 2):
            moved = False
            directions = set()
            while True:
                action = ask(f"{label}, touch {trial}/2 > ").split()
                if action == ["touch"] and moved:
                    if trial == 2 and len(directions) < 2:
                        raise ValueError("Back off and reapproach before repeating a touch")
                    sample = call("getPosition")
                    if mm(sample["lineal"]["measuredLengthMm"]) != length:
                        raise ValueError("Lost lineal reference")
                    reading = (sample["lineal"][end + "Xmm"] if axis == "x"
                               else sample["commandedMm"][axis])
                    contacts[axis].append(mm(reading))
                    break
                if len(action) != 2 or action[0] not in ("x", "y", "z") or not mm(action[1]):
                    raise ValueError("Cancelled or missing increment before capture")
                call("move", tool=tool, loadId=key, axis=action[0],
                     deltaMm=float(mm(action[1])), speedMmPerSec=float(speed))
                moved = action[0] == axis
                if moved:
                    directions.add(mm(action[1]) > 0)
    result = proposal(tool, diameter, end, edge, side, known, correction, tolerance, contacts)
    result.update(loadId=key, profile=profile, measuredLengthMm=float(length))
    return result


def rehearsal(command, **fields):
    print(json.dumps(dict(cmd=command, **fields)))
    if command == "move":
        return dict(result="complete")
    if command == "loadAndMeasure":
        return dict(result="complete", loadId=1, measuredLengthMm=input("Recorded length, mm > "))
    return json.loads(input("Paste recorded getPosition completion > "))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    print("OFFLINE rehearsal only. No motion or configuration writes.")
    try:
        record = wizard(rehearsal)
        record["rehearsal"] = True
        report = json.dumps(record, indent=2)
        print(report)
        if input("Type SAVE for a new review file > ") == "SAVE":
            with args.output.open("x", encoding="utf8") as dest:
                dest.write(report + "\n")
    except (ArithmeticError, ValueError, OSError, EOFError, KeyError, TypeError) as error:
        parser.error(str(error))
