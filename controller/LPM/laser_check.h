#pragma once
#include <stdint.h>

// Shared by startup and the optional bench test. Requires an empty path and confirmed polarities.
// One emitter at a time. Expect dark -> matching receiver only -> dark.
class LaserCheck {
public:
    enum class Timing { Bench, Startup };
    static constexpr uint32_t startupSettleMs = 75;
    static constexpr uint32_t startupObserveMs = 25;
    explicit LaserCheck(Timing timing = Timing::Bench) : timing_(timing) {}
    bool running() const { return phase_ != Idle; }
    bool passed() const { return passed_; }
    const char *result() const { return result_; }
    unsigned channel() const { return channel_+1; }
    bool start(uint32_t now) {
        if (running()) return false;
        observing_=false;
        passed_=false;
        channel_=0;
        result_="running";
        phase_=Dark;
        last_=since_=now;
        return true;
    }
    template<class Device>
    void cancel(Device &d) {
        if (running()) finish(d,"aborted");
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
        const bool quick=timing_==Timing::Startup;
        if (elapsed<(quick ? startupSettleMs : 200u)) return;
        const unsigned expected=phase_==Lit ? 7u^(1u<<channel_) : 7u;
        if (d.darkMask()!=expected) {
            finish(d,phase_==Lit?"unexpected receiver pattern":"expected all dark");
            return;
        }
        if (quick) {
            // A late first sample cannot satisfy the entire observation window.
            if (!observing_) { observing_=true; observedAt_=now; }
            if (now-observedAt_<startupObserveMs) return;
            observing_=false;
        } else if (elapsed<300) return;
        since_=now;
        if (phase_==Dark) {
            d.emitter(channel_,true);
            phase_=Lit;
        } else if (phase_==Lit) {
            d.emitter(channel_,false);
            phase_=ReturnDark;
        } else if (channel_==2) { passed_=true; finish(d,"pass"); }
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
    Timing timing_;
    uint32_t observedAt_=0;
    bool observing_=false;
    bool passed_=false;
    unsigned channel_=0;
    uint32_t last_=0,since_=0;
    const char *result_="not run";
};
