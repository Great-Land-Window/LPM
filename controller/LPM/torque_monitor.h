#pragma once
#include <stdint.h>
#include <math.h>

// Signed percent of motor peak torque, not percent of rated continuous torque.
// Values are valid only while HLFB reports a measurement.
struct TorqueLimits {
    float minimumPercent;
    float maximumPercent;
    uint32_t outOfRangeDelayMs;
};
enum class TorqueStatus : uint8_t { Disabled, NoMeasurement, InRange, OutOfRange, Fault };

class TorqueMonitor {
public:
    bool configure(const TorqueLimits &limits) {
        if (status_ == TorqueStatus::Fault || !isfinite(limits.minimumPercent) || !isfinite(limits.maximumPercent) ||
            limits.minimumPercent < -100.0f || limits.maximumPercent > 100.0f ||
            limits.minimumPercent > limits.maximumPercent ||
            limits.outOfRangeDelayMs == 0 || limits.outOfRangeDelayMs >= 0x80000000UL)
            return false;
        limits_ = limits;
        status_ = TorqueStatus::NoMeasurement;
        outside_ = false;
        return true;
    }

    TorqueStatus sample(float percent, uint32_t nowMs) {
        if (status_ == TorqueStatus::Disabled || status_ == TorqueStatus::Fault) return status_;
        if (!isfinite(percent) || percent < -100.0f || percent > 100.0f) return unavailable();
        if (outside_ && static_cast<uint32_t>(nowMs - outsideSinceMs_) >= limits_.outOfRangeDelayMs)
            return status_ = TorqueStatus::Fault;
        lastPercent_ = percent;
        if (percent >= limits_.minimumPercent && percent <= limits_.maximumPercent) {
            outside_ = false;
            return status_ = TorqueStatus::InRange;
        }
        if (!outside_) { outside_ = true; outsideSinceMs_ = nowMs; }
        if (static_cast<uint32_t>(nowMs - outsideSinceMs_) >= limits_.outOfRangeDelayMs)
            return status_ = TorqueStatus::Fault;
        return status_ = TorqueStatus::OutOfRange;
    }

    // HLFB asserted is a move-done signal, not a zero torque measurement.
    // A measurement gap breaks the continuous out-of-range interval.
    TorqueStatus unavailable() {
        if (status_ != TorqueStatus::Disabled && status_ != TorqueStatus::Fault) {
            outside_ = false;
            status_ = TorqueStatus::NoMeasurement;
        }
        return status_;
    }
    void disable() { status_ = TorqueStatus::Disabled; outside_ = false; }
    TorqueStatus status() const { return status_; }
    float lastPercent() const { return lastPercent_; }

private:
    TorqueLimits limits_{};
    TorqueStatus status_ = TorqueStatus::Disabled;
    float lastPercent_ = 0.0f;
    uint32_t outsideSinceMs_ = 0;
    bool outside_ = false;
};

// Adapter for a ClearCore MotorDriver configured for bipolar PWM HLFB.
// Poll from the supervisor; a move-done or unavailable HLFB is not an RPM or
// torque value and must not be fed to the monitor as zero.
template <typename Axis>
TorqueStatus pollAxisTorque(Axis &axis, TorqueMonitor &monitor, uint32_t nowMs) {
    if (axis.HlfbState() == Axis::HLFB_HAS_MEASUREMENT)
        return monitor.sample(axis.HlfbPercent(), nowMs);
    return monitor.unavailable();
}
