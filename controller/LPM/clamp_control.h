#pragma once
#include "clamp_manager.h"

// Corrected beam coordinates refer to the outer tips, including cut offsets.
struct ClampConfig {
    bool verified, timedValvesVerified, energizedDownVerified;
    int8_t linealDirection; // machine X sign for increasing motor X
    ClampWheel wheels[4];
    ClampEndRule rules[2];
    LinealProfile profile;
    EndCut lowerCut, upperCut;
    int32_t lengthUm; // zero requests measurement before use
    int32_t leadingAtBeam1Um, leadingAtBeam3Um, trailingAtBeam2Um;
    int32_t exitXUm;
    uint32_t uncertaintyUm, maxTickMs;
    uint8_t requiredDrillMask;
    int32_t trailingAtBeam1Um, minimumLengthUm, maximumLengthUm;
};

enum class ClampState : uint8_t { Inactive, Raising, Seeking, Tracking, Fault };

// Only this task issues roller commands. Timing estimates are not feedback.
template<class Hardware>
class ClampControl {
public:
    explicit ClampControl(Hardware &hardware) : hw_(hardware) {}

    // The infeed wheel stays raised while B1 has located only the leading tip.
    static size_t infeedWheel(const ClampConfig &c) {
        return c.linealDirection > 0 ? 0 : 3;
    }

    // Until beam 1 clears, the trailing tip can be as close as its calibrated
    // clearing coordinate. Reserve enough time to detect it and lift each wheel.
    static uint32_t searchLimit(const ClampConfig &c, uint32_t maximum) {
        const LinealEnd tail = c.linealDirection > 0 ? LinealEnd::LowerX : LinealEnd::UpperX;
        const ClampEndRule &r = c.rules[c.rules[0].end == tail ? 0 : 1];
        for (size_t i = 0; i < 4; ++i) {
            if (i == infeedWheel(c)) continue;
            const ClampWheel &w = c.wheels[i];
            const int64_t room = (w.xUm - c.trailingAtBeam1Um) * c.linealDirection -
                r.insetUm[i] - w.halfFootprintUm - w.marginUm - c.uncertaintyUm;
            const uint64_t ms = static_cast<uint64_t>(w.responseTimeMs) + c.maxTickMs;
            if (room <= 0 || !ms) return 0;
            const uint64_t limit = static_cast<uint64_t>(room) * 1000 / ms;
            if (limit < maximum) maximum = static_cast<uint32_t>(limit);
        }
        return maximum;
    }

    // While the entering wheel lowers, the departing wheel must still have
    // enough usable material for its entire lift. Check every adjacent pair.
    static uint32_t feedLimit(const ClampConfig &c, int32_t length, uint32_t maximum) {
        const auto &lower = c.rules[c.rules[0].end == LinealEnd::LowerX ? 0 : 1];
        const auto &upper = c.rules[c.rules[0].end == LinealEnd::UpperX ? 0 : 1];
        for (size_t i = 1; i < 4; ++i) {
            const auto &a = c.wheels[i-1];
            const auto &b = c.wheels[i];
            const int64_t spacing = b.xUm - a.xUm;
            const int64_t overlap = length - spacing - lower.insetUm[i-1] - upper.insetUm[i]
                - a.halfFootprintUm - a.marginUm
                - b.halfFootprintUm - b.marginUm - 2LL * c.uncertaintyUm;
            if (spacing <= 0 || overlap <= 0) return 0;
            const uint64_t ms = static_cast<uint64_t>(a.responseTimeMs) + b.responseTimeMs + 2ULL * c.maxTickMs;
            if (!ms) return 0;
            const uint64_t limit = static_cast<uint64_t>(overlap) * 1000 / ms;
            if (limit < maximum) maximum = static_cast<uint32_t>(limit);
        }
        return maximum;
    }

    static uint32_t loadingLimit(const ClampConfig &c, uint32_t maxSpeed) {
        const int32_t length = c.lengthUm ? c.lengthUm : minimumLinealUm(c.profile, c.minimumLengthUm);
        const uint32_t cap = feedLimit(c, length, maxSpeed);
        return c.lengthUm ? cap : searchLimit(c, cap);
    }

