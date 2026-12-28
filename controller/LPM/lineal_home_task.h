#pragma once
#include <stdint.h>

enum class HomeResult : uint8_t { Idle, Running, Complete, Rejected, Fault, BeamOrder, StockTimeout, TimedOut, Cancelled };
enum class HomeMove : uint8_t { Running, Complete, Failed };
enum class HomeEnd : uint8_t { Forward, Reverse };

// Signed commanded travel in micrometers. Actual lineal slip is unmeasured.
struct LinealHomeConfig {
    int32_t forwardSeekVelocityUmPerSecond, fineVelocityUmPerSecond;
    int32_t forwardSlowVelocityUmPerSecond, backoffUm, forwardBeamOffsetUm;
    int32_t reverseStartUm, reverseFastVelocityUmPerSecond, reverseSlowVelocityUmPerSecond;
    int32_t backoffVelocityUmPerSecond, reverseBeamOffsetUm;
    uint32_t phaseTimeoutMs;
};

template <typename Hardware>
class LinealHomeTask {
public:
    explicit LinealHomeTask(Hardware &hardware) : h_(hardware) {}
    bool start(HomeEnd end, const LinealHomeConfig &config, uint32_t now,
               uint32_t loadingTimeoutMs = 60000) {
        if (result_ == HomeResult::Running) return false;
        if (!config.phaseTimeoutMs || config.phaseTimeoutMs >= 0x80000000UL ||
            config.forwardBeamOffsetUm < 0 || config.reverseBeamOffsetUm < 0 ||
            config.forwardSeekVelocityUmPerSecond <= 0 ||
            config.forwardSlowVelocityUmPerSecond <= 0 || config.fineVelocityUmPerSecond <= 0 ||
            config.backoffUm >= 0 || config.reverseFastVelocityUmPerSecond <= 0 ||
            config.reverseSlowVelocityUmPerSecond <= 0 || config.backoffVelocityUmPerSecond <= 0 ||
            !loadingTimeoutMs || loadingTimeoutMs > 60000 || config.phaseTimeoutMs <= 500 ||
            !h_.permitted() || h_.fault()) { result_ = HomeResult::Rejected; return false; }
        loadingTimeoutMs_ = loadingTimeoutMs;
        cfg_ = config; result_ = HomeResult::Running;
        set(end == HomeEnd::Forward ? Phase::FBegin : Phase::RBegin, now);
        return true;
    }
    // Runtime has already issued a finite, clamp-managed approach to B2.
    void trackedApproachIssued(uint32_t now) { set(Phase::RTracked, now); }
    // Loaded leading re-reference starts at the backoff position, with
    // tracking intact. Never run the empty-machine raise/seek sequence.
    bool refindLeading(const LinealHomeConfig &config, int32_t backoffUm, uint32_t now) {
        if (!start(HomeEnd::Forward, config, now)) return false;
        if (!h_.absoluteUm(backoffUm)) {
            fail(HomeResult::Fault);
            return false;
        }
        set(Phase::FBackoff, now);
        return true;
    }
    HomeResult tick(uint32_t now) {
        if (result_ != HomeResult::Running) return result_;
        if (!h_.permitted() || h_.fault()) return fail(HomeResult::Fault);
        if (awaitingStock() && (h_.beam2() || h_.beam3())) return fail(HomeResult::BeamOrder);
        if (static_cast<uint32_t>(now - entered_) >= (awaitingStock() ? loadingTimeoutMs_ : cfg_.phaseTimeoutMs))
            return fail(awaitingStock() ? HomeResult::StockTimeout : HomeResult::TimedOut);
        int32_t travelUm;
        switch (phase_) {
        case Phase::FBegin:
            if (!h_.wheelsRaised()) break;
            // A blocked beam before loading gives no trustworthy grip or end.
            if (h_.beam1() || h_.beam2() || h_.beam3()) return fail(HomeResult::Fault);
            set(Phase::FDelayClear, now);
            break;
        case Phase::FDelayClear:
            if (h_.beam1() || h_.beam2() || h_.beam3()) return fail(HomeResult::Fault);
            if (elapsed(now, 200)) {
                h_.stop();
                if (!h_.velocityUmPerSecond(cfg_.forwardSeekVelocityUmPerSecond)) return fail(HomeResult::Fault);
                set(Phase::FBeam1, now);
            }
            break;
        case Phase::FBeam1:
            if (h_.beam1()) {
                if (!h_.captureLeading()) return fail(HomeResult::Fault);
                h_.markX();
                set(Phase::FOffset, now);
            }
            break;
        case Phase::FOffset:
            if (!h_.supported() && h_.contactRequested()) {
                h_.stop();
                set(Phase::FSeat, now);
                break;
            }
            if (!h_.xTravelUm(travelUm)) return fail(HomeResult::Fault);
            if (travelUm >= cfg_.forwardBeamOffsetUm) {
                if (!h_.supported()) return fail(HomeResult::Fault);
                if (!h_.velocityUmPerSecond(cfg_.forwardSlowVelocityUmPerSecond)) return fail(HomeResult::Fault);
                set(Phase::FBeam3, now);
            }
            break;
        case Phase::FSeat:
            if (h_.supported()) {
                if (!h_.xTravelUm(travelUm)) return fail(HomeResult::Fault);
                const bool slow = travelUm >= cfg_.forwardBeamOffsetUm;
                if (!h_.velocityUmPerSecond(slow ? cfg_.forwardSlowVelocityUmPerSecond :
                                                 cfg_.forwardSeekVelocityUmPerSecond)) return fail(HomeResult::Fault);
                set(slow ? Phase::FBeam3 : Phase::FOffset, now);
            }
            break;
        case Phase::FBeam3:
            if (h_.beam3()) {
                h_.stop();
                if (!h_.backoffUm(cfg_.backoffUm, cfg_.backoffVelocityUmPerSecond)) return fail(HomeResult::Fault);
                set(Phase::FBackoff, now);
            }
            break;
        case Phase::FBackoff: {
            HomeMove status = h_.moveStatus();
            if (status == HomeMove::Failed) return fail(HomeResult::Fault);
            if (status == HomeMove::Complete) set(Phase::FDelayFine, now);
            break;
        }
        case Phase::FDelayFine:
            if (elapsed(now, 500) && h_.readyForFine()) {
                if (h_.beam3()) return fail(HomeResult::Fault);
                if (!h_.velocityUmPerSecond(cfg_.fineVelocityUmPerSecond)) return fail(HomeResult::Fault);
                set(Phase::FFine, now);
            }
            break;
        case Phase::FFine:
            if (h_.beam3()) {
                h_.stop();
                if (!h_.setEndReferenceUm(true)) return fail(HomeResult::Fault);
                if (h_.lengthKnown()) result_ = HomeResult::Complete;
                else {
                    if (!h_.beam1() || !h_.velocityUmPerSecond(cfg_.forwardSeekVelocityUmPerSecond))
                        return fail(HomeResult::Fault);
                    set(Phase::Measure, now);
                }
            }
            break;
        case Phase::Measure:
            if (h_.lengthKnown()) {
                h_.stop();
                if (!h_.supported()) return fail(HomeResult::Fault);
                result_ = HomeResult::Complete;
            }
            break;
        case Phase::RTracked: {
            const auto status = h_.moveStatus();
            if (status == HomeMove::Failed) return fail(HomeResult::Fault);
            if (status == HomeMove::Complete && h_.readyForFine()) {
                if (!h_.beam2() || !h_.velocityUmPerSecond(cfg_.reverseSlowVelocityUmPerSecond))
                    return fail(HomeResult::Fault);
                set(Phase::RClearBeam2, now);
            }
            break;
        }
        case Phase::RBegin:
            if (!h_.absoluteUm(cfg_.reverseStartUm)) return fail(HomeResult::Fault);
            set(Phase::RMove, now); break;
        case Phase::RMove: {
            HomeMove status = h_.moveStatus();
            if (status == HomeMove::Failed) return fail(HomeResult::Fault);
            if (status == HomeMove::Complete) {
                if (h_.beam1()) {
                    if (!h_.velocityUmPerSecond(cfg_.reverseFastVelocityUmPerSecond)) return fail(HomeResult::Fault);
                    set(Phase::RBeam1, now);
                } else set(Phase::RChooseBeam2, now);
            }
            break;
        }
        case Phase::RBeam1:
            if (!h_.beam1()) { h_.markX(); set(Phase::ROffset, now); }
            break;
        case Phase::ROffset: {
            if (!h_.xTravelUm(travelUm)) return fail(HomeResult::Fault);
            int64_t delta = travelUm;
            if (delta < 0) delta = -delta;
            if (delta >= cfg_.reverseBeamOffsetUm) set(Phase::RChooseBeam2, now);
            break;
        }
        case Phase::RChooseBeam2: {
            bool broken = h_.beam2();
            if (!broken) h_.stop();
            if (!h_.velocityUmPerSecond(broken ? cfg_.reverseSlowVelocityUmPerSecond : -cfg_.reverseSlowVelocityUmPerSecond)) return fail(HomeResult::Fault);
            set(broken ? Phase::RClearBeam2 : Phase::RFindBeam2, now); break;
        }
        case Phase::RFindBeam2:
            if (h_.beam2()) set(Phase::RRetreatDelay, now);
            break;
        case Phase::RRetreatDelay:
            if (elapsed(now, 500)) {
                h_.stop();
                if (!h_.velocityUmPerSecond(cfg_.reverseSlowVelocityUmPerSecond)) return fail(HomeResult::Fault);
                set(Phase::RClearBeam2, now);
            }
            break;
        case Phase::RClearBeam2:
            if (!h_.beam2()) { h_.stop(); set(Phase::RDelayBack, now); }
            break;
        case Phase::RDelayBack:
            if (elapsed(now, 500)) {
                if (!h_.backoffUm(cfg_.backoffUm, cfg_.backoffVelocityUmPerSecond)) return fail(HomeResult::Fault);
                set(Phase::RBackoff, now);
            }
            break;
        case Phase::RBackoff: {
            const HomeMove status = h_.moveStatus();
            if (status == HomeMove::Failed) return fail(HomeResult::Fault);
            if (status == HomeMove::Complete) set(Phase::RDelayFine, now);
            break;
        }
        case Phase::RDelayFine:
            if (elapsed(now, 500) && h_.readyForFine()) {
                if (!h_.beam2()) return fail(HomeResult::Fault);
                if (!h_.velocityUmPerSecond(cfg_.fineVelocityUmPerSecond)) return fail(HomeResult::Fault);
                set(Phase::RFine, now);
            }
            break;
        case Phase::RFine:
            if (!h_.beam2()) {
                h_.stop();
                if (!h_.setEndReferenceUm(false)) return fail(HomeResult::Fault);
                result_ = HomeResult::Complete;
            }
            break;
        }
        return result_;
    }
    void cancel() { if (result_ == HomeResult::Running) fail(HomeResult::Cancelled); }
    bool awaitingStock() const { return result_ == HomeResult::Running && phase_ == Phase::FBeam1; }
    HomeResult result() const { return result_; }
    // Only the first approach, before a backoff or reference reset.
    bool observingLeading() const {
        return result_ == HomeResult::Running &&
               (phase_ == Phase::FBeam1 || phase_ == Phase::FOffset || phase_ == Phase::FBeam3);
    }
    bool observingTrailing() const {
        return result_ == HomeResult::Running &&
               (phase_ == Phase::RBeam1 || phase_ == Phase::ROffset || phase_ == Phase::RClearBeam2);
    }
    const char *phaseName() const {
        if (phase_ <= Phase::FBeam1) return "awaitStock";
        if (phase_ <= Phase::FBeam3) return "entry";
        return phase_ == Phase::Measure ? "measure" : "reference";
    }
    bool reverseReapproach() const { return phase_ == Phase::RFindBeam2; }
private:
    enum class Phase : uint8_t { FBegin, FDelayClear, FBeam1, FOffset, FSeat, FBeam3, FBackoff,
        FDelayFine, FFine, Measure, RTracked, RBegin, RMove, RBeam1, ROffset, RChooseBeam2,
        RFindBeam2, RRetreatDelay, RClearBeam2, RDelayBack, RBackoff, RDelayFine, RFine };
    void set(Phase phase, uint32_t now) { phase_ = phase; entered_ = now; }
    bool elapsed(uint32_t now, uint32_t delay) const { return static_cast<uint32_t>(now - entered_) >= delay; }
    HomeResult fail(HomeResult result) { h_.stop(); return result_ = result; }
    Hardware &h_;
    LinealHomeConfig cfg_{};
    HomeResult result_ = HomeResult::Idle;
    Phase phase_ = Phase::FBegin;
    uint32_t entered_ = 0, loadingTimeoutMs_ = 0;
};
