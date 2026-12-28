"""Bounded schema 2 staging for synthetic settings. No physical approval."""
from copy import deepcopy
from math import floor, radians, tan

from .stock import crossings, feed_limit

from lpm_api import MAX_ID, number, require


KEYS = {
    "general": "lengthToleranceMm spindleIdleMs motionTimeoutMs maxFeedMmPerSec fullScaleCurrentMa minimumPressureMv minimumPressurePsi enableIndicators enableSpindleTest",
    "startup": "yHomeOffsetMm zHomeOffsetMm zParkMm zClearanceMm startupTimeoutMs",
    "forward": "loadingVelocityMmPerSec forwardSlowVelocityMmPerSec forwardBeamOffsetMm forwardReferenceMm loadingTimeoutMs fineVelocityMmPerSec backoffMm backoffVelocityMmPerSec",
    "reverse": "reverseStartMm reverseFastVelocityMmPerSec reverseSlowVelocityMmPerSec reverseBeamOffsetMm reverseReferenceMm homingTimeoutMs",
    "eject": "ejectVelocityMmPerSec ejectAdvanceVelocityMmPerSec ejectTimeoutMs",
    "geometry": "drive1Xmm drive2Xmm drive3Xmm drive4Xmm beam1Xmm beam1Zmm beam2Xmm beam2Zmm beam3Xmm beam3Zmm",
    "clamps": "linealDirection exitXmm uncertaintyMm maxTickMs",
    "axis": "axis countsPerMm minPositionMm maxPositionMm maxVelocityMmPerSec maxAccelerationMmPerSec2 estopDecelerationMmPerSec2 maxJogVelocityMmPerSec minTorquePct maxTorquePct torqueFaultDelayMs drillMinTorquePct drillMaxTorquePct drillTorqueFaultDelayMs",
    "wheel": "wheel xMm raiseTimeMs lowerTimeMs halfFootprintMm safetyMarginMm",
    "tool": "tool offsetXmm offsetYmm offsetZmm toolLengthOffsetMm minRpm maxRpm maxFeedMmPerSec rpmTolerancePct spinupTimeoutMs rpmFaultDelayMs feedbackTimeoutMs coastTimeMs alarmActiveHigh reverseAllowed speedPointCount",
    "speedPoint": "tool rpm outputMa",
    "pressurePoint": "inputMv pressurePsi",
    "layout": "profile heightMm minLengthMm maxLengthMm requiredDrillMask leadingAngleDeg trailingAngleDeg lead1Mm lead2Mm lead3Mm lead4Mm tail1Mm tail2Mm tail3Mm tail4Mm leadingAtBeam1Mm trailingAtBeam1Mm leadingAtBeam3Mm trailingAtBeam2Mm",
}

FLAGS = {"enableIndicators", "enableSpindleTest", "alarmActiveHigh", "reverseAllowed"}
INTEGERS = {"wheel", "tool", "rpm", "linealDirection", "requiredDrillMask", "speedPointCount"}
LIMITS = {
    "spindleIdleMs": (1, 600000), "loadingTimeoutMs": (1, 60000),
    "startupTimeoutMs": (2001, MAX_ID), "homingTimeoutMs": (501, MAX_ID),
    "minimumPressureMv": (1, 9999), "inputMv": (0, 10000), "speedPointCount": (0, 8),
    "requiredDrillMask": (1, 15), "linealDirection": (-1, 1),
    "lengthToleranceMm": (0, 100), "fullScaleCurrentMa": (.001, 20),
    "countsPerMm": (.000001, MAX_ID), "minimumPressurePsi": (0, 1e6),
    "spinupTimeoutMs": (101, MAX_ID), "feedbackTimeoutMs": (101, MAX_ID),
    "rpmTolerancePct": (1, 99), "maxTickMs": (1, 60000),
    "rpm": (0, 24000), "outputMa": (0, 20), "pressurePsi": (0, 1e6),
}


def layout_key(p):
    return p["profile"], p["leadingAngleDeg"], p["trailingAngleDeg"]


