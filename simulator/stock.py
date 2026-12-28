"""Synthetic tip coordinates and clamp coverage. Distances are in mm."""
from math import radians, tan

from lpm_api import require


def crossings(cfg, layout):
    """Return leading and trailing tip X at each beam, in feed order."""
    direction = cfg["linealDirection"]
    height = layout.get("overallHeightMm")
    result = []
    for end, sign in (("leading", direction), ("trailing", -direction)):
        slope = tan(radians(layout[end + "AngleDeg"]))
        tip = height if sign * slope > 0 else 0
        row = []
        for i in (1, 2, 3):
            z = cfg[f"beam{i}Zmm"]
            require(height is None or 0 <= z <= height, "INVALID_CONFIG")
            # Legacy layouts specify four events. Infer the other two
            # from the slope and a surveyed event on the same end.
            x = cfg[f"beam{i}Xmm"]
            if height is None:
                x += layout[end+"AtBeam1Mm"] - cfg["beam1Xmm"] + (cfg["beam1Zmm"]-z)*slope
            else:
                x += (tip-z)*slope
            row.append(layout.get(f"{end}AtBeam{i}Mm", round(x, 3)))
        result.append(row)
    return result


def coverage(cfg, layout, x, length, velocity=0):
    """Command up early enough to allow the raise interval before an edge."""
    d = cfg["linealDirection"]
    for i, w in enumerate(cfg["wheels"], 1):
        lead = d*(x-w["xMm"])
        margin = cfg["uncertaintyMm"] + w["safetyMarginMm"] + w.get("halfFootprintMm", 0)
        advance = d*velocity*(w["raiseTimeMs"]+cfg["maxTickMs"])/1000
        yield (lead + min(advance, 0) >= margin + layout.get(f"lead{i}Mm", 0)
               and length-lead-max(advance, 0) >= margin + layout.get(f"tail{i}Mm", 0))


def release_x(cfg, layout, length):
    d = cfg["linealDirection"]
    speed = cfg["ejectSpeed"]
    slow = cfg["releaseSpeed"]
    reserve = ((speed**2-slow**2)/(2*cfg["acceleration"]) +
               speed*cfg["maxTickMs"]/1000 + cfg["releaseMargin"] +
               cfg["uncertaintyMm"] + 1/cfg["scale"])
    grip = max(d*w["xMm"] - layout.get(f"tail{i}Mm", 0)
               - w.get("halfFootprintMm", 0) - w["safetyMarginMm"]
               - speed*w["raiseTimeMs"]/1000
               for i, w in enumerate(cfg["wheels"], 1))
    return d*(length + grip - reserve)


def feed_limit(cfg, layout, length=None):
    """Bound feed by adjacent clamp overlap and, during loading, B1 clearance."""
    d = cfg["linealDirection"]
    speed = cfg["axes"]["x"]["speedMmPerSec"]
    span = layout["minLengthMm"] if length is None else length
    wheels = cfg["wheels"]
    margins = [cfg["uncertaintyMm"] + w["safetyMarginMm"] + w.get("halfFootprintMm", 0)
               for w in wheels]
    times = [max(w["raiseTimeMs"], w["lowerTimeMs"])+cfg["maxTickMs"] for w in wheels]
    low, high = ("tail", "lead") if d == 1 else ("lead", "tail")
    for i in range(1, 4):
        spacing = wheels[i]["xMm"] - wheels[i-1]["xMm"]
        require(spacing > 0, "INVALID_CONFIG")
        overlap = (span-spacing-margins[i-1]-margins[i] -
                   layout.get(f"{low}{i}Mm", 0)-layout.get(f"{high}{i+1}Mm", 0))
        speed = min(speed, 1000*overlap/(times[i-1]+times[i]))
    if length is None:
        edge = crossings(cfg, layout)[1][0]
        for i, w in enumerate(wheels):
            require(d*(cfg["exitMarginMm"]-w["xMm"]) > margins[i], "INVALID_CONFIG")
            if i == (0 if d == 1 else 3):
                continue
            room = d*(w["xMm"]-edge)-margins[i]-layout.get(f"tail{i+1}Mm", 0)
            speed = min(speed, 1000*room/times[i])
    require(speed >= .001, "INVALID_CONFIG")
    return speed
