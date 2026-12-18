#pragma once
#include <stdint.h>

// Four pulses per revolution. P is the measured pulse duration in microseconds;
// the electrical polarity and whether the drive specifies a high/low pulse
// width or a complete pulse period must be verified before connecting an input.
inline bool spindlePulseDurationToRpm(uint32_t pulseDurationUs, uint32_t &rpm) {
    if (!pulseDurationUs) return false;
    rpm = static_cast<uint32_t>((15000000ULL + pulseDurationUs / 2u) / pulseDurationUs);
    return true;
}

// Provisional linear speed-command mapping from the machine owner. The output
// is the voltage at the drive input, not a ClearCore analogWrite value. The
// current-output/shunt conversion and actual speed curves must be calibrated.
inline bool initialSpindleCommandMv(uint8_t tool, uint32_t rpm, uint16_t &millivolts) {
    uint32_t fullScaleRpm = tool == 2 ? 24000u : (tool == 1 || tool == 3 ? 12000u : 0u);
    if (!fullScaleRpm || rpm > fullScaleRpm) return false;
    millivolts = static_cast<uint16_t>((static_cast<uint64_t>(rpm) * 10000u + fullScaleRpm / 2u) / fullScaleRpm);
    return true;
}

struct SpindleMonitorConfig {
    uint32_t minRpm;
    uint32_t maxRpm;
    uint32_t spinupTimeoutMs;
    uint32_t outOfRangeDelayMs;
    uint32_t feedbackTimeoutMs;
};

enum class SpindleMonitorState : uint8_t {
    Idle, SpinningUp, Ready, FaultSpeed, FaultFeedback, FaultSpinup
};

// Samples must be real, newly acquired measurements, not a repeated cached RPM.
// All intervals must be shorter than half the uint32_t clock range.
class SpindleMonitor {
public:
    bool start(const SpindleMonitorConfig &config, uint32_t nowMs) {
        if (state_ != SpindleMonitorState::Idle || config.minRpm > config.maxRpm || !config.minRpm ||
            !validInterval(config.spinupTimeoutMs) ||
            !validInterval(config.outOfRangeDelayMs) ||
            !validInterval(config.feedbackTimeoutMs)) return false;
        config_ = config;
        startMs_ = lastSampleMs_ = nowMs;
        hasSample_ = bad_ = false;
        state_ = SpindleMonitorState::SpinningUp;
        return true;
    }

    SpindleMonitorState sample(uint32_t rpm, uint32_t nowMs) {
        if (!active()) return state_;
        // Process deadlines before accepting a new reading; a late sample cannot
        // hide a missed deadline or an already sustained out-of-range interval.
        tick(nowMs);
        if (!active()) return state_;
        hasSample_ = true;
        lastSampleMs_ = nowMs;
        const bool inRange = rpm >= config_.minRpm && rpm <= config_.maxRpm;
        if (state_ == SpindleMonitorState::SpinningUp) {
            if (inRange) state_ = SpindleMonitorState::Ready;
        } else if (inRange) {
            bad_ = false;
        } else if (!bad_) {
            bad_ = true;
            badSinceMs_ = nowMs;
        }
        return state_;
    }

    SpindleMonitorState tick(uint32_t nowMs) {
        if (!active()) return state_;
        if (static_cast<uint32_t>(nowMs - lastSampleMs_) >= config_.feedbackTimeoutMs)
            return state_ = SpindleMonitorState::FaultFeedback;
        if (state_ == SpindleMonitorState::SpinningUp &&
            static_cast<uint32_t>(nowMs - startMs_) >= config_.spinupTimeoutMs)
            return state_ = SpindleMonitorState::FaultSpinup;
        if (state_ == SpindleMonitorState::Ready && bad_ &&
            static_cast<uint32_t>(nowMs - badSinceMs_) >= config_.outOfRangeDelayMs)
            return state_ = SpindleMonitorState::FaultSpeed;
        return state_;
    }

    void stop() { state_ = SpindleMonitorState::Idle; hasSample_ = bad_ = false; }
    SpindleMonitorState state() const { return state_; }
    bool hasSample() const { return hasSample_; }

private:
    static bool validInterval(uint32_t n) { return n && n < 0x80000000UL; }
    bool active() const { return state_ == SpindleMonitorState::SpinningUp || state_ == SpindleMonitorState::Ready; }
    SpindleMonitorConfig config_{};
    SpindleMonitorState state_ = SpindleMonitorState::Idle;
    uint32_t startMs_ = 0, lastSampleMs_ = 0, badSinceMs_ = 0;
    bool hasSample_ = false, bad_ = false;
};
