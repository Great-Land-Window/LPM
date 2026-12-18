#pragma once
#include <stddef.h>
#include <stdint.h>

// Pure geometry for planning and simulation. This is not connected to outputs.
// All linear dimensions are micrometres, measured in one fixed machine X frame.
// Workpiece zones use the same scale, with zero at the lower-X end of the
// lineal; they must be generated for this material AND actual lineal length.
struct ClampAllowedZone {
    int64_t beginUm; // inclusive, from lower-X lineal end
    int64_t endUm;   // inclusive, from lower-X lineal end
};

struct ClampGeometryInput {
    bool geometryVerified;       // dummy values must never be verified for hardware
    bool workpiecePositionValid;
    int64_t linealMinXUm;        // lower-X end in fixed machine coordinates
    int64_t linealMaxXUm;        // upper-X end in fixed machine coordinates
    int64_t clampXUm;            // fixed wheel centre in machine coordinates
    int32_t velocityUmPerSecond; // signed lineal velocity, not axis direction
    uint32_t responseTimeMs;     // full worst-case raise/lower + loop latency
    uint32_t halfFootprintUm;    // roller contact envelope along X
    uint32_t marginUm;           // additional clearance
    uint32_t positionUncertaintyUm;
    uint32_t extraTravelUm;      // bound for acceleration/braking/model error
    const ClampAllowedZone *allowedZones;
    size_t allowedZoneCount;
};

enum class ClampGeometryDecision : uint8_t {
    Unknown,        // invalid, incomplete, or unverified inputs
    OutsideZone,    // not fully inside one allowed region for the full horizon
    InsideZone      // geometry only; not proof the physical clamp is safe
};

inline ClampGeometryDecision evaluateClampGeometry(const ClampGeometryInput &in,
                                                     int64_t remainingUm = INT64_MAX) {
    if (remainingUm < 0 || !in.geometryVerified || !in.workpiecePositionValid ||
        in.linealMinXUm >= in.linealMaxXUm || !in.allowedZones ||
        in.allowedZoneCount == 0 || in.allowedZoneCount > 64 || !in.responseTimeMs ||
        in.responseTimeMs > 60000u)
        return ClampGeometryDecision::Unknown;

    // Use a bounded coordinate domain so signed arithmetic remains well-defined
    // even with malformed input from a future HMI.
    constexpr int64_t coordinateLimitUm = 1000000000LL; // 1 km each side
    if (in.linealMinXUm < -coordinateLimitUm || in.linealMaxXUm > coordinateLimitUm ||
        in.clampXUm < -coordinateLimitUm || in.clampXUm > coordinateLimitUm)
        return ClampGeometryDecision::Unknown;
    const int64_t length = in.linealMaxXUm - in.linealMinXUm;
    int64_t previousEnd = -1;
    for (size_t i = 0; i < in.allowedZoneCount; ++i) {
        const ClampAllowedZone &zone = in.allowedZones[i];
        if (zone.beginUm < 0 || zone.endUm < zone.beginUm || zone.endUm > length ||
            zone.beginUm <= previousEnd) return ClampGeometryDecision::Unknown;
        previousEnd = zone.endUm;
    }

    // A moving lineal changes the wheel's workpiece-relative coordinate. Round
    // predicted movement away from zero so integer truncation never shortens it.
    const int64_t product = static_cast<int64_t>(in.velocityUmPerSecond) * in.responseTimeMs;
    int64_t shift = product >= 0 ? (product + 999) / 1000 : -((-product + 999) / 1000);
    // A positional command stops at its target. Retain all static allowances.
    if (shift > remainingUm) shift = remainingUm;
    if (shift < -remainingUm) shift = -remainingUm;
    const int64_t current = in.clampXUm - in.linealMinXUm;
    const int64_t future = current - shift;
    const int64_t expansion = static_cast<int64_t>(in.halfFootprintUm) + in.marginUm +
                              in.positionUncertaintyUm + in.extraTravelUm;
    const int64_t lowest = (current < future ? current : future) - expansion;
    const int64_t highest = (current > future ? current : future) + expansion;
    for (size_t i = 0; i < in.allowedZoneCount; ++i) {
        if (lowest >= in.allowedZones[i].beginUm && highest <= in.allowedZones[i].endUm)
            return ClampGeometryDecision::InsideZone;
    }
    return ClampGeometryDecision::OutsideZone;
}
