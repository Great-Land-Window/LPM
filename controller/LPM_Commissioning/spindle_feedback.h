#pragma once
#include <stdint.h>
#include "spindle_monitor.h"

// Edge-capture core for a provisional active-LOW pulse-width signal. Call
// onEdge() from the input interrupt with the current unfiltered logical level
// and a microsecond timestamp. The main loop must call takeDurationUs() with
// that input's interrupt masked, so its multi-field snapshot is coherent.
// If multiple pulses arrive between reads, only the newest width is retained.
class LowPulseCapture {
public:
    void onEdge(bool high, uint32_t nowUs) {
        if (!high) {
            if (!low_) { lowStartUs_ = nowUs; low_ = true; }
        } else if (low_) {
            uint32_t duration = nowUs - lowStartUs_;
            low_ = false;
            if (duration) { widthUs_ = duration; capturedUs_ = nowUs; pending_ = true; }
        }
    }
    bool takeDurationUs(uint32_t &durationUs) {
        uint32_t ignored;
        return takeDurationUs(durationUs, ignored);
    }
    bool takeDurationUs(uint32_t &durationUs, uint32_t &capturedUs) {
        if (!pending_) return false;
        durationUs = widthUs_;
        capturedUs = capturedUs_;
        pending_ = false;
        return true;
    }
    // Call with the input interrupt masked at arm/disarm. A LOW level already
    // present is ignored until the next falling edge, avoiding a partial pulse.
    void reset() { low_ = false; pending_ = false; }
private:
    volatile uint32_t lowStartUs_ = 0, widthUs_ = 0, capturedUs_ = 0;
    volatile bool low_ = false, pending_ = false;
};

// Spindle 2: 0–10 V feedback corresponds to 0–24,000 RPM. Reject invalid
// readings instead of turning a wiring/measurement error into a valid RPM.
inline bool spindle2FeedbackMvToRpm(int32_t millivolts, uint32_t &rpm) {
    if (millivolts < 0 || millivolts > 10000) return false;
    rpm = static_cast<uint32_t>((static_cast<uint64_t>(millivolts) * 24000u + 5000u) / 10000u);
    return true;
}

// Presentation only. Keep raw feedback for supervision and coast checks.
inline uint32_t spindle2DisplayRpm(uint32_t rpm) { return rpm < 100 ? 0 : rpm; }
