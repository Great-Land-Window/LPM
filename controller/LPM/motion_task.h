#pragma once

#include <stdint.h>

// Axis must provide Move, MoveStopAbrupt, StepsComplete, HlfbState and
// StatusReg. A task owns one positional command until it completes or fails.
enum class MoveResult : uint8_t { Idle, Running, Complete, Rejected, Fault, TimedOut, Cancelled };

template <typename Axis>
class MotionTask {
public:
    explicit MotionTask(Axis &axis) : axis_(axis) {}

    // timeoutMs is required, nonzero and shorter than half the millis() range.
    // absolute selects ClearCore's absolute target; otherwise the target is
    // relative to the end of the previous move, as in the legacy sketch.
    bool start(int32_t targetCounts, bool absolute, uint32_t nowMs,
               uint32_t timeoutMs) {
        if (result_ == MoveResult::Running) return false;
        if (timeoutMs == 0 || timeoutMs >= 0x80000000UL ||
            axis_.StatusReg().bit.AlertsPresent) {
            result_ = MoveResult::Rejected;
            return false;
        }
        bool accepted = absolute
            ? axis_.Move(targetCounts, Axis::MOVE_TARGET_ABSOLUTE)
            : axis_.Move(targetCounts);
        if (!accepted) {
            result_ = MoveResult::Rejected;
            return false;
        }
        startedMs_ = nowMs;
        timeoutMs_ = timeoutMs;
        result_ = MoveResult::Running;
        return true;
    }

    // Preserve the original deadline and supervision across an in-flight
    // extension. The caller installs the lower pending speed first.
    bool extendAbsolute(int32_t targetCounts) {
        return result_ == MoveResult::Running && !axis_.StatusReg().bit.AlertsPresent &&
               axis_.Move(targetCounts, Axis::MOVE_TARGET_ABSOLUTE);
    }

    MoveResult tick(uint32_t nowMs) {
        if (result_ != MoveResult::Running) return result_;
        if (axis_.StatusReg().bit.AlertsPresent) {
            axis_.MoveStopAbrupt();
            return result_ = MoveResult::Fault;
        }
        if (axis_.StepsComplete() && axis_.HlfbState() == Axis::HLFB_ASSERTED)
            return result_ = MoveResult::Complete;
        if (static_cast<uint32_t>(nowMs - startedMs_) >= timeoutMs_) {
            axis_.MoveStopAbrupt();
            return result_ = MoveResult::TimedOut;
        }
        return result_;
    }

    void cancel() {
        if (result_ == MoveResult::Running) {
            axis_.MoveStopAbrupt();
            result_ = MoveResult::Cancelled;
        }
    }

    MoveResult result() const { return result_; }

private:
    Axis &axis_;
    MoveResult result_ = MoveResult::Idle;
    uint32_t startedMs_ = 0;
    uint32_t timeoutMs_ = 0;
};
