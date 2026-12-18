#pragma once
#include <stdint.h>

// Front view, spindle 2 at X=0. Physical dimensions are provisional until
// measured. This ceiling applies even when a job requests a higher speed.
constexpr uint32_t xSpeedCeilingUmPerSecond = 1000000;

struct BeamXZ {
    int32_t xUm, zUm;
};
struct MachineGeometry {
    int32_t driveXUm[4];
    BeamXZ beam1, beam2, beam3;
};

inline MachineGeometry nominalMachineGeometry() {
    return {{-385000, -131000, 123000, 376000},
            {-308000, 43000}, {37000, 57000}, {37000, 32000}};
}
