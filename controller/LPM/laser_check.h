#pragma once
#include <stdint.h>

// Optional bench-only test. Requires an empty path and confirmed polarities.
// One emitter at a time. Expect dark -> matching receiver only -> dark.
class LaserCheck {
public:
    bool running() const { return phase_ != Idle; }
    const char *result() const { return result_; }
    unsigned channel() const { return channel_+1; }
    bool start(uint32_t now) {
        if (running()) return false;
        channel_=0;
        result_="running";
        phase_=Dark;
        last_=since_=now;
        return true;
    }
    template<class Device>
    void tick(Device &d,uint32_t now,bool permitted) {
        if (!running()) return;
        if (!permitted || now-last_>100) {
            finish(d,"aborted");
            return;
        }
        last_=now;
        // Provisional settling interval, followed by a stable observation window.
        const uint32_t elapsed=now-since_;
        if (elapsed<200) return;
        const unsigned expected=phase_==Lit ? 7u^(1u<<channel_) : 7u;
        if (d.darkMask()!=expected) {
            finish(d,phase_==Lit?"unexpected receiver pattern":"expected all dark");
            return;
        }
        if (elapsed<300) return;
        since_=now;
        if (phase_==Dark) {
            d.emitter(channel_,true);
            phase_=Lit;
        } else if (phase_==Lit) {
            d.emitter(channel_,false);
            phase_=ReturnDark;
        } else if (channel_==2) finish(d,"pass");
        else {
            ++channel_;
            d.emitter(channel_,true);
            phase_=Lit;
        }
    }
private:
    template<class Device>
    void finish(Device &d,const char *result) {
        d.emitter(channel_,false);
        phase_=Idle;
        result_=result;
    }
    enum Phase { Idle, Dark, Lit, ReturnDark } phase_=Idle;
    unsigned channel_=0;
    uint32_t last_=0,since_=0;
    const char *result_="not run";
};
