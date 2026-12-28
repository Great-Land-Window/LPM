"""Versioned, read-only commissioning samples. None always means unknown."""
import math


def check(condition, field):
    if not condition:
        raise ValueError("Invalid " + field)


def validate_status(msg, source, bench=False, diagnostics=False):
    if msg.get("reason") == "BUSY":
        raise ValueError("BUSY: close the other HMI or monitor first")
    check(type(msg.get("v")) is int and msg["v"] == 1 and msg.get("type") == "status", "v1 status")
    check(msg.get("source") == source, "source (expected " + source + ")")
    check(type(msg.get("readOnly", False)) is bool, "readOnly")
    keys = {"firmwareVersion", "firmwareBuild", "configSchemaVersion"}
    if keys.intersection(msg):
        check(keys <= msg.keys(), "incomplete firmware metadata")
        for key in ("firmwareVersion", "firmwareBuild"):
            value = msg[key]
            check(value is None if source == "simulator" else
                  isinstance(value, str) and bool(value.strip()), key)
        schema = msg["configSchemaVersion"]
        check(schema is None if msg.get("readOnly") else
              type(schema) is int and schema > 0, "configSchemaVersion")
    if bench:
        check(msg.get("readOnly") is True, "bench endpoint: readOnly=true required")
    check(type(msg.get("sampleTimeMs")) is int and msg["sampleTimeMs"] >= 0, "sampleTimeMs")
    check(isinstance(msg.get("state"), str) and msg["state"], "state")
    check(type(msg.get("estop")) is bool, "estop")
    check("fault" in msg and (msg["fault"] is None or isinstance(msg["fault"], str)), "fault")
    check(type(msg.get("recoveryRequired")) is bool, "recoveryRequired")
    check("pressurePsi" in msg and _reading(msg["pressurePsi"]), "pressurePsi")
    rpm = msg.get("spindleRpm")
    check(isinstance(rpm, list) and len(rpm) == 3 and all(map(_reading, rpm)), "spindleRpm")
    axes = msg.get("axes")
    check(isinstance(axes, dict), "axes")
    for name in "xyz":
        axis = axes.get(name)
        check(isinstance(axis, dict) and isinstance(axis.get("state"), str), name)
        for key in ("positionMm", "torquePct"):
            check(key in axis and _reading(axis[key]), name + "." + key)
    for key, size in (("beamBlocked", 3), ("clampCommandedDown", 4)):
        if key in msg:
            _bits(msg[key], size, key)
    if "diagnostics" not in msg and not diagnostics:
        return
    d = msg.get("diagnostics")
    check(isinstance(d, dict) and type(d.get("v")) is int and d["v"] == 1, "diagnostics.v")
    for key in ("estopInput", "ccioLink"):
        check(key in d and (d[key] is None or type(d[key]) is bool), key)
    for key in ("pressureMv", "ccioCount"):
        check(key in d and (d[key] is None or type(d[key]) is int and d[key] >= 0), key)
    for key in ("motorEnabled", "motorAlert", "hlfbAsserted", "spindleAlarmInput"):
        _bits(d.get(key), 3, key)


def _bits(values, n, key):
    check(isinstance(values, list) and len(values) == n and
          all(x is None or type(x) is bool for x in values), key)


def _reading(value):
    return value is None or type(value) is int or type(value) is float and math.isfinite(value)
