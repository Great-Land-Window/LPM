#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/beam_sweep.h"

int main() {
    MachineGeometry g = nominalMachineGeometry();
    CHECK(g.driveXUm[0] == -385000 && g.driveXUm[1] == -131000 &&
          g.driveXUm[2] == 123000 && g.driveXUm[3] == 376000);
    CHECK(g.beam1.xUm == -308000 && g.beam1.zUm == 43000);
    CHECK(g.beam2.xUm == 37000 && g.beam2.zUm == 57000);
    CHECK(g.beam3.xUm == 37000 && g.beam3.zUm == 32000);
    BeamSweep scan;
    EndSlope result;
    scan.sample(-50000, false, false);
    scan.sample(-30000, true, false);
    CHECK(!scan.estimate(g, 1, result));
    scan.sample(-5000, true, true);
    CHECK(scan.estimate(g, 1, result) && result.milliDegreesFromSquare == 45000);
    CHECK(result.beam2Minus3TravelUm == -25000);
    scan.reset();
    scan.sample(0, false, false);
    scan.sample(12000, false, true);
    scan.sample(37000, true, true);
    CHECK(scan.estimate(g, 1, result) && result.milliDegreesFromSquare == -45000);
    g.beam2.xUm += 1000;
    CHECK(scan.estimate(g, 1, result) && result.milliDegreesFromSquare > -45000);
    scan.reset();
    scan.sample(0, false, false);
    scan.sample(1000, true, true);
    CHECK(!scan.estimate(g, 1, result)); // unresolved edge order
    scan.reset();
    scan.sample(0, false, false);
    scan.sample(1000, true, false);
    scan.sample(900, true, false);
    scan.sample(26000, true, true);
    CHECK(!scan.estimate(g, 1, result)); // reversal
    scan.reset();
    scan.sample(0, true, false);
    scan.sample(25000, true, true);
    CHECK(!scan.estimate(g, 1, result)); // first edge predates observation
}
