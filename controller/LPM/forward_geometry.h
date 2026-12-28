#pragma once
#include "axis_driver_units.h"
#include "clamp_control.h"
#include "lineal_home_task.h"
#include "machine_geometry.h"

// A zero slowdown distance selects automatic planning for the signed cut.
inline bool resolveForward(const MachineGeometry &g, const ClampConfig &c,
                           const AxisDriverUnits &x, LinealHomeConfig &h) {
    if (h.forwardBeamOffsetUm) return true;
    const int dir = c.linealDirection;
    const auto &cut = dir > 0 ? c.upperCut : c.lowerCut;
    const int angle = cut.milliDegreesFromSquare;
    if ((dir != 1 && dir != -1) || angle <= -90000 || angle >= 90000 ||
        !x.accelerationCountsPerSecond2 || !c.maxTickMs || !c.uncertaintyUm ||
        h.forwardSeekVelocityUmPerSecond <= 0 || g.beam2.zUm <= g.beam3.zUm) return false;

    // X(z) changes with the signed end slope even above the wheel track.
    const double slope = tan(angle * (3.141592653589793 / 180000.0));
    auto travel = [&](const BeamXZ &b) {
        return dir * ((double(b.xUm) - g.beam1.xUm) - (double(b.zUm) - g.beam1.zUm) * slope);
    };
    const double b2 = travel(g.beam2), b3 = travel(g.beam3);
    const double earliest = b2 < b3 ? b2 : b3;
    const double expected = c.leadingAtBeam1Um + dir * b3;
    if (fabs(expected - c.leadingAtBeam3Um) > c.uncertaintyUm) return false;

    // Allow a full normal stop from seek speed, one sample interval,
    // tracking uncertainty and one X count. Never round the trigger later.
    const double v = h.forwardSeekVelocityUmPerSecond;
    const double a = x.accelerationCountsPerSecond2 * 1000.0 / x.countsPerMm;
    const double reserve = v*v/(2*a) + v*c.maxTickMs/1000.0 +
                           c.uncertaintyUm + 1000.0/x.countsPerMm;
    int32_t trigger;
    if (!LinearUnits::roundedInt32(floor(earliest - reserve), trigger) || trigger <= 0)
        return false;
    h.forwardBeamOffsetUm = trigger;
    return true;
}

// For a straight cut, the rightmost tip is at the top for a positive
// slope and at roller zero for a negative slope. Reverse this for the left tip.
inline bool projectBeamTips(const MachineGeometry &g, int32_t overallUm, ClampConfig &c) {
    if (overallUm <= 0 || (c.linealDirection != 1 && c.linealDirection != -1)) return false;
    auto event = [&](const BeamXZ &beam, bool leading, int32_t &out) {
        const bool right = leading == (c.linealDirection > 0);
        const EndCut &cut = right ? c.upperCut : c.lowerCut;
        const int32_t angle = cut.milliDegreesFromSquare;
        if (!cut.known || angle <= -90000 || angle >= 90000 ||
            beam.zUm < 0 || beam.zUm > overallUm) return false;
        const int32_t tipZ = right == (angle > 0) ? overallUm : 0;
        const double slope = tan(angle * (3.141592653589793 / 180000.0));
        return LinearUnits::roundedInt32(beam.xUm + (tipZ - beam.zUm) * slope, out) &&
               out >= -1000000000 && out <= 1000000000;
    };
    return event(g.beam1, true, c.leadingAtBeam1Um) &&
           event(g.beam1, false, c.trailingAtBeam1Um) &&
           event(g.beam3, true, c.leadingAtBeam3Um) &&
           event(g.beam2, false, c.trailingAtBeam2Um);
}
