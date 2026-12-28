#include "../LPM/pressure_monitor.h"
#include <assert.h>

int main() {
    PressureMonitor p;
    CalibrationCurve c{};
    c.count = 2;
    c.points[0] = {2000, 0};
    c.points[1] = {10000, 100000};
    auto sample = [&](unsigned t, int mv) { return p.sample(t, mv, 4300, c, 30000); };
    for (unsigned i=0; i<100; i+=10) assert(!sample(i, 4480));
    assert(sample(100, 4480));
    assert(sample(110, 4880));
    double psi;
    assert(p.display(psi) && psi == 32);
    assert(sample(111, 4401));
    assert(!sample(112, 4400));
    assert(p.display(psi) && psi == 30);
    for (unsigned i=120; i<300; i+=10) assert(!sample(i, 4479));
    assert(!sample(300, 4480));
    for (unsigned i=350; i<450; i+=10) assert(!sample(i, 4480));
    assert(sample(450, 4480));
    assert(!sample(451, 1999) && !p.display(psi));
    PressureMonitor raw;
    for (unsigned i=0; i<=100; i+=10)
        assert(raw.sample(i,4400,4300,{},0) == (i==100));
    assert(!raw.display(psi));
    assert(!raw.sample(101,4300,4300,{},0));
}
