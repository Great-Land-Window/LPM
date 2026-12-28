#pragma once
#include "ClearCore.h"
#include "pin_definitions.h"

// Channel order matches the v1 lamp bits. CCIO owns all timing, including
// single beeps, so a stale software deadline cannot stop a replacement.
class Mast {
public:
    enum Channel : uint8_t { Red, Yellow, Green, Buzzer };
    static CcioPin *pin(unsigned channel) {
        switch (channel) {
        case Red: return CcioMgr.PinByIndex(redMastPin);
        case Yellow: return CcioMgr.PinByIndex(yellowMastPin);
        case Green: return CcioMgr.PinByIndex(greenMastPin);
        case Buzzer: return CcioMgr.PinByIndex(buzzMastPin);
        default: return nullptr;
        }
    }
    bool level(unsigned channel) const {
        if (channel == Red && fault_) return true;
        auto *p = pin(channel);
        return p && p->State();
    }
    bool busy() const {
        // A momentarily dark channel may still own an active pattern.
        // The buzzer is pulse-only and stays an input until approved.
        constexpr uint64_t mask = (1ULL << (redMastPin - CLEARCORE_PIN_CCIO_BASE)) |
                                  (1ULL << (yellowMastPin - CLEARCORE_PIN_CCIO_BASE)) |
                                  (1ULL << (greenMastPin - CLEARCORE_PIN_CCIO_BASE)) |
                                  (1ULL << (buzzMastPin - CLEARCORE_PIN_CCIO_BASE));
        return (CcioMgr.OutputPulsesActive() & mask) || level(Red) || level(Yellow) ||
               level(Green);
    }
    void steady(unsigned channel, bool on) {
        if (channel == Red) {
            redRequested_ = on;
            if (fault_) return;
        }
        auto *p = pin(channel);
        p->OutputPulsesStop(true);
        if (on) p->State(1);
    }
    void start(unsigned channel, uint16_t on, uint16_t off, uint16_t count) {
        if (channel == Red) redRequested_ = false;
        auto *p = pin(channel);
        p->OutputPulsesStop(true);
        p->OutputPulsesStart(on, off, count, false);
    }
    void fault(bool latched) {
        if (latched == fault_) return;
        fault_ = latched;
        auto *p = pin(Red);
        if (latched) p->OutputPulsesStop(true);
        p->State(latched || redRequested_);
    }
private:
    bool fault_ = false, redRequested_ = false;
};
