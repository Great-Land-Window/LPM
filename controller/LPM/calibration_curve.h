#pragma once
#include <stdint.h>

// Small monotone calibration tables. RPM -> microamps or mV -> milli-psi.
// Callers check the domain first. Never extrapolate beyond measured points.
struct CalibrationCurve {
    static constexpr unsigned capacity = 8;
    struct Point {
        uint32_t x, y;
    };
    Point points[capacity];
    unsigned count;

    bool valid() const {
        if (count < 2 || count > capacity) return false;
        for (unsigned i = 1; i < count; ++i)
            if (points[i - 1].x >= points[i].x || points[i - 1].y >= points[i].y) return false;
        return true;
    }
    bool read(uint32_t x, uint32_t &y) const {
        if (!valid() || x < points[0].x) return false;
        for (unsigned i = 1; i < count; ++i) {
            const Point &a = points[i - 1], &b = points[i];
            if (x > b.x) continue;
            y = a.y + uint64_t(x - a.x) * (b.y - a.y) / (b.x - a.x);
            return true;
        }
        return false;
    }
};
