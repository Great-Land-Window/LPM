#pragma once
#include <stddef.h>
#include "spindle_monitor.h"

// Caller supplies one monitor per physical spindle and its input/calibration
// adapter. This bank enforces a single active monitor; it does not switch pins.
class SpindleBank {
public:
    SpindleBank(SpindleMonitor *monitors, size_t count) : monitors_(monitors), count_(count) {}
    bool start(size_t index, const SpindleMonitorConfig &config, uint32_t nowMs) {
        if (!monitors_ || active_ != NoSpindle || index >= count_) return false;
        if (!monitors_[index].start(config, nowMs)) return false;
        active_ = index;
        return true;
    }
    SpindleMonitorState sample(size_t index, uint32_t rpm, uint32_t nowMs) {
        return index == active_ && active_ != NoSpindle
            ? monitors_[active_].sample(rpm, nowMs) : SpindleMonitorState::Idle;
    }
    SpindleMonitorState tick(uint32_t nowMs) {
        return active_ == NoSpindle ? SpindleMonitorState::Idle : monitors_[active_].tick(nowMs);
    }
    void stop() {
        if (active_ != NoSpindle) { monitors_[active_].stop(); active_ = NoSpindle; }
    }
    size_t active() const { return active_; }
    static constexpr size_t NoSpindle = static_cast<size_t>(-1);
private:
    SpindleMonitor *monitors_;
    size_t count_;
    size_t active_ = NoSpindle;
};
