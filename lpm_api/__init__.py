"""Wire helpers shared by the LPM simulator, example client and contract tests."""
import json
import math

VERSION = 1
PORT = 5000
MAX_REQUEST = 512
MAX_REPLY = 4096
MAX_ID = 2**31 - 1
AXES = ("x", "y", "z")


class Rejected(ValueError):
    """A request failed validation. The argument is the wire reason code."""


def require(condition, reason="INVALID_FIELDS"):
    if not condition:
        raise Rejected(reason)


def encode(message, limit=MAX_REPLY):
    line = (json.dumps(message, allow_nan=False, separators=(",", ":")) + "\n").encode()
    require(len(line) <= limit, "TOO_LARGE")
    return line


def _unique(pairs):
    obj = {}
    for key, value in pairs:
        require(key not in obj, "INVALID_JSON")
        obj[key] = value
    return obj


def _finite(token):
    number = float(token)
    require(math.isfinite(number), "INVALID_JSON")
    return number


def decode(line):
    try:
        msg = json.loads(line.decode("utf-8"), object_pairs_hook=_unique,
                         parse_constant=_finite, parse_float=_finite)
    except (ValueError, OverflowError, RecursionError) as exc:
        raise Rejected("INVALID_JSON") from exc
    require(isinstance(msg, dict), "INVALID_REQUEST")
    return msg


def request_id(msg):
    value = msg.get("id")
    require(type(value) is int and 1 <= value <= MAX_ID, "INVALID_ID")
    return value


def reply(rid, result, **fields):
    return dict(v=VERSION, id=rid, result=result, **fields)


def rejection(rid, reason):
    return reply(rid, "rejected", reason=reason)


def number(value, low, high, integer=False):
    require(type(value) is int or (not integer and type(value) is float))
    require(low <= value <= high, "OUT_OF_RANGE")
    return value


def choice(value, values):
    require(type(value) is str and value in values)
    return value


# Required and optional fields, in addition to v/id/cmd. State-specific
# requirements and limits are checked by the machine before accepting work.
FIELDS = {
    "configStatus": ("", ""),
    "configBegin": ("revision schemaVersion layoutCount pressurePointCount", ""),
    "configSet": ("revision seq section", ""),
    "configCommit": ("revision", ""),
    "configAbort": ("revision", ""),
    "configure": ("revision", "lengthToleranceMm spindleIdleMs"),
    "startup": ("", ""),
    "loadAndMeasure": ("profile leadingAngleDeg trailingAngleDeg", "expectedLengthMm"),
    "findEnd": ("end", ""),
    "getPosition": ("", ""),
    "move": ("axis", "positionMm deltaMm speedMmPerSec loadId tool"),
    "jogStart": ("axis velocityMmPerSec", "spindleTest"),
    "jogStop": ("", ""),
    "spindle": ("tool rpm", "direction"),
    "pneumaticTest": ("output on", ""),
    "indicator": ("", "red yellow green beepMs pulse onMs offMs count stopPulse"),
    "drill": ("loadId expectedLengthMm tool xMm yMm zStartMm zStopMm spindleRpm feedMmPerSec", ""),
    "pause": ("", ""),
    "resume": ("", ""),
    "cancel": ("", ""),
    "eject": ("loadId", ""),
    "acknowledge": ("", ""),
}


def validate(msg):
    """Validate a decoded request. Return the command name and arguments."""
    request_id(msg)
    require(type(msg.get("v")) is int and msg["v"] == VERSION, "UNSUPPORTED_VERSION")
    cmd = msg.get("cmd")
    require(isinstance(cmd, str) and cmd in FIELDS, "UNKNOWN_COMMAND")
    params = {k: v for k, v in msg.items() if k not in ("v", "id", "cmd")}
    required, optional = (set(words.split()) for words in FIELDS[cmd])
    if cmd == "configSet":
        require(required <= params.keys() and type(params["section"]) is str)
        number(params["revision"], 1, MAX_ID, integer=True)
        number(params["seq"], 1, MAX_ID, integer=True)
        return cmd, params  # exact section fields checked against staging cursor
    require(required <= params.keys() <= required | optional)
    if "axis" in params:
        params["axis"] = choice(params["axis"], ("x", "y", "z", "X", "Y", "Z")).lower()
    for field, upper in (("revision", MAX_ID), ("loadId", MAX_ID), ("tool", 3)):
        if field in params:
            number(params[field], 1, upper, integer=True)
    if cmd == "configure":
        number(params.get("lengthToleranceMm", 1), 0, 100)
        number(params.get("spindleIdleMs", 10000), 1, 600000, integer=True)
    elif cmd == "move":
        require(("positionMm" in params) != ("deltaMm" in params))
        if "loadId" in params or "tool" in params:
            require({"loadId", "tool", "deltaMm", "speedMmPerSec"} <= params.keys())
    elif cmd == "jogStart":
        require(type(params.get("spindleTest", False)) is bool)
    elif cmd == "findEnd":
        choice(params["end"], ("leading", "trailing"))
    elif cmd == "pneumaticTest":
        number(params["output"], 0, 9, integer=True)
        require(type(params["on"]) is bool)
    elif cmd == "indicator":
        outputs = ("red", "yellow", "green", "buzzer")
        if "pulse" in params:
            require(params.keys() == {"pulse", "onMs", "offMs", "count"})
            choice(params["pulse"], outputs)
            for field in ("onMs", "offMs"):
                number(params[field], 1, 60000, integer=True)
            number(params["count"], 0, 65535, integer=True)
        elif "stopPulse" in params:
            require(len(params) == 1)
            choice(params["stopPulse"], outputs)
        else:
            require(params and params.keys() <= {"red", "yellow", "green", "beepMs"})
            for key, value in params.items():
                if key == "beepMs":
                    number(value, 1, 10000, integer=True)
                else:
                    require(type(value) is bool)
    elif cmd == "spindle":
        if "direction" in params or params["rpm"] != 0:
            choice(params.get("direction"), ("cw", "ccw"))
    elif cmd == "loadAndMeasure":
        if "expectedLengthMm" in params:
            number(params["expectedLengthMm"], 0.001, 2147483.647)
        choice(params["profile"], ("frame", "sash", "doorSash", "mullion"))
        for key in ("leadingAngleDeg", "trailingAngleDeg"):
            require(-90 < number(params[key], -90, 90) < 90, "OUT_OF_RANGE")
    return cmd, params
