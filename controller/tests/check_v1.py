"""Compare host firmware output with the shared v1 codec and simulator schema.

Run from the repository root with the machine_api executable's stdout as stdin.
"""
import json
from pathlib import Path
import sys

from lpm_api import AXES, FIELDS, MAX_REPLY, VERSION, decode
from simulator.machine import Machine


def check_config_notes():
    tests = Path(__file__).resolve().parent
    annotated = (tests.parent / "machine-config.example.jsonc").read_text().splitlines()
    # The example uses only line comments and contains no URLs.
    records = json.loads("\n".join(line.partition("//")[0] for line in annotated))
    wire = (tests / "synthetic-config.ndjson").read_text().splitlines()
    assert records == [json.loads(line) for line in wire]
    notes = {line.strip().split('"')[1] for line in annotated
             if line.strip().startswith('"') and line.partition("//")[2].strip()}
    assert not {key for record in records for key in record} - notes


def check():
    check_config_notes()
    reference = Machine().status()
    reference.pop("pneumaticTest")  # Optional output-test firmware only
    states = {"idle", "unconfigured", "needsStartup", "fault", "paused"} | set(FIELDS)
    snapshots = replies = 0
    for raw in sys.stdin.buffer:
        assert raw.endswith(b"\n") and len(raw) <= MAX_REPLY
        msg = decode(raw)
        assert msg["v"] == VERSION
        if msg.get("type") == "status":
            snapshots += 1
            assert msg["configSchemaVersion"] == 2
            for key in ("firmwareVersion", "firmwareBuild"):
                assert isinstance(msg[key], str) and msg[key].strip()
            channels = {"beamBlocked": 3, "clampCommandedDown": 4}
            expected = reference.keys() | channels.keys() | {"cancelPending", "ejectRequired", "recovering"}
            assert type(msg["recovering"]) is bool
            if msg["recovering"]:
                assert msg["state"] == "paused" and not msg["homed"] and not msg["recoveryRequired"]
                assert not msg["activeTool"] and not msg["loadId"]
            assert type(msg["cancelPending"]) is bool and type(msg["ejectRequired"]) is bool
            for field, target, start in (
                    ("linealMotion", "targetLeadingXmm", msg["lineal"]["leadingXmm"]),
                    ("zMotion", "targetZmm", msg["commandedMm"]["z"])):
                if field not in msg:
                    continue
                expected.add(field)
                segment = msg[field]
                assert not msg["fault"] and not msg["estop"] and msg["state"] != "paused"
                assert segment.keys() == {target, "velocityMmPerSec"}
                assert start is not None and segment["velocityMmPerSec"] != 0
                if segment[target] is None:
                    assert field == "linealMotion"
                else:
                    assert (segment[target] - start) * segment["velocityMmPerSec"] > 0
            if "trailingErrorMm" in msg:
                expected.add("trailingErrorMm")
                assert msg["ejectRequired"] and msg["trailingErrorMm"] != 0
            assert msg.keys() == expected, msg.keys() ^ expected
            for key, size in channels.items():
                assert len(msg[key]) == size
                assert all(v is None or isinstance(v, bool) for v in msg[key])
                if msg["fault"] or msg["estop"]:
                    assert msg[key] == [None]*size
            assert msg["source"] == "clearcore" and msg["state"] in states
            assert len(msg["spindleRpm"]) == 3
            for key in ("axes", "indicator"):
                assert msg[key].keys() == reference[key].keys()
            for axis in AXES:
                item = msg["axes"][axis]
                assert item.keys() == reference["axes"][axis].keys()
                assert item["positionMm"] == msg["commandedMm"][axis]
        else:
            replies += 1
            assert "id" in msg
            result = msg["result"]
            assert result in ("accepted", "complete", "rejected", "cancelled", "failed")
            assert ("reason" in msg) == (result in ("rejected", "cancelled", "failed"))
        if "commandedMm" in msg:
            assert 0 <= msg["sampleTimeMs"] < 2**32
            for key in ("commandedMm", "lineal"):
                assert msg[key].keys() == reference[key].keys()
    assert snapshots and replies
    print(f"Validated {snapshots} ClearCore snapshots and {replies} replies")


if __name__ == "__main__":
    check()
