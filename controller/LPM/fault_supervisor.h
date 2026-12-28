#pragma once
#include <stdint.h>
#include "spindle_monitor.h"
#include "torque_monitor.h"

enum class SupervisorFault : uint8_t {
    None, EStop, Motor, Torque, SpindleSpeed, SpindleFeedback, SpindleSpinup,
    Pressure, Operation, Configuration, SpindleDrive, CcioLink, Clamp, LinealTooShort, LinkLost, Interrupted, Timeout, BeamOrder, LaserCheckFailed
};

// The adapter must make stopAll() idempotent, cancel all active state machines,
// stop axis commands and disable all spindle enables. It must not reset motor
// power or clear alerts automatically. The hardwired E-stop remains independent.
template <typename Hardware>
class FaultSupervisor {
public:
    explicit FaultSupervisor(Hardware &hardware) : hardware_(hardware) {}

    SupervisorFault tick(bool estopActive, bool motorAlert,
                         const TorqueStatus *torques, uint8_t axisCount,
                         SpindleMonitorState spindle) {
        if (fault_ != SupervisorFault::None) return fault_;
        if (estopActive) return latch(SupervisorFault::EStop);
        if (motorAlert) return latch(SupervisorFault::Motor);
        if (torques) {
            for (uint8_t i = 0; i < axisCount; ++i)
                if (torques[i] == TorqueStatus::Fault) return latch(SupervisorFault::Torque);
        }
        switch (spindle) {
        case SpindleMonitorState::FaultSpeed: return latch(SupervisorFault::SpindleSpeed);
        case SpindleMonitorState::FaultFeedback: return latch(SupervisorFault::SpindleFeedback);
        case SpindleMonitorState::FaultSpinup: return latch(SupervisorFault::SpindleSpinup);
        default: break;
        }
        return fault_;
    }

    // Acknowledgement clears only the software latch. The caller is responsible
    // for verifying the cause is cleared and for any explicitly requested
    // re-enable/recovery sequence; this function never starts motion.
    bool acknowledge(bool causeCleared) {
        if (!causeCleared || fault_ == SupervisorFault::None) return false;
        fault_ = SupervisorFault::None;
        return true;
    }
    SupervisorFault fault() const { return fault_; }
    SupervisorFault raise(SupervisorFault fault) {
        return fault_ == SupervisorFault::None && fault != SupervisorFault::None
            ? latch(fault) : fault_;
    }

private:
    SupervisorFault latch(SupervisorFault fault) {
        fault_ = fault;
        hardware_.stopAll();
        return fault_;
    }
    Hardware &hardware_;
    SupervisorFault fault_ = SupervisorFault::None;
};
