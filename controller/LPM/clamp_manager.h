#pragma once
#include "clamp_geometry.h"
#include "lineal_length.h"

// Wheel indices 0..3 correspond to clamp numbers 1..4.
enum class LinealEnd : uint8_t { LowerX, UpperX };
struct EndCut {
    bool known;
    int32_t milliDegreesFromSquare; // signed, in the installed orientation
};
struct ClampEndRule {
    LinealProfile profile;
    LinealEnd end;
    int32_t milliDegreesFromSquare;
    uint32_t insetUm[4]; // unsupported length from this end at each contact track
    bool verified;
};
struct ClampWheel {
    int64_t xUm;
    uint32_t responseTimeMs, halfFootprintUm, marginUm, extraTravelUm;
};
struct ClampLayout {
    bool verified;
    ClampWheel wheels[4];
    const ClampEndRule *rules;
    size_t ruleCount;
};
struct LinealSnapshot {
    LinealProfile profile;
    EndCut lowerCut, upperCut;
    bool positionValid;
    int64_t minXUm, maxXUm;
    int32_t velocityUmPerSecond;
    uint32_t uncertaintyUm;
};
struct ClampPlan {
    ClampGeometryDecision wheel[4];
};

// Evaluate all four wheels from one snapshot. No actuator commands or motion
// permissions. Recompute after every position, speed or configuration change.
inline ClampPlan planClamps(const ClampLayout &layout, const LinealSnapshot &s,
                             int64_t remainingUm = INT64_MAX) {
    ClampPlan plan{}; // Unknown for every wheel
    if (!layout.verified || !s.positionValid || !s.lowerCut.known || !s.upperCut.known ||
        s.profile < LinealProfile::Frame || s.profile > LinealProfile::DoorSash ||
        !layout.rules || layout.ruleCount > 256 || s.minXUm >= s.maxXUm ||
        s.minXUm < -1000000000LL || s.maxXUm > 1000000000LL) return plan;

    const ClampEndRule *lower = nullptr, *upper = nullptr;
    for (size_t i = 0; i < layout.ruleCount; ++i) {
        const ClampEndRule &r = layout.rules[i];
        if (r.profile != s.profile) continue;
        if (r.end == LinealEnd::LowerX &&
            r.milliDegreesFromSquare == s.lowerCut.milliDegreesFromSquare) {
            if (lower || !r.verified) return plan;
            lower = &r;
        } else if (r.end == LinealEnd::UpperX &&
                   r.milliDegreesFromSquare == s.upperCut.milliDegreesFromSquare) {
            if (upper || !r.verified) return plan;
            upper = &r;
        }
    }
    if (!lower || !upper) return plan;
    const int64_t length = s.maxXUm - s.minXUm;
    for (size_t i = 0; i < 4; ++i) {
        const ClampWheel &w = layout.wheels[i];
        const ClampAllowedZone zone{lower->insetUm[i], length - upper->insetUm[i]};
        if (zone.beginUm >= zone.endUm) {
            plan.wheel[i] = ClampGeometryDecision::OutsideZone;
            continue;
        }
        plan.wheel[i] = evaluateClampGeometry({
            layout.verified, s.positionValid, s.minXUm, s.maxXUm, w.xUm,
            s.velocityUmPerSecond, w.responseTimeMs, w.halfFootprintUm, w.marginUm,
            s.uncertaintyUm, w.extraTravelUm, &zone, 1}, remainingUm);
    }
    return plan;
}