    static bool valid(const ClampConfig &input, uint32_t maxSpeed, bool arithmeticOnly = false) {
        // Pure geometric check on a temporary copy. Never grants permission
        // to actuate or changes the approval state of a staged layout.
        ClampConfig c = input;
        if (arithmeticOnly) {
            c.verified = c.timedValvesVerified = c.energizedDownVerified = true;
            for (auto &r : c.rules) r.verified = true;
        }
        const int32_t minimum = minimumLinealUm(c.profile, c.minimumLengthUm);
        if (!c.verified || !c.timedValvesVerified || !c.energizedDownVerified ||
            (c.linealDirection != 1 && c.linealDirection != -1) ||
            !maxSpeed || maxSpeed > INT32_MAX || !c.maxTickMs || c.maxTickMs > 60000 ||
            !c.requiredDrillMask || c.requiredDrillMask > 15 ||
            minimum <= 0 || c.maximumLengthUm < minimum ||
            (c.lengthUm && (c.lengthUm < minimum || c.lengthUm > c.maximumLengthUm)) ||
            !c.uncertaintyUm || c.uncertaintyUm >= static_cast<uint32_t>(minimum) ||
            (static_cast<int64_t>(c.leadingAtBeam3Um) - c.leadingAtBeam1Um) * c.linealDirection <= 0)
            return false;
        for (const ClampWheel &w : c.wheels) {
            if (w.xUm < -1000000000LL || w.xUm > 1000000000LL ||
                !w.responseTimeMs || w.responseTimeMs > 60000 - c.maxTickMs || (!w.halfFootprintUm && !w.marginUm) ||
                (static_cast<int64_t>(c.exitXUm) - w.xUm) * c.linealDirection <=
                    static_cast<int64_t>(w.halfFootprintUm) + w.marginUm + c.uncertaintyUm)
                return false;
        }
        for (const auto &r : c.rules) {
            if (r.milliDegreesFromSquare <= -90000 || r.milliDegreesFromSquare >= 90000) return false;
            for (uint32_t inset : r.insetUm)
                if (inset >= static_cast<uint32_t>(minimum)) return false;
        }
        if (!loadingLimit(c, maxSpeed)) return false;
        const ClampPlan p = evaluate(c, c.leadingAtBeam3Um, minimum, 0);
        for (auto d : p.wheel) if (d == ClampGeometryDecision::Unknown) return false;
        return true;
    }

    void begin(const ClampConfig &c, uint32_t maxSpeed, uint32_t now) {
        cfg_ = &c;
        limit_ = loadingLimit(c, maxSpeed);
        tooShort_ = false;
        length_ = c.lengthUm;
        deferInfeed_ = !length_;
        measured_ = velocity_ = 0;
        held_ = ejecting_ = finite_ = false;
        state_ = ClampState::Raising;
        last_ = now;
        down_ = settled_ = 0;
        for (size_t i = 0; i < 4; ++i) {
            hw_.writeWheel(i, false);
            changed_[i] = now;
        }
    }
    void invalidate() { state_ = ClampState::Inactive; settled_ = 0; }
    ClampState state() const { return state_; }
    uint8_t commandedDown() const { return down_; }
    bool tracking() const { return state_ == ClampState::Tracking; }
    bool settled() const { return settled_ == 15; }
    bool supported() const { return tracking() && (down_ & settled_) != 0; }
    bool tooShort() const { return tooShort_; }
    bool lengthKnown() const { return tracking() && length_ > 0; }
    bool measuredLengthUm(int32_t &value) const {
        if (!tracking() || !measured_) return false;
        value = measured_;
        return true;
    }
    bool drillReady() const {
        return lengthKnown() && settled() && (down_ & cfg_->requiredDrillMask) == cfg_->requiredDrillMask;
    }
    // Reject holes where the configured drilling wheels cannot seat even
    // at rest. Live supervision still checks the timed handoff and seating.
    bool canDrillAt(int32_t targetMotorUm) const {
        if (!lengthKnown()) return false;
        const int64_t leading = anchorLeading_ +
            (static_cast<int64_t>(targetMotorUm) - anchorMotor_) * cfg_->linealDirection;
        const ClampPlan plan = evaluate(*cfg_, leading, length_, 0);
        for (size_t i = 0; i < 4; ++i) {
            if (plan.wheel[i] == ClampGeometryDecision::Unknown ||
                ((cfg_->requiredDrillMask & (1u << i)) &&
                 plan.wheel[i] != ClampGeometryDecision::InsideZone)) return false;
        }
        return true;
    }
    // The wheel zones are continuous intervals. Between two endpoints with
    // identical masks, an up wheel could still cross the whole piece.
    bool canTraverse(int64_t deltaUm) const {
        if (!drillReady()) return false;
        const int64_t end = leading_ + deltaUm * cfg_->linealDirection;
        const ClampPlan target = evaluate(*cfg_, end, length_, 0);
        for (size_t i=0; i<4; ++i) {
            const bool down = (down_ & (1u<<i)) != 0;
            if (target.wheel[i] == ClampGeometryDecision::Unknown ||
                down != (target.wheel[i] == ClampGeometryDecision::InsideZone)) return false;
            if (!down) {
                // Both endpoints are outside. Require both to be on the
                // same side of the lower boundary of this wheel's zone.
                const ClampWheel &w = cfg_->wheels[i];
                const auto &lower = cfg_->rules[cfg_->rules[0].end == LinealEnd::LowerX ? 0 : 1];
                const int64_t low = cfg_->linealDirection > 0 ? leading_ - length_ : leading_;
                const int64_t edge = low + lower.insetUm[i] + w.halfFootprintUm +
                    w.marginUm + cfg_->uncertaintyUm;
                if ((edge > w.xUm) != (edge + end - leading_ > w.xUm)) return false;
            }
        }
        return true;
    }
    void beginEject() { ejecting_ = true; }
    bool exited() const {
        return lengthKnown() && ejecting_ && !down_ && settled() &&
               (trailingUm() - cfg_->exitXUm) * cfg_->linealDirection >= 0;
    }
    // Keep the preview in the same anchored coordinates as the clamp manager.
    bool targetLeadingUm(int64_t &target) const {
        if (!finite_ || !tracking() || !lengthKnown()) return false;
        target = leading_ + (int64_t(targetUm_) - currentMotor_) * cfg_->linealDirection;
        return true;
    }
    int64_t leadingUm() const { return leading_; }
    int64_t trailingUm() const { return leading_ - static_cast<int64_t>(cfg_->linealDirection) * length_; }

