#pragma once
#include <stdint.h>

enum class EjectResult : uint8_t { Idle, Running, Complete, Rejected, Fault, TimedOut, Cancelled };
enum class EjectMove : uint8_t { Running, Complete, Failed };

struct EjectConfig {
    int32_t seekVelocityUmPerSecond;
    int32_t maxSeekDistanceUm;
    uint32_t advanceVelocityUmPerSecond;
    int32_t advanceDistanceUm;
    uint32_t timeoutMs;
};

// Adapter methods are nonblocking. Physical clearances, travel, direction,
// and timing must be verified. The clamp manager owns all wheel transitions
// throughout seek and advance. Ejection only monitors its permission to move.
template <typename Hardware>
class EjectTask {
public:
    explicit EjectTask(Hardware &hardware) : h_(hardware) {}
    bool start(const EjectConfig &config, uint32_t now) {
        if (result_ == EjectResult::Running) return false;
        if (!h_.permitted() || h_.fault() || !h_.clampManagerPermitsEject() || config.seekVelocityUmPerSecond <= 0 ||
            config.maxSeekDistanceUm <= 0 || !config.advanceVelocityUmPerSecond ||
            config.advanceDistanceUm <= 0 || !config.timeoutMs || config.timeoutMs >= 0x80000000UL) {
            result_ = EjectResult::Rejected;
            return false;
        }
        cfg_ = config; started_ = now; phase_ = Phase::CheckBeam;
        result_ = EjectResult::Running;
        return true;
    }
    EjectResult tick(uint32_t now) {
        if (result_ != EjectResult::Running) return result_;
        if (!h_.permitted() || h_.fault() || !h_.clampManagerPermitsEject()) return fail(EjectResult::Fault);
        if (static_cast<uint32_t>(now - started_) >= cfg_.timeoutMs) return fail(EjectResult::TimedOut);
        int32_t travelUm;
        switch (phase_) {
        case Phase::CheckBeam:
            if (h_.beam2()) {
                h_.markX();
                if (!h_.velocityUmPerSecond(cfg_.seekVelocityUmPerSecond)) return fail(EjectResult::Fault);
                phase_ = Phase::SeekClear;
            } else phase_ = Phase::Advance;
            break;
        case Phase::SeekClear: {
            if (!h_.xTravelUm(travelUm) || travelUm < 0) return fail(EjectResult::Fault);
            if (!h_.beam2()) { h_.stopEject(); phase_ = Phase::Advance; }
            else if (travelUm >= cfg_.maxSeekDistanceUm) return fail(EjectResult::Fault);
            break;
        }
        case Phase::Advance:
            if (!h_.startEjectMoveUm(cfg_.advanceDistanceUm, cfg_.advanceVelocityUmPerSecond, now))
                return fail(EjectResult::Fault);
            phase_ = Phase::WaitAdvance;
            break;
        case Phase::WaitAdvance: {
            EjectMove status = h_.ejectMoveStatus(now);
            if (status == EjectMove::Failed) return fail(EjectResult::Fault);
            if (status == EjectMove::Complete) {
                h_.finishEject();
                result_ = EjectResult::Complete;
            }
            break;
        }
        }
        return result_;
    }
    void cancel() { if (result_ == EjectResult::Running) fail(EjectResult::Cancelled); }
    EjectResult result() const { return result_; }
private:
    enum class Phase : uint8_t { CheckBeam, SeekClear, Advance, WaitAdvance };
    EjectResult fail(EjectResult result) { h_.stopEject(); return result_ = result; }
    Hardware &h_;
    EjectConfig cfg_{};
    EjectResult result_ = EjectResult::Idle;
    Phase phase_ = Phase::CheckBeam;
    uint32_t started_ = 0;
};
