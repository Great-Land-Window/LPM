#include "../LPM/laser_check.h"
#include <assert.h>
#include <string.h>

struct FakeLight {
    unsigned on=0;
    int overrideMask=-1;
    unsigned darkMask() { return overrideMask<0 ? 7u^on : unsigned(overrideMask); }
    void emitter(unsigned channel,bool value) {
        assert(channel<3);
        if (value) { assert(!on); on=1u<<channel; }
        else on &= ~(1u<<channel);
    }
};
int main() {
    FakeLight hw;
    LaserCheck test;
    uint32_t start=UINT32_MAX-80;
    assert(test.start(start) && !test.start(start));
    for (unsigned t=0;t<=2100;t+=50) {
        test.tick(hw,start+t,true);
        unsigned phase=t/300;
        assert(hw.on==(phase<7 && phase%2 ? 1u<<(phase/2) : 0));
    }
    assert(!test.running() && !strcmp(test.result(),"pass"));
    for (int reason=0;reason<5;++reason) {
        hw.overrideMask=-1;
        assert(test.start(0));
        for (unsigned t=0;t<=300;t+=100) test.tick(hw,t,true);
        assert(hw.on==1);
        if (reason==0) test.tick(hw,301,false);
        else if (reason==1) test.tick(hw,401,true);
        else {
            // blocked, swapped receivers, or stuck clear after switch-off
            hw.overrideMask=reason==2 ? 7 : reason==3 ? 5 : 6;
            for (unsigned t=400;t<=800;t+=100) test.tick(hw,t,true);
        }
        assert(!hw.on && !test.running() && strcmp(test.result(),"pass"));
    }
    hw.overrideMask=0;
    assert(test.start(0));
    test.tick(hw,100,true); test.tick(hw,200,true);
    assert(!test.running() && !hw.on);
}
