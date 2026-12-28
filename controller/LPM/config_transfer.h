#pragma once
#include "api_request.h"
#include "runtime.h"

// No network field can supply commissioning approval. A machine-specific
// review function must check the entire proposed calibration and permissions.
struct ConfigImage {
    struct Layout {
        ClampConfig clamps;
        int32_t heightUm; // clamp contact Z
        int32_t overallHeightUm; // zero only for legacy layouts without this field
    };
    RuntimeConfig machine;
    Layout layouts[8];
    unsigned layoutCount;
    bool enableIndicators, enableSpindleTest;
    int32_t revision, toleranceUm;
    uint32_t idleMs;
};
using CalibrationReview = bool (*)(const ConfigImage &);

// Each section consumes a fixed set of required keys exactly once. Syntax
// already rejects duplicate keys. Values at the boundary are mm, degrees,
// mA and psi. Reject tiny positive rates that would quantize to zero.
class ConfigFields {
    JsonObjectConst obj;
    size_t consumed;
    const char *error = nullptr;
    JsonVariantConst field(const char *key) {
        ++consumed;
        return obj[key];
    }

public:
    explicit ConfigFields(JsonObjectConst q) : obj(q), consumed(4) {} // v,id,cmd,revision
    void require(bool ok, const char *why = "OUT_OF_RANGE") {
        if (!ok && !error) error = why;
    }
    bool has(const char *key) const { return !obj[key].isUnbound(); }
    const char *result() const { return error ? error : consumed == obj.size() ? nullptr : "INVALID_FIELDS"; }
    const char *word(const char *key) {
        auto v = field(key);
        require(v.is<const char *>(), "INVALID_FIELDS");
        return v.is<const char *>() ? v.as<const char *>() : "";
    }
    bool flag(const char *key) {
        auto v = field(key);
        require(v.is<bool>(), "INVALID_FIELDS");
        return v.as<bool>();
    }
    int32_t integer(const char *key, int32_t lo = 1, int32_t hi = INT32_MAX) {
        auto v = field(key);
        require(v.is<int32_t>(), "INVALID_FIELDS");
        const int32_t i = v.as<int32_t>();
        require(i >= lo && i <= hi);
        return i;
    }
    double number(const char *key, double lo, double hi) {
        auto v = field(key);
        require(v.is<double>() && !v.is<bool>(), "INVALID_FIELDS");
        double n = v.as<double>();
        require(isfinite(n) && n >= lo && n <= hi);
        return n;
    }
    int32_t scaled(const char *key, double lo = -1000000, double hi = 1000000) {
        int32_t n = 0;
        require(LinearUnits::mmToUm(number(key, lo, hi), n));
        return n;
    }
    uint32_t rate(const char *key) { return scaled(key, 0.001, 2147483.647); }
    TorqueLimits torque(bool drill) {
        const double lo = number(drill ? "drillMinTorquePct" : "minTorquePct", -100, 100);
        const double hi = number(drill ? "drillMaxTorquePct" : "maxTorquePct", -100, 100);
        require(lo <= hi);
        return {float(lo), float(hi),
                uint32_t(integer(drill ? "drillTorqueFaultDelayMs" : "torqueFaultDelayMs"))};
    }
};