def validate_record(p):
    section = p["section"]
    fields = set(KEYS[section].split())
    # Newer schema 2 senders omit these retired fields. Validate legacy
    # values when present without using them to set a motor reference.
    if section in ("forward", "reverse"):
        key = section + "ReferenceMm"
        if key not in p:
            fields.discard(key)
    if section == "layout" and "overallHeightMm" in p:
        fields.add("overallHeightMm")
        events = {k for k in fields if "AtBeam" in k}
        if not events.intersection(p):
            fields -= events
    if section == "wheel" and "halfFootprintMm" not in p:
        fields.remove("halfFootprintMm")
    if section == "eject" and "ejectReleaseVelocityMmPerSec" in p:
        fields.remove("ejectAdvanceVelocityMmPerSec")
        fields.update(("ejectReleaseVelocityMmPerSec", "ejectReleaseMarginMm"))
        number(p.get("ejectReleaseMarginMm"), .001, 1e6)
    if section == "axis" and p.get("axis") == "x":
        fields -= {"minPositionMm", "maxPositionMm"} - p.keys()
    require(p.keys() == fields | {"revision", "section", "seq"})
    for key in fields:
        value = p[key]
        if key in FLAGS:
            require(type(value) is bool)
        elif key in ("axis", "profile"):
            require(type(value) is str)
        elif key.endswith(("Ms", "Mv", "Rpm")) or key in INTEGERS:
            number(value, *LIMITS.get(key, (1, MAX_ID)), integer=True)
        else:
            bounds = (-1e6, 1e6)
            if key.endswith(("PerSec", "PerSec2")):
                bounds = (0 if key == "maxJogVelocityMmPerSec" else .001, 1e6)
            elif key.endswith("Pct"):
                bounds = (-100, 100)
            elif key.endswith("Deg"):
                bounds = (-89.999, 89.999)
            number(value, *LIMITS.get(key, bounds))
    if section == "axis":
        require((p["axis"] == "x" or p["minPositionMm"] < p["maxPositionMm"]) and
                p["maxJogVelocityMmPerSec"] <= p["maxVelocityMmPerSec"] and
                p["minTorquePct"] <= p["maxTorquePct"] and
                p["drillMinTorquePct"] <= p["drillMaxTorquePct"], "OUT_OF_RANGE")
    if section == "tool":
        require(p["speedPointCount"] != 1 and p["minRpm"] <= p["maxRpm"] <=
                (24000 if p["tool"] == 2 else 12000), "OUT_OF_RANGE")
    if section == "layout":
        require(p["profile"] in ("frame", "sash", "doorSash", "mullion"))
        minimum = {"frame": 400, "sash": 450, "doorSash": 500}.get(p["profile"], .001)
        require(minimum <= p["minLengthMm"] <= p["maxLengthMm"] and 0 < p["heightMm"] <= p.get("overallHeightMm", 1e6),
                "OUT_OF_RANGE")
        for end in ("lead", "tail"):
            for wheel in range(1, 5):
                require(0 <= p[f"{end}{wheel}Mm"] < p["minLengthMm"], "OUT_OF_RANGE")
    if section == "wheel":
        require(p.get("halfFootprintMm", 1) > 0 and p["safetyMarginMm"] >= 0 and
                ("halfFootprintMm" in p or p["safetyMarginMm"] > 0), "OUT_OF_RANGE")
    if section == "clamps":
        require(p["linealDirection"] != 0, "OUT_OF_RANGE")


