#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/clamp_control.h"
#include "../LPM/machine_geometry.h"

struct FakeWheels {
    void writeWheel(size_t, bool) {}
};

int main() {
    // Nominal positions, synthetic timing approvals, footprint and stock.
    ClampConfig c{true,true,true,1,
        {{-265000,100,1000,0,0},{-75000,100,1000,0,0},
         {55000,100,1000,0,0},{245000,100,1000,0,0}},
        {{LinealProfile::Frame,LinealEnd::LowerX,0,{},true},
         {LinealProfile::Frame,LinealEnd::UpperX,0,{},true}},
        LinealProfile::Frame,{true,0},{true,0},1000000,
        -308000,37000,37000,380000,1000,10,2,-308000,400000,2000000};
    FakeWheels hw;
    ClampControl<FakeWheels> m(hw);
    CHECK(m.valid(c, xSpeedCeilingUmPerSecond));
    m.begin(c, xSpeedCeilingUmPerSecond, 0);
    int32_t target;
    CHECK(!m.holeMotorTargetUm(250000, 0, target));
    for (uint32_t ms = 1; ms <= 100; ++ms) CHECK(m.tick(ms, 0,true));
    CHECK(m.prepare(1000000,100) && m.captureLeading(0));
    // 100 mm response + 10 mm sampling + 1 mm footprint + 1 mm uncertainty.
    for (int mm = 1; mm <= 345; ++mm) {
        CHECK(m.tick(100 + mm, mm * 1000,true));
        if (mm == 44) CHECK(m.commandedDown() == 0);
        if (mm == 45) CHECK(m.commandedDown() == 1);
    }
    CHECK(m.reference(true, 37000) && m.leadingUm() == 37000 && m.commandedDown() == 3);
    CHECK(m.holeMotorTargetUm(250000, 0, target) && target == 250000);
    CHECK(m.holeMotorTargetUm(250000, -50000, target) && target == 200000);
    CHECK(!m.holeMotorTargetUm(-1, 0, target));
    CHECK(!m.holeMotorTargetUm(1000001, 0, target));
    for (int mm = 38; mm <= 1037; ++mm) {
        CHECK(m.tick(408 + mm, mm * 1000, mm < 692));
        if (mm == 623) CHECK(m.commandedDown() == 15);
        if (mm == 624) CHECK(m.commandedDown() == 14);
    }
    CHECK(m.trailingUm() == 37000 && m.reference(false, 0));
    CHECK(m.holeMotorTargetUm(900000, 0, target) && target == -137000);
    CHECK(m.tick(1446, -1000,true) && m.leadingUm() == 1036000);
    CHECK(m.holeMotorTargetUm(900000, 0, target) && target == -137000);
}