    bool holeMotorTargetUm(int32_t partXUm, int32_t toolMachineXUm, int32_t &motorUm) const {
        if (!lengthKnown() || partXUm < 0 || partXUm > length_) return false;
        const int64_t displacement = (static_cast<int64_t>(toolMachineXUm) - anchorLeading_)
                                     * cfg_->linealDirection;
        const int64_t target = anchorMotor_ + displacement + partXUm;
        if (target < INT32_MIN || target > INT32_MAX) return false;
        motorUm = static_cast<int32_t>(target);
        return true;
    }

    bool captureLeading(int32_t motorUm) {
        if (state_ != ClampState::Seeking) return false;
        currentMotor_ = anchorMotor_ = motorUm;
        anchorLeading_ = leading_ = cfg_->leadingAtBeam1Um;
        state_ = ClampState::Tracking;
        return apply(last_);
    }

    // Re-anchor without counting PositionRefSet as stick motion. If a short
    // piece cleared beam 1 before fine homing, correct that measurement too.
    bool reference(bool forward, int32_t newMotorUm) {
        if (!supported() || (!forward && !lengthKnown())) return false;
        const int64_t error = forward ? leading_ - cfg_->leadingAtBeam3Um :
                                        trailingUm() - cfg_->trailingAtBeam2Um;
        if (!withinTolerance(error)) return fail();
        if (forward && measured_ && !acceptLength(measured_ - error * cfg_->linealDirection)) return fail();
        leading_ -= error;
        anchorLeading_ = leading_;
        currentMotor_ = anchorMotor_ = newMotorUm;
        return true;
    }

    // Preselect the swept interval before the driver issues a new command.
    uint32_t speedLimit() const { return limit_; }
    bool moving() const { return velocity_ != 0; }
    bool prepare(int32_t motorSpeed, uint32_t now, bool finite = false, int32_t targetUm = 0) {
        if (motorSpeed > static_cast<int64_t>(limit_) || motorSpeed < -static_cast<int64_t>(limit_))
            return fail();
        // Keep the previous bound through a same-direction deceleration.
        if (velocity_ && motorSpeed && (velocity_ < 0) != (motorSpeed < 0)) return fail();
        if (!velocity_ || (motorSpeed > 0 ? motorSpeed > velocity_ : motorSpeed < velocity_))
            velocity_ = motorSpeed;
        finite_ = finite;
        targetUm_ = targetUm;
        return !tracking() || apply(now);
    }
    void stopped() {
        velocity_ = 0;
        finite_ = false;
        if (measured_) deferInfeed_ = false;
    }
    void restoreLimit(uint32_t maxSpeed) { if (lengthKnown()) limit_ = feedLimit(*cfg_, length_, maxSpeed); }

