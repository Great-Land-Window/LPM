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
        {{0,10,1000,0},{50000,10,1000,0},{100000,10,1000,0},{150000,10,1000,0}},
        {{LinealProfile::Mullion,LinealEnd::LowerX,0,{},true},
         {LinealProfile::Mullion,LinealEnd::UpperX,45000,{0,5000,0,0},true}},
        LinealProfile::Mullion,{true,0},{true,45000},100000,20000,75000,10000,170000,1000,5,2,-10000,50000,150000};
    CHECK(Manager::valid(c,1000000));
    auto cad = c;
    const int32_t x[] = {-265000,-75000,55000,245000};
    for (unsigned i=0; i<4; ++i) cad.wheels[i] = {x[i],100,0,30000};
    cad.uncertaintyUm=2000;
    cad.maxTickMs=10;
    cad.trailingAtBeam1Um=cad.leadingAtBeam1Um=-308000;
    cad.leadingAtBeam3Um=37000;
    cad.exitXUm=450000;
    cad.upperCut.milliDegreesFromSquare=cad.rules[1].milliDegreesFromSquare=0;
    cad.rules[1].insetUm[1]=0;
    cad.minimumLengthUm=400000;
    cad.maximumLengthUm=2000000;
    cad.lengthUm=0;
    CHECK(Manager::valid(cad,300000));
    CHECK(Manager::loadingLimit(cad,300000)==300000);
    cad.lengthUm=400000;
    CHECK(Manager::loadingLimit(cad,300000)==300000);
    // CAD handoff thresholds at 300 mm/s with provisional contact insets.
    const int insets[] = {0,7500,52000,69000};
    for (int inset : insets) {
        for (auto &rule : cad.rules)
            for (auto &end : rule.insetUm) end = inset;
        int required = 320000 + 2*inset;
        CHECK(Manager::feedLimit(cad,required,300000)==300000);
        CHECK(Manager::feedLimit(cad,required-1,300000)<300000);
        cad.trailingAtBeam1Um = inset == 0 ? -308000 : inset == 7500 ? -333500 : -351000;
        CHECK(Manager::searchLimit(cad,300000)==300000);
        auto load = cad;
        load.lengthUm = 0;
        load.minimumLengthUm = inset == 0 ? 350000 : inset == 7500 ? 400000 :
                               inset == 52000 ? 450000 : 500000;
        load.profile = load.rules[0].profile = load.rules[1].profile =
            inset == 0 ? LinealProfile::Mullion : inset == 7500 ? LinealProfile::Frame :
            inset == 52000 ? LinealProfile::Sash : LinealProfile::DoorSash;
        load.leadingAtBeam1Um = inset == 0 ? -308000 : inset == 7500 ? -282500 : -265000;
        load.leadingAtBeam3Um = inset == 0 ? 37000 : inset == 7500 ? 73500 : 69000;
        load.upperCut.milliDegreesFromSquare = load.rules[1].milliDegreesFromSquare =
            inset == 0 ? 0 : inset == 7500 ? 45000 : -45000;
        load.lowerCut.milliDegreesFromSquare = load.rules[0].milliDegreesFromSquare =
            -load.upperCut.milliDegreesFromSquare;
        CHECK(Manager::valid(load,300000));
        Valves valves;
        Manager search(valves);
        search.begin(load,300000,0);
        uint32_t now = 0;
        while (now < 100) CHECK(search.tick(now+=10,0,false));
        CHECK(search.prepare(300000,now) && search.captureLeading(0));
        const int distance = load.minimumLengthUm + load.trailingAtBeam1Um - load.leadingAtBeam1Um;
        bool seated = false;
        for (int xPos=0; xPos<distance;) {
            xPos += distance-xPos < 3000 ? distance-xPos : 3000;
            CHECK(search.tick(now+=10,xPos,xPos<distance));
            CHECK(!valves.down[0]);
            if (!seated && valves.down[1]) {
                search.stopped();
                for (int j=0; j<10; ++j) CHECK(search.tick(now+=10,xPos,true));
                CHECK(!valves.down[0] && search.supported());
                CHECK(load.leadingAtBeam1Um+xPos < load.leadingAtBeam3Um);
                CHECK(search.prepare(300000,now));
                seated=true;
            }
        }
        CHECK(seated && search.lengthKnown() && search.supported());
        search.stopped();
        CHECK(search.tick(now+10,distance,false));
        CHECK(valves.down[0] == (inset != 69000));
        CHECK(search.prepare(-300000,now+10));
        if (valves.down[0]) CHECK(!search.settled()); // runtime stages reversal
        for (int j=2; j<=11; ++j) CHECK(search.tick(now+10*j,distance,false));
        CHECK(search.settled());
    }
    for (auto &rule : cad.rules)
        for (auto &end : rule.insetUm) end = 0;
    cad.trailingAtBeam1Um=-308000;
    cad.wheels[0].marginUm=0;
    CHECK(!Manager::valid(cad,300000));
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
