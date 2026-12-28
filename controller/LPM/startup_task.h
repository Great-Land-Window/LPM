#pragma once
#include <stdint.h>
#include "laser_check.h"

enum class StartupAxis : uint8_t { X, Y, Z };
enum class StartupMove : uint8_t { Running, Complete, Failed };
enum class StartupResult : uint8_t { Idle, Running, Complete, Rejected, LaserFault, Interrupted, Fault, TimedOut, Cancelled };

struct StartupConfig {
    int32_t yHomeOffsetUm;
    int32_t zHomeOffsetUm;
    int32_t zParkUm;
    uint32_t phaseTimeoutMs;
};

// The adapter implements safeOutputs(), hubPower(), estopActive(), fault(),
// configureAxes(), enable(axis), ready(axis), relativeUm(), parkZ(),
// moveStatus(), setReferenceUm(), stop(), emitter() and darkMask().
template <typename Hardware>
class StartupTask {
public:
    explicit StartupTask(Hardware &hardware) : h_(hardware) {}
    bool start(const StartupConfig &config, uint32_t now) {
        if (config.zHomeOffsetUm == INT32_MIN || result_ == StartupResult::Running || h_.darkMask() || config.phaseTimeoutMs <= 2000 ||
            config.phaseTimeoutMs >= 0x80000000UL) return false;
        cfg_ = config;
        h_.safeOutputs();
        allEmitters(false);
        check_.start(now);
        set(Phase::Check, now);
        result_ = StartupResult::Running;
        return true;
    }
    StartupResult tick(uint32_t now) {
        if (result_ != StartupResult::Running) return result_;
        if (h_.estopActive() || h_.fault()) return fail(StartupResult::Fault);
        // No motor power cycle or enable until all channels have passed.
        if (phase_ == Phase::Check) {
            check_.tick(h_, now, true);
            if (check_.running()) return result_;
            if (!check_.passed()) return fail(StartupResult::LaserFault);
            allEmitters(true);
            clearSeen_=false;
            set(Phase::VerifyClear, now);
            return result_;
        }
        if (phase_ == Phase::VerifyClear) {
            if (now - lastSample_ > 100 || (elapsed(now, LaserCheck::startupSettleMs) && h_.darkMask()))
                return fail(StartupResult::LaserFault);
            lastSample_ = now;
            if (!elapsed(now, LaserCheck::startupSettleMs)) return result_;
            if (!clearSeen_) { clearSeen_=true; clearSince_=now; }
            if (now-clearSince_ >= LaserCheck::startupObserveMs) {
                h_.hubPower(false);
                set(Phase::HubOff, now);
            }
            return result_;
        }
        if (h_.darkMask()) return fail(StartupResult::Interrupted);
        if (static_cast<uint32_t>(now - entered_) >= cfg_.phaseTimeoutMs)
            return fail(StartupResult::TimedOut);
        switch (phase_) {
        case Phase::Check: case Phase::VerifyClear: break;
        case Phase::HubOff:
            if (elapsed(now, 2000)) { h_.hubPower(true); set(Phase::PowerUp, now); }
            break;
        case Phase::PowerUp:
            if (elapsed(now, 2000)) {
                if (!h_.configureAxes() || !h_.enable(StartupAxis::Z)) return fail(StartupResult::Fault);
                set(Phase::WaitZ, now);
            } break;
        case Phase::WaitZ:
            if (h_.ready(StartupAxis::Z)) {
                if (!h_.enable(StartupAxis::Y)) return fail(StartupResult::Fault);
                set(Phase::WaitY, now);
            } break;
        case Phase::WaitY:
            if (h_.ready(StartupAxis::Y)) set(Phase::Settle, now);
            break;
        case Phase::Settle:
            if (elapsed(now, 1000)) {
                if (!h_.relativeUm(StartupAxis::Y, cfg_.yHomeOffsetUm)) return fail(StartupResult::Fault);
                set(Phase::MoveY, now);
            } break;
        case Phase::MoveY: {
            StartupMove s = h_.moveStatus(StartupAxis::Y);
            if (s == StartupMove::Failed) return fail(StartupResult::Fault);
            if (s == StartupMove::Complete) {
                if (!h_.setReferenceUm(StartupAxis::Y, 0)) return fail(StartupResult::Fault);
                // Assign the Z coordinate at motor home without visiting the roller plane.
                if (!h_.setReferenceUm(StartupAxis::Z, -cfg_.zHomeOffsetUm) || !h_.parkZ(now))
                    return fail(StartupResult::Fault);
                set(Phase::ParkZ, now);
            } break;
        }
        case Phase::ParkZ: {
            StartupMove s = h_.moveStatus(StartupAxis::Z);
            if (s == StartupMove::Failed) return fail(StartupResult::Fault);
            if (s == StartupMove::Complete) {
                if (!h_.enable(StartupAxis::X)) return fail(StartupResult::Fault);
                set(Phase::WaitX, now);
            } break;
        }
        case Phase::WaitX:
            if (h_.ready(StartupAxis::X)) result_ = StartupResult::Complete;
            break;
        }
        return result_;
    }
    void cancel() { if (result_ == StartupResult::Running) fail(StartupResult::Cancelled); }
    StartupResult result() const { return result_; }
private:
    enum class Phase : uint8_t { Check, VerifyClear, HubOff, PowerUp, WaitZ, WaitY, Settle, MoveY, ParkZ, WaitX };
    void set(Phase phase, uint32_t now) { phase_ = phase; entered_ = lastSample_ = now; }
    bool elapsed(uint32_t now, uint32_t delay) const { return static_cast<uint32_t>(now - entered_) >= delay; }
    void allEmitters(bool on) {
        for (unsigned i = 0; i < 3; ++i) h_.emitter(i, on);
    }
    StartupResult fail(StartupResult result) {
        h_.stop();
        check_.cancel(h_);
        if (phase_ == Phase::Check || phase_ == Phase::VerifyClear) allEmitters(true);
        return result_ = result;
    }
    LaserCheck check_{LaserCheck::Timing::Startup};
    bool clearSeen_=false;
    uint32_t clearSince_=0;
    uint32_t lastSample_ = 0;
    Hardware &h_;
    StartupConfig cfg_{};
    StartupResult result_ = StartupResult::Idle;
    Phase phase_ = Phase::HubOff;
    uint32_t entered_ = 0;
};