class Transfer:
    def __init__(self, header, now):
        require(type(header["schemaVersion"]) is int)
        require(header["schemaVersion"] == 2, "UNSUPPORTED_SCHEMA")
        layouts = number(header["layoutCount"], 1, 8, integer=True)
        points = number(header["pressurePointCount"], 0, 8, integer=True)
        require(points != 1, "OUT_OF_RANGE")
        self.revision = header["revision"]
        self.deadline = now + 30
        self.plan = [(s, {}) for s in "general startup forward reverse eject geometry clamps".split()]
        self.plan += [("axis", {"axis": a}) for a in "xyz"]
        self.plan += [("wheel", {"wheel": i}) for i in range(1, 5)]
        self.plan += [("tool", {"tool": i}) for i in range(1, 4)]
        self.plan += [("pressurePoint", {})] * points + [("layout", {})] * layouts
        self.records = []
        self.layouts = {}

    def add(self, p, now):
        i = len(self.records)
        require(i < len(self.plan) and p["seq"] == i + 1, "CONFIG_ORDER")
        section, index = self.plan[i]
        require(p["section"] == section, "CONFIG_ORDER")
        validate_record(p)
        require(index.items() <= p.items(), "CONFIG_ORDER")
        if section == "layout":
            key = layout_key(p)
            require(key not in self.layouts, "DUPLICATE_LAYOUT")
            for other in self.layouts.values():
                if other["profile"] == p["profile"]:
                    require(all(other.get(k) == p.get(k) for k in ("heightMm", "overallHeightMm")),
                            "INVALID_CONFIG")
            self.layouts[key] = p
        if section == "tool":
            self.plan[i+1:i+1] = [("speedPoint", index)] * p["speedPointCount"]
        self.records.append(p)
        self.deadline = now + 30

    def image(self, base):
        require(len(self.plan) == len(self.records), "CONFIG_INCOMPLETE")
        cfg = deepcopy(base)
        general, startup, forward = self.records[:3]
        cfg.update(general)
        eject, geometry, clamps = self.records[4:7]
        drives = [geometry[f"drive{i}Xmm"] for i in range(1, 5)]
        wheels = self.records[10:14]
        require(all(a < b for a, b in zip(drives, drives[1:])) and
                geometry["beam2Zmm"] > geometry["beam3Zmm"] and clamps["uncertaintyMm"] > 0 and
                all(max(w["raiseTimeMs"], w["lowerTimeMs"]) + clamps["maxTickMs"] <= 60000
                    for w in wheels), "INVALID_CONFIG")
        direction = clamps["linealDirection"]
        cfg.update(geometry)
        cfg.update(clamps)
        cfg.update(wheels=wheels, profileHeights={}, scale=self.records[7]["countsPerMm"],
                   acceleration=self.records[7]["maxAccelerationMmPerSec2"],
                   releaseSpeed=eject.get("ejectReleaseVelocityMmPerSec", eject.get("ejectAdvanceVelocityMmPerSec")),
                   releaseMargin=eject.get("ejectReleaseMarginMm"), ejectTimeoutMs=eject["ejectTimeoutMs"])
        for layout in self.layouts.values():
            heights = {k: layout.get(k) for k in ("heightMm", "overallHeightMm")}
            cfg["profileHeights"][layout["profile"]] = heights
            leading, trailing = crossings(cfg, layout)
            slope = tan(radians(layout["leadingAngleDeg"]))
            travel = [direction*(geometry[f"beam{i}Xmm"]-geometry["beam1Xmm"] -
                                 (geometry[f"beam{i}Zmm"]-geometry["beam1Zmm"])*slope)
                      for i in (2, 3)]
            fast = forward["loadingVelocityMmPerSec"]
            slow = forward["forwardSlowVelocityMmPerSec"]
            reserve = ((fast**2-slow**2)/(2*cfg["acceleration"]) +
                       fast*clamps["maxTickMs"]/1000 + clamps["uncertaintyMm"] + 1/cfg["scale"])
            require(slow <= fast and forward["forwardBeamOffsetMm"] >= 0 and
                    min(travel) > reserve and
                    abs(direction*(leading[2]-leading[0])-travel[1]) <= clamps["uncertaintyMm"],
                    "INVALID_CONFIG")
            if cfg["releaseMargin"] is not None:
                require(all(direction*(clamps["exitXmm"]-x) > clamps["uncertaintyMm"]
                            for x in trailing), "INVALID_CONFIG")
            layout.setdefault("trailingAtBeam2Mm", trailing[1])
        require(direction*(clamps["exitXmm"] - drives[-1 if direction == 1 else 0]) > 0 and
                all(direction*(clamps["exitXmm"] - layout["trailingAtBeam2Mm"]) > clamps["uncertaintyMm"]
                    for layout in self.layouts.values()), "INVALID_CONFIG")
        cfg["exitMarginMm"] = clamps["exitXmm"]
        cfg["ejectSpeed"] = eject["ejectVelocityMmPerSec"]
        cfg.update(loadingTimeoutMs=forward["loadingTimeoutMs"],
                   loadingMmPerSec=forward["loadingVelocityMmPerSec"], layouts=self.layouts)
        tools = [p for p in self.records if p["section"] == "tool"]
        cfg["tools"] = tools
        cfg["maxRpm"] = [p["maxRpm"] for p in tools]
        for p in self.records[7:10]:
            # Continuous X has only the simulator's numeric coordinate range.
            lo, hi = (-1e6, 1e6) if p["axis"] == "x" else (p["minPositionMm"], p["maxPositionMm"])
            cfg["axes"][p["axis"]] = dict(minMm=lo, maxMm=hi,
                                          speedMmPerSec=p["maxVelocityMmPerSec"],
                                          jog=p["maxJogVelocityMmPerSec"])
        for layout in self.layouts.values():
            feed_limit(cfg, layout)
            leading, trailing = crossings(cfg, layout)
            limit = min(1e6, MAX_ID/cfg["scale"])
            require(all(abs(x) <= limit for x in leading) and
                    all(abs(x+direction*layout["maxLengthMm"]) <= limit
                        for x in trailing + [cfg["exitMarginMm"]]), "INVALID_CONFIG")
        require(cfg["releaseSpeed"] <= cfg["ejectSpeed"] <=
                cfg["axes"]["x"]["speedMmPerSec"], "INVALID_CONFIG")
        for tool in tools:
            require(tool["maxFeedMmPerSec"] <= cfg["maxFeedMmPerSec"] and
                    tool["coastTimeMs"] < cfg["motionTimeoutMs"], "INVALID_CONFIG")
            curve = [p for p in self.records if p["section"] == "speedPoint" and p["tool"] == tool["tool"]]
            if curve:
                require(curve[0]["rpm"] == curve[0]["outputMa"] == 0 and
                        curve[-1]["rpm"] == tool["maxRpm"] and
                        curve[-1]["outputMa"] <= cfg["fullScaleCurrentMa"], "INVALID_CONFIG")
        z = cfg["axes"]["z"]
        scale = self.records[9]["countsPerMm"]
        clearance = startup["zClearanceMm"]
        park = min([startup["zParkMm"]] + [
            clearance + t["offsetZmm"] + t["toolLengthOffsetMm"] for t in tools])
        cfg["clearanceMm"] = floor(round(park * scale, 9)) / scale
        require(clearance <= -5 and startup["zParkMm"] < 0 and
                z["minMm"] <= cfg["clearanceMm"] <= z["maxMm"] and
                cfg["maxFeedMmPerSec"] <= z["speedMmPerSec"] and
                cfg["loadingMmPerSec"] <= cfg["axes"]["x"]["speedMmPerSec"] <= 1500,
                "INVALID_CONFIG")
        pressure = [p for p in self.records if p["section"] == "pressurePoint"]
        require(bool(pressure) == bool(cfg["minimumPressurePsi"]), "INVALID_CONFIG")
        if pressure:
            require(pressure[0]["pressurePsi"] <= cfg["minimumPressurePsi"] <= pressure[-1]["pressurePsi"]-1 and
                    cfg["minimumPressureMv"]+100 <= pressure[-1]["inputMv"],
                    "INVALID_CONFIG")
        cfg["minPressurePsi"] = cfg["minimumPressurePsi"]
        for points, x, y in [(pressure, "inputMv", "pressurePsi")] + [
                ([p for p in self.records if p["section"] == "speedPoint" and p["tool"] == i],
                 "rpm", "outputMa") for i in range(1, 4)]:
            require(all(a[x] < b[x] and a[y] < b[y] for a, b in zip(points, points[1:])),
                    "INVALID_CONFIG")
        return cfg
