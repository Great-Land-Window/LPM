#pragma once
#include "linear_units.h"

// ClearCore adapter only. Build all three axes before accepting a configuration.
struct AxisDriverUnits {
    double countsPerMm;
    uint32_t velocityCountsPerSecond;
    uint32_t accelerationCountsPerSecond2;
    uint32_t decelerationCountsPerSecond2;

    bool configure(double scale, uint32_t velocityUmPerSecond,
                   uint32_t accelerationUmPerSecond2, uint32_t decelerationUmPerSecond2) {
        countsPerMm = scale;
        return isfinite(scale) && scale > 0 &&
               LinearUnits::rateToCounts(velocityUmPerSecond, scale, INT32_MAX,
                                         velocityCountsPerSecond) &&
               LinearUnits::rateToCounts(accelerationUmPerSecond2, scale, UINT32_MAX,
                                         accelerationCountsPerSecond2) &&
               LinearUnits::rateToCounts(decelerationUmPerSecond2, scale, UINT32_MAX,
                                         decelerationCountsPerSecond2);
    }

    bool position(int32_t um, int32_t &counts) const {
        return LinearUnits::umToCounts(um, countsPerMm, counts) && (!um || counts);
    }

    bool velocity(int32_t umPerSecond, int32_t &countsPerSecond) const {
        const uint32_t magnitude = umPerSecond < 0 ? -static_cast<int64_t>(umPerSecond) : umPerSecond;
        uint32_t rate;
        if (!LinearUnits::rateToCounts(magnitude, countsPerMm, INT32_MAX, rate) ||
            rate > velocityCountsPerSecond) return false;
        countsPerSecond = umPerSecond < 0 ? -static_cast<int32_t>(rate) : static_cast<int32_t>(rate);
        return true;
    }

    bool travelUm(int32_t first, int32_t current, int32_t &um) const {
        const int64_t delta = static_cast<int64_t>(current) - first;
        if (delta < INT32_MIN || delta > INT32_MAX) return false;
        return LinearUnits::countsToUm(static_cast<int32_t>(delta), countsPerMm, um);
    }
};
