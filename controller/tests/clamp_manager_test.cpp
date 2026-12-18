#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/clamp_manager.h"

using Decision = ClampGeometryDecision;
static void expectAll(const ClampPlan &p, Decision d) {
    for (auto wheel : p.wheel) CHECK(wheel == d);
}

int main() {
    // Synthetic machine, dimensions and verification flags for host tests only.
    ClampEndRule rules[] = {
        {LinealProfile::Frame, LinealEnd::LowerX, 45000, {10000,10000,10000,10000}, true},
        {LinealProfile::Frame, LinealEnd::UpperX, 0, {5000,5000,5000,5000}, true},
        {LinealProfile::Frame, LinealEnd::LowerX, -45000, {20000,10000,10000,10000}, true},
        {LinealProfile::Sash, LinealEnd::UpperX, 0, {5000,5000,5000,20000}, true},
        {LinealProfile::Sash, LinealEnd::LowerX, 45000, {10000,10000,10000,10000}, true}
    };
    ClampLayout layout{true, {{-35000,100,1000,0,0}, {-15000,100,1000,0,0},
                              {15000,100,1000,0,0}, {40000,100,1000,0,0}}, rules, 5};
    LinealSnapshot s{LinealProfile::Frame, {true,45000}, {true,0}, true, -50000,50000,0,0};
    expectAll(planClamps(layout,s), Decision::InsideZone);
    s.velocityUmPerSecond = 50000;
    auto p = planClamps(layout,s);
    CHECK(p.wheel[0] == Decision::OutsideZone && p.wheel[3] == Decision::InsideZone);
    s.velocityUmPerSecond = -50000;
    p = planClamps(layout,s);
    CHECK(p.wheel[0] == Decision::InsideZone && p.wheel[3] == Decision::OutsideZone);
    s.velocityUmPerSecond = 0;
    s.lowerCut.milliDegreesFromSquare = -45000;
    CHECK(planClamps(layout,s).wheel[0] == Decision::OutsideZone);
    s.lowerCut.milliDegreesFromSquare = 45000;
    s.profile = LinealProfile::Sash;
    CHECK(planClamps(layout,s).wheel[3] == Decision::OutsideZone);
    s.profile = LinealProfile::DoorSash;
    expectAll(planClamps(layout,s), Decision::Unknown);
    s.profile = LinealProfile::Mullion;
    expectAll(planClamps(layout,s), Decision::Unknown);
    s.profile = LinealProfile::Frame;
    s.upperCut.known = false;
    expectAll(planClamps(layout,s), Decision::Unknown);
    s.upperCut.known = true;
    s.maxXUm = -38000;
    expectAll(planClamps(layout,s), Decision::OutsideZone);
    s.maxXUm = 50000;
    rules[4] = rules[0];
    expectAll(planClamps(layout,s), Decision::Unknown);
    layout.ruleCount = 4;
    rules[0].verified = false;
    expectAll(planClamps(layout,s), Decision::Unknown);
}
