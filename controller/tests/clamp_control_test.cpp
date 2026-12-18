#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/clamp_control.h"

struct Valves {
    bool down[4]{};
    unsigned writes = 0;
    void writeWheel(size_t i, bool value) {
        CHECK(i < 4);
        down[i] = value;
        ++writes;
    }
};
using Manager = ClampControl<Valves>;

int main() {
    // Synthetic only. A 5 ms loop gap plus a 10 ms valve time at 1 m/s
    // reserves 15 mm in both directions, before contact and uncertainty.
    ClampConfig c{true,true,true,1,
        {{0,10,1000,0,0},{50000,10,1000,0,0},{100000,10,1000,0,0},{150000,10,1000,0,0}},
        {{LinealProfile::Mullion,LinealEnd::LowerX,0,{},true},
         {LinealProfile::Mullion,LinealEnd::UpperX,45000,{0,5000,0,0},true}},
        LinealProfile::Mullion,{true,0},{true,45000},100000,20000,75000,10000,170000,1000,5,2,-10000,50000,150000};
    CHECK(Manager::valid(c,1000000));
    Valves v;
    Manager m(v);
    m.begin(c,1000000,UINT32_MAX-5);
    CHECK(m.tick(UINT32_MAX,0,true) && m.state() == ClampState::Raising);
    CHECK(m.tick(4,0,true) && m.state() == ClampState::Seeking);
    CHECK(m.prepare(1000000,4));
    CHECK(m.captureLeading(0));
    CHECK(m.tick(9,0,true) && m.commandedDown() == 1);
    CHECK(m.tick(14,0,true) && v.writes == 5);
    for (int i = 1; i <= 10; ++i) CHECK(m.tick(14+5*i,5000*i,true));
    CHECK(m.commandedDown() == 3); // supported after the cut inset clears
    CHECK(m.tick(69,55000,true) && m.commandedDown() == 3 && m.drillReady());
    CHECK(m.reference(true,-12345));
    CHECK(m.tick(74,-12345,true) && m.leadingUm() == 75000);
    CHECK(m.tick(79,-12345,true) && m.drillReady());
    CHECK(m.tick(84,-7345,true) && m.commandedDown() == 3);
    CHECK(m.tick(89,-2345,true) && m.commandedDown() == 2); // lift before trailing edge
    m.stopped();
    CHECK(m.prepare(-1000000,89));
    CHECK(m.tick(94,-7345,true) && m.commandedDown() == 2); // finish raising on reversal
    CHECK(m.tick(99,-12345,true) && m.commandedDown() == 3);
    CHECK(!m.reference(false,0) && m.state() == ClampState::Fault);
    CHECK(!m.drillReady() && !m.exited());

    c.linealDirection = -1;
    c.leadingAtBeam1Um = 130000; c.leadingAtBeam3Um = 75000; c.exitXUm = -20000;
    CHECK(Manager::valid(c,1000000));
    c.trailingAtBeam1Um = 220000;
    m.begin(c,1000000,0);
    CHECK(m.tick(5,0,true) && m.tick(10,0,true) && m.prepare(1000000,10) && m.captureLeading(0));
    CHECK(m.tick(15,0,true) && m.commandedDown() == 8);
    CHECK(m.tick(20,5000,true) && m.leadingUm() == 125000 && m.trailingUm() == 225000);
    CHECK(!m.tick(26,5000,true) && m.state() == ClampState::Fault);
    c.maxTickMs = 0;
    CHECK(!Manager::valid(c,1000000));
    c.maxTickMs = 5; c.upperCut.known = false;
    CHECK(!Manager::valid(c,1000000));
    c.upperCut.known = true; c.rules[1].verified = false;
    CHECK(!Manager::valid(c,1000000));
}
