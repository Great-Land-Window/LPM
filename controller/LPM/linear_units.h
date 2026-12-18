#pragma once
#include <math.h>
#include <stdint.h>

namespace LinearUnits {
constexpr int32_t umPerMm = 1000;

inline bool roundedInt32(double value, int32_t &result) {
    if (!isfinite(value)) return false;
    const double nearest = round(value);
    if (nearest < INT32_MIN || nearest > INT32_MAX) return false;
    result = static_cast<int32_t>(nearest);
    return true;
}

inline bool mmToUm(double mm, int32_t &um) {
    return roundedInt32(mm * umPerMm, um);
}

inline double umToMm(int32_t um) {
    return static_cast<double>(um) / umPerMm;
}

inline bool umToCounts(int32_t um, double countsPerMm, int32_t &counts) {
    return isfinite(countsPerMm) && countsPerMm > 0 &&
           roundedInt32(um * countsPerMm / umPerMm, counts);
}

inline bool countsToUm(int32_t counts, double countsPerMm, int32_t &um) {
    return isfinite(countsPerMm) && countsPerMm > 0 &&
           roundedInt32(static_cast<double>(counts) * umPerMm / countsPerMm, um);
}

// Applies to both velocity and acceleration. The time denominator is unchanged.
inline bool rateToCounts(uint32_t physicalRate, double countsPerMm,
                         uint32_t limit, uint32_t &rate) {
    const double raw = physicalRate * countsPerMm / umPerMm;
    if (!isfinite(raw) || raw < 1 || raw > limit) return false;
    rate = static_cast<uint32_t>(raw); // truncate the positive magnitude
    return true;
}
}
