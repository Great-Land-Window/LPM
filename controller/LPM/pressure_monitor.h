#pragma once
#include "calibration_curve.h"

// Provisional commissioning values. Never average away a low or invalid sample.
class PressureMonitor {
public:
    static constexpr int32_t marginMv = 100;
    static constexpr uint32_t marginMilliPsi = 1000;
    static constexpr uint32_t recoveryMs = 100;

    bool sample(uint32_t now, int mv, int32_t cutoff, const CalibrationCurve &curve, uint32_t minPsi) {
        uint32_t psi = 0;
        const bool valid = mv >= 0 && mv <= 10000 && (!curve.count || curve.read(mv, psi));
        const bool low = !valid || mv <= cutoff || (curve.count && psi <= minPsi);
        // Five samples at least 10 ms apart for display only. Drop history
        // on a trip, invalid sample, or a break in service.
        if (low || now - last_ > 25) {
            count_ = index_ = 0;
            sum_ = 0;
            qualifying_ = false;
        }
        last_ = now;
        if (valid && curve.count && (!count_ || now - displayAt_ >= 10)) {
            if (count_ == 5) sum_ -= history_[index_];
            else ++count_;
            history_[index_] = psi;
            sum_ += psi;
            index_ = (index_ + 1) % 5;
            displayAt_ = now;
        }
        if (low) return ready_ = false;
        if (ready_) return true;
        if (mv < cutoff + marginMv || (curve.count && psi - minPsi < marginMilliPsi)) {
            qualifying_ = false;
            return false;
        }
        if (!qualifying_) {
            qualifying_ = true;
            since_ = now;
        }
        ready_ = now - since_ >= recoveryMs;
        return ready_;
    }
    bool display(double &psi) const {
        if (!count_) return false;
        psi = double(sum_) / (1000.0 * count_);
        return true;
    }
private:
    uint32_t history_[5]{}, last_=0, displayAt_=0, since_=0;
    uint64_t sum_=0;
    unsigned count_=0, index_=0;
    bool ready_=false, qualifying_=false;
};