class ConfigTransfer {
    enum class Part {
        General,
        Startup,
        Forward,
        Reverse,
        Eject,
        Geometry,
        Clamps,
        Axis,
        Wheel,
        Tool,
        Speed,
        Pressure,
        Layout,
        Done
    };
    Part part = Part::Done;
    unsigned index = 0, point = 0;
    uint32_t touched = 0;
    int32_t seq = 0;
    ConfigImage staged{};
    void next(Part p) {
        part = p;
        index = point = 0;
    }
    void nextTool() {
        if (++index == 3)
            next(staged.machine.pressure.count ? Part::Pressure : Part::Layout);
        else {
            point = 0;
            part = Part::Tool;
        }
    }
    void axis(ConfigFields &f, RuntimeConfig &c) {
        const char *name = f.word("axis");
        f.require(name[0] == "xyz"[index] && !name[1], "CONFIG_ORDER");
        c.countsPerMm[index] = f.number("countsPerMm", 0.000001, INT32_MAX);
        if (index) {
            c.minPositionUm[index] = f.scaled("minPositionMm");
            c.maxPositionUm[index] = f.scaled("maxPositionMm");
        } else {
            // Accept numeric limits from earlier schema 2 senders, without applying them.
            if (f.has("minPositionMm")) (void)f.scaled("minPositionMm");
            if (f.has("maxPositionMm")) (void)f.scaled("maxPositionMm");
        }
        c.axisMaxVelocityUmPerSecond[index] = f.rate("maxVelocityMmPerSec");
        c.axisMaxAccelerationUmPerSecond2[index] = f.rate("maxAccelerationMmPerSec2");
        c.axisEStopDecelerationUmPerSecond2[index] = f.rate("estopDecelerationMmPerSec2");
        c.maxJogUmPerSecond[index] = f.scaled("maxJogVelocityMmPerSec", 0);
        c.torque[index] = f.torque(false);
        c.drillTorque[index] = f.torque(true);
    }
    void tool(ConfigFields &f, RuntimeToolConfig &t) {
        f.require(f.integer("tool") == int(index + 1), "CONFIG_ORDER");
        t.offsetXUm = f.scaled("offsetXmm");
        t.offsetYUm = f.scaled("offsetYmm");
        t.offsetZUm = f.scaled("offsetZmm");
        t.lengthOffsetUm = f.scaled("toolLengthOffsetMm");
        t.minRpm = f.integer("minRpm");
        t.fullScaleRpm = f.integer("maxRpm", 1, index == 1 ? 24000 : 12000);
        t.maxFeedUmPerSecond = f.rate("maxFeedMmPerSec");
        t.rpmTolerancePercent = f.integer("rpmTolerancePct", 1, 99);
        t.spinupTimeoutMs = f.integer("spinupTimeoutMs", 101);
        t.rpmDeviationMs = f.integer("rpmFaultDelayMs");
        t.rpmFeedbackTimeoutMs = f.integer("feedbackTimeoutMs", 101);
        t.coastMs = f.integer("coastTimeMs");
        t.alarmLevel = f.flag("alarmActiveHigh") ? AlarmLevel::FaultHigh : AlarmLevel::FaultLow;
        t.reverseAllowed = f.flag("reverseAllowed");
        t.speed.count = f.integer("speedPointCount", 0, 8);
        f.require(t.speed.count != 1);
    }
    void layout(ConfigFields &f, ConfigImage::Layout &dest) {
        auto &c = dest.clamps;
        c = staged.machine.clamps;
        const char *name = f.word("profile");
        if (!strcmp(name, "frame"))
            c.profile = LinealProfile::Frame;
        else if (!strcmp(name, "sash"))
            c.profile = LinealProfile::Sash;
        else if (!strcmp(name, "mullion"))
            c.profile = LinealProfile::Mullion;
        else if (!strcmp(name, "doorSash"))
            c.profile = LinealProfile::DoorSash;
        else
            f.require(false, "INVALID_FIELDS");
        dest.heightUm = f.scaled("heightMm", 0.001);
        dest.overallHeightUm = f.has("overallHeightMm") ? f.scaled("overallHeightMm", 0.001) : 0;
        if (dest.overallHeightUm) {
            const auto &g = staged.machine.geometry;
            f.require(dest.overallHeightUm >= dest.heightUm);
            for (const auto *beam : {&g.beam1, &g.beam2, &g.beam3})
                f.require(beam->zUm >= 0 && beam->zUm <= dest.overallHeightUm);
        }
        c.minimumLengthUm = f.scaled("minLengthMm", 0.001);
        c.maximumLengthUm = f.scaled("maxLengthMm", 0.001);
        f.require(c.minimumLengthUm >= minimumLinealUm(c.profile));
        c.requiredDrillMask = f.integer("requiredDrillMask", 1, 15);
        const bool right = c.linealDirection > 0;
        for (unsigned e = 0; e < 2; ++e) {
            const bool upper = (e == 0) == right;
            EndCut &cut = upper ? c.upperCut : c.lowerCut;
            cut = {true, f.scaled(e ? "trailingAngleDeg" : "leadingAngleDeg", -89.999, 89.999)};
            auto &rule = c.rules[e];
            rule.profile = c.profile;
            rule.end = upper ? LinealEnd::UpperX : LinealEnd::LowerX;
            rule.milliDegreesFromSquare = cut.milliDegreesFromSquare;
            for (unsigned i = 0; i < 4; ++i) {
                char key[] = "lead1Mm";
                if (e) memcpy(key, "tail", 4);
                key[4] += i;
                rule.insetUm[i] = f.scaled(key, 0);
            }
        }
        const bool explicitTips = f.has("leadingAtBeam1Mm") || f.has("trailingAtBeam1Mm") ||
                                  f.has("leadingAtBeam3Mm") || f.has("trailingAtBeam2Mm");
        if (dest.overallHeightUm && !explicitTips) {
            f.require(projectBeamTips(staged.machine.geometry, dest.overallHeightUm, c));
        } else {
            // An explicit survey is indivisible. Never mix it with projected values.
            c.leadingAtBeam1Um = f.scaled("leadingAtBeam1Mm");
            c.trailingAtBeam1Um = f.scaled("trailingAtBeam1Mm");
            c.leadingAtBeam3Um = f.scaled("leadingAtBeam3Mm");
            c.trailingAtBeam2Um = f.scaled("trailingAtBeam2Mm");
        }
        for (unsigned i = 0; i < index; ++i) {
            const auto &other = staged.layouts[i];
            const auto &prev = other.clamps;
            if (prev.profile == c.profile)
                f.require(other.heightUm == dest.heightUm && other.overallHeightUm == dest.overallHeightUm,
                          "INVALID_CONFIG");
            f.require(prev.profile != c.profile ||
                          prev.lowerCut.milliDegreesFromSquare != c.lowerCut.milliDegreesFromSquare ||
                          prev.upperCut.milliDegreesFromSquare != c.upperCut.milliDegreesFromSquare,
                      "DUPLICATE_LAYOUT");
        }
    }

public:
    bool active() const { return seq != 0; }
    void abort() { seq = 0; }
    void tick(uint32_t now) {
        if (active() && now - touched >= 30000) abort();
    }
    bool matches(int32_t revision) const { return active() && revision == staged.revision; }
    bool complete() const { return active() && part == Part::Done; }
    ConfigImage &image() { return staged; }
    const char *begin(const V1::Request &r, uint32_t now) {
        ConfigFields f(r.payload.as<JsonObjectConst>());
        f.require(f.integer("schemaVersion") == 2, "UNSUPPORTED_SCHEMA");
        const int count = f.integer("layoutCount", 1, 8);
        const int points = f.integer("pressurePointCount", 0, 8);
        f.require(points != 1);
        if (f.result()) return f.result();
        staged = ConfigImage{};
        staged.layoutCount = count;
        staged.machine.pressure.count = points;
        staged.revision = r.revision;
        touched = now;
        seq = 1;
        next(Part::General);
        return nullptr;
    }
    const char *set(const V1::Request &r, uint32_t now) {
        if (complete()) return "CONFIG_ORDER";
        ConfigFields f(r.payload.as<JsonObjectConst>());
        static const char *sections[] = {"general",    "startup",       "forward", "reverse", "eject",
                                         "geometry",   "clamps",        "axis",    "wheel",   "tool",
                                         "speedPoint", "pressurePoint", "layout"};
        f.require(f.integer("seq") == seq, "CONFIG_ORDER");
        f.require(!strcmp(f.word("section"), sections[unsigned(part)]), "CONFIG_ORDER");
        // Only the current, unaccepted slot can be written. A retry replaces
        // all its fields. Advance the cursor only after exact validation.
        auto &c = staged.machine;
        auto &h = c.home;
        auto &g = c.geometry;
        switch (part) {
        case Part::General:
            staged.toleranceUm = f.scaled("lengthToleranceMm", 0, 100);
            staged.idleMs = f.integer("spindleIdleMs", 1, 600000);
            c.motionTimeoutMs = f.integer("motionTimeoutMs");
            c.maxFeedUmPerSecond = f.rate("maxFeedMmPerSec");
            c.fullScaleCurrentUa = f.scaled("fullScaleCurrentMa", 0.001, 20);
            c.minimumPressureMv = f.integer("minimumPressureMv", 1, 9999);
            c.minimumMilliPsi = f.scaled("minimumPressurePsi", 0);
            f.require(bool(c.pressure.count) == bool(c.minimumMilliPsi));
            staged.enableIndicators = f.flag("enableIndicators");
            staged.enableSpindleTest = f.flag("enableSpindleTest");
            break;
        case Part::Startup:
            c.startup.yHomeOffsetUm = f.scaled("yHomeOffsetMm");
            c.startup.zHomeOffsetUm = f.scaled("zHomeOffsetMm");
            c.startup.zParkUm = f.scaled("zParkMm");
            c.startup.phaseTimeoutMs = f.integer("startupTimeoutMs", 2001);
            c.zClearanceUm = f.scaled("zClearanceMm");
            break;
        case Part::Forward:
            c.loadingTimeoutMs = f.integer("loadingTimeoutMs",1,60000);
            h.forwardSeekVelocityUmPerSecond = f.rate("loadingVelocityMmPerSec");
            h.fineVelocityUmPerSecond = f.rate("fineVelocityMmPerSec");
            h.forwardSlowVelocityUmPerSecond = f.rate("forwardSlowVelocityMmPerSec");
            h.backoffVelocityUmPerSecond = f.rate("backoffVelocityMmPerSec");
            h.backoffUm = f.scaled("backoffMm");
            h.forwardBeamOffsetUm = f.scaled("forwardBeamOffsetMm");
            if (f.has("forwardReferenceMm")) (void)f.scaled("forwardReferenceMm"); // retired schema 2 field
            break;
        case Part::Reverse:
            h.reverseStartUm = f.scaled("reverseStartMm");
            h.reverseFastVelocityUmPerSecond = f.rate("reverseFastVelocityMmPerSec");
            h.reverseSlowVelocityUmPerSecond = f.rate("reverseSlowVelocityMmPerSec");
            h.reverseBeamOffsetUm = f.scaled("reverseBeamOffsetMm");
            if (f.has("reverseReferenceMm")) (void)f.scaled("reverseReferenceMm"); // retired schema 2 field
            h.phaseTimeoutMs = f.integer("homingTimeoutMs", 501);
            break;
        case Part::Eject:
            c.eject.seekVelocityUmPerSecond = f.rate("ejectVelocityMmPerSec");
            if (f.has("ejectReleaseVelocityMmPerSec")) {
                c.eject.advanceVelocityUmPerSecond = f.rate("ejectReleaseVelocityMmPerSec");
                c.eject.releaseMarginUm = f.scaled("ejectReleaseMarginMm", 0.001);
            } else {
                c.eject.advanceVelocityUmPerSecond = f.rate("ejectAdvanceVelocityMmPerSec");
                c.eject.releaseMarginUm = 0;
            }
            c.eject.timeoutMs = f.integer("ejectTimeoutMs");
            break;
        case Part::Geometry:
            g.driveXUm[0] = f.scaled("drive1Xmm");
            g.driveXUm[1] = f.scaled("drive2Xmm");
            g.driveXUm[2] = f.scaled("drive3Xmm");
            g.driveXUm[3] = f.scaled("drive4Xmm");
            g.beam1 = {f.scaled("beam1Xmm"), f.scaled("beam1Zmm")};
            g.beam2 = {f.scaled("beam2Xmm"), f.scaled("beam2Zmm")};
            g.beam3 = {f.scaled("beam3Xmm"), f.scaled("beam3Zmm")};
            break;
        case Part::Clamps:
            c.clamps.linealDirection = f.integer("linealDirection", -1, 1);
            c.clamps.exitXUm = f.scaled("exitXmm");
            c.clamps.uncertaintyUm = f.scaled("uncertaintyMm", 0.001);
            c.clamps.maxTickMs = f.integer("maxTickMs", 1, 59999);
            break;
        case Part::Axis:
            axis(f, c);
            break;
        case Part::Wheel: {
            f.require(f.integer("wheel") == int(index + 1), "CONFIG_ORDER");
            auto &w = c.clamps.wheels[index];
            w.xUm = f.scaled("xMm");
            const int up = f.integer("raiseTimeMs", 1, 60000);
            const int down = f.integer("lowerTimeMs", 1, 60000);
            w.responseTimeMs = up > down ? up : down;
            w.halfFootprintUm = f.has("halfFootprintMm") ? f.scaled("halfFootprintMm", 0.001) : 0;
            w.marginUm = f.scaled("safetyMarginMm", 0);
            f.require(w.halfFootprintUm || w.marginUm);
            break;
        }
        case Part::Tool:
            tool(f, c.tools[index]);
            break;
        case Part::Speed: {
            f.require(f.integer("tool") == int(index + 1), "CONFIG_ORDER");
            auto &p = c.tools[index].speed.points[point];
            p.x = f.integer("rpm", 0, 24000);
            p.y = f.scaled("outputMa", 0, 20);
            break;
        }
        case Part::Pressure: {
            auto &p = c.pressure.points[point];
            p.x = f.integer("inputMv", 0, 10000);
            p.y = f.scaled("pressurePsi", 0);
            break;
        }
        case Part::Layout:
            layout(f, staged.layouts[index]);
            break;
        case Part::Done:
            return "CONFIG_ORDER";
        }
        if (f.result()) return f.result();
        ++seq;
        touched = now;
        switch (part) {
        case Part::Axis:
            if (++index == 3) next(Part::Wheel);
            break;
        case Part::Wheel:
            if (++index == 4) next(Part::Tool);
            break;
        case Part::Tool:
            if (c.tools[index].speed.count)
                part = Part::Speed;
            else
                nextTool();
            break;
        case Part::Speed:
            if (++point == c.tools[index].speed.count) nextTool();
            break;
        case Part::Pressure:
            if (++point == c.pressure.count) next(Part::Layout);
            break;
        case Part::Layout:
            if (++index == staged.layoutCount) next(Part::Done);
            break;
        default:
            next(Part(unsigned(part) + 1));
        }
        return nullptr;
    }
};
