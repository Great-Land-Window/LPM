#pragma once
#include "machine_geometry.h"
#include <math.h>

// Diagnostic only. Compare like edges during one uninterrupted positive
// motor pass. Never extend travel or choose a clamp rule from this estimate.
struct EndSlope {
    int64_t beam2Minus3TravelUm;
    int32_t milliDegreesFromSquare; // positive when the upper edge is farther right
};

class BeamSweep {
public:
    void reset() { *this = BeamSweep{}; }

    // Both inputs must start clear for a leading edge, blocked for a trailing
    // edge. A pair first seen in one sample cannot resolve a near-square cut.
    void sample(int32_t motorUm, bool upperChanged, bool lowerChanged) {
        if (done_) return;
        if (!armed_) {
            if (upperChanged || lowerChanged) { done_ = true; return; }
            armed_ = true;
        } else if (motorUm < previous_ || (upper_ && !upperChanged) || (lower_ && !lowerChanged)) {
            done_ = true;
            return;
        }
        previous_ = motorUm;
        if (upperChanged && !upper_) { upper_ = true; atUpper_ = motorUm; }
        if (lowerChanged && !lower_) { lower_ = true; atLower_ = motorUm; }
        if (upper_ && lower_) {
            done_ = true;
            resolved_ = atUpper_ != atLower_;
        }
    }

    bool estimate(const MachineGeometry &g, int8_t direction, EndSlope &out) const {
        const int64_t dz = static_cast<int64_t>(g.beam2.zUm) - g.beam3.zUm;
        if (!resolved_ || dz <= 0 || (direction != 1 && direction != -1)) return false;
        const int64_t travel = (static_cast<int64_t>(atUpper_) - atLower_) * direction;
        const int64_t dx = static_cast<int64_t>(g.beam2.xUm) - g.beam3.xUm - travel;
        out = {travel, static_cast<int32_t>(lround(atan2(static_cast<double>(dx),
                                                         static_cast<double>(dz)) * 180000.0 / 3.141592653589793))};
        return true;
    }

private:
    bool armed_ = false, upper_ = false, lower_ = false, done_ = false, resolved_ = false;
    int32_t previous_ = 0, atUpper_ = 0, atLower_ = 0;
};
