#pragma once
#include <stdint.h>

// Defined for the future supervisor; the legacy sketch does not use it yet.
enum class MotionState : uint8_t {
    IDLE,
    MOVING,
    PAUSED_ESTOP,
    RECOVERING_ESTOP,
    PAUSED_PRESSURE,
    PAUSED_MOTOR_FAULT
};