    bool tick(uint32_t now, int32_t motorUm, bool beam1Blocked) {
        if (state_ == ClampState::Inactive) return true;
        if (state_ == ClampState::Fault || now - last_ > cfg_->maxTickMs) return fail();
        last_ = now;
        for (size_t i = 0; i < 4; ++i)
            if (now - changed_[i] >= cfg_->wheels[i].responseTimeMs) settled_ |= 1u << i;
        if (state_ == ClampState::Raising && settled()) state_ = ClampState::Seeking;
        if (!tracking()) return true;
        currentMotor_ = motorUm;
        const int64_t previous = leading_;
        leading_ = anchorLeading_ + (static_cast<int64_t>(motorUm) - anchorMotor_) * cfg_->linealDirection;
        if (!measured_) {
            const int64_t span = (leading_ - cfg_->trailingAtBeam1Um) * cfg_->linealDirection;
            if (!beam1Blocked) {
                if (velocity_ <= 0 || (leading_ - previous) * cfg_->linealDirection < 0 ||
                    !acceptLength(span)) return fail();
            } else if (span > (length_ ? length_ : cfg_->maximumLengthUm) +
                                   static_cast<int64_t>(cfg_->uncertaintyUm)) return fail();
        }
        if (supported()) held_ = true;
        return apply(now);
    }

private:
    bool withinTolerance(int64_t error) const {
        return error <= cfg_->uncertaintyUm && error >= -static_cast<int64_t>(cfg_->uncertaintyUm);
    }
    bool acceptLength(int64_t span) {
        if (span < minimumLinealUm(cfg_->profile, cfg_->minimumLengthUm)) {
            tooShort_ = true;
            return false;
        }
        if (span > cfg_->maximumLengthUm ||
            (cfg_->lengthUm && !withinTolerance(span - cfg_->lengthUm))) return false;
        measured_ = static_cast<int32_t>(span);
        if (!cfg_->lengthUm) length_ = measured_;
        return true;
    }

    bool apply(uint32_t now) {
        // A blocked beam proves coverage only as far back as that beam. Never
        // publish this temporary bound as the length or as a measured tail.
        const int64_t span = length_ ? length_ : (leading_ - cfg_->trailingAtBeam1Um) * cfg_->linealDirection;
        if (span <= 0) return (!held_ && !down_) || fail();
        int64_t remaining = INT64_MAX;
        if (finite_) {
            remaining = static_cast<int64_t>(targetUm_) - currentMotor_;
            if (remaining < 0) remaining = -remaining;
        }
        const ClampPlan plan = evaluate(*cfg_, leading_, span, velocity_ * cfg_->linealDirection, remaining);
        uint8_t next = 0;
        for (size_t i = 0; i < 4; ++i) {
            if (plan.wheel[i] == ClampGeometryDecision::Unknown) return fail();
            if (plan.wheel[i] == ClampGeometryDecision::InsideZone) next |= 1u << i;
        }
        // Do not pulse the infeed valve at the clearing edge while still
        // travelling forward. Rejoin the ordinary zone checks once stopped.
        if (deferInfeed_) next &= ~(1u << infeedWheel(*cfg_));
        // Do not release the last seated wheel in a handoff. Only the final
        // downstream exit may continue after the final wheel releases.
        if (held_ && !(down_ & settled_ & next)) {
            if (!ejecting_ || !lengthKnown() || velocity_ <= 0 || next) return fail();
            const uint8_t lastWheel = cfg_->linealDirection > 0 ? 8 : 1;
            if (!(down_ & settled_ & lastWheel)) return fail();
            held_ = false;
        }
        for (size_t i = 0; i < 4; ++i) {
            const uint8_t bit = 1u << i;
            if (!((next ^ down_) & bit)) continue;
            if ((next & bit) && !(settled_ & bit)) continue;
            hw_.writeWheel(i, (next & bit) != 0);
            down_ ^= bit;
            settled_ &= ~bit;
            changed_[i] = now;
        }
        return true;
    }

    static ClampPlan evaluate(const ClampConfig &c, int64_t leading, int64_t length, int32_t speed,
                              int64_t remaining = INT64_MAX) {
        const int64_t low = c.linealDirection > 0 ? leading - length : leading;
        ClampLayout layout{c.verified, {}, c.rules, 2};
        for (size_t i = 0; i < 4; ++i) {
            layout.wheels[i] = c.wheels[i];
            layout.wheels[i].responseTimeMs += c.maxTickMs;
        }
        return planClamps(layout, {c.profile, c.lowerCut, c.upperCut, true, low,
                                   low + length, speed, c.uncertaintyUm}, remaining);
    }
    bool fail() { state_ = ClampState::Fault; return false; }
    Hardware &hw_;
    const ClampConfig *cfg_ = nullptr;
    ClampState state_ = ClampState::Inactive;
    uint32_t changed_[4]{}, last_ = 0, limit_ = 0;
    uint8_t down_ = 0, settled_ = 0;
    int32_t velocity_ = 0, anchorMotor_ = 0, length_ = 0, measured_ = 0;
    int64_t leading_ = 0, anchorLeading_ = 0;
    int32_t currentMotor_ = 0, targetUm_ = 0;
    bool deferInfeed_ = false, held_ = false, ejecting_ = false, finite_ = false, tooShort_ = false;
};
