#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>

enum { LOW = 0, HIGH = 1, INPUT = 0, OUTPUT = 1, MILLIVOLTS = 1, CURRENT = 1, MICROAMPS = 1 };
enum {
    CLEARCORE_PIN_IO0, CLEARCORE_PIN_IO1, CLEARCORE_PIN_IO2, CLEARCORE_PIN_IO3,
    CLEARCORE_PIN_IO4, CLEARCORE_PIN_DI6, CLEARCORE_PIN_DI7, CLEARCORE_PIN_DI8,
    CLEARCORE_PIN_A9, CLEARCORE_PIN_A10, CLEARCORE_PIN_A11, CLEARCORE_PIN_A12,
    CLEARCORE_PIN_CCIO_BASE, CLEARCORE_PIN_CCIOA1, CLEARCORE_PIN_CCIOA2, CLEARCORE_PIN_CCIOA3, CLEARCORE_PIN_CCIOA4,
    CLEARCORE_PIN_CCIOA5, CLEARCORE_PIN_CCIOA6, CLEARCORE_PIN_CCIOA7,
    CLEARCORE_PIN_CCIOB0, CLEARCORE_PIN_CCIOB1, CLEARCORE_PIN_CCIOB2, CLEARCORE_PIN_CCIOB3,
    CLEARCORE_PIN_CCIOB4, CLEARCORE_PIN_CCIOB5, CLEARCORE_PIN_CCIOB6, CLEARCORE_PIN_CCIOB7,
    CLEARCORE_PIN_CCIOC0, CLEARCORE_PIN_CCIOC1, CLEARCORE_PIN_CCIOC2, CLEARCORE_PIN_CCIOC3,
    CLEARCORE_PIN_CCIOC4, CLEARCORE_PIN_CCIOC5, CLEARCORE_PIN_CCIOC6, CLEARCORE_PIN_CCIOC7
};
const int CCIO_PINS_PER_BOARD = 8;
extern uint32_t fakeMs, fakeUs;
extern int fakePins[64], fakeAnalog[64];
inline uint32_t millis() { return fakeMs; }
inline uint32_t micros() { return fakeUs; }
inline void pinMode(int, int) {}
inline void digitalWrite(int pin, int state) { fakePins[pin] = state; }
inline int digitalRead(int pin) { return fakePins[pin]; }
inline int analogRead(int pin, int) { return fakeAnalog[pin]; }
inline void analogReadResolution(int) {}
inline void analogWrite(int, uint32_t, int, int = 0) {}

struct Connector { enum { CCIO, INPUT_DIGITAL, INPUT_ANALOG, CPM_MODE_STEP_AND_DIR }; };
struct InputManager { enum { CHANGE }; void InterruptsEnabled(bool) {} };
extern InputManager InputMgr;
struct Input {
    int pin;
    explicit Input(int p) : pin(p) {}
    void Mode(int) {}
    void FilterLength(int) {}
    int StateRT() { return fakePins[pin]; }
    bool InterruptHandlerSet(void (*)(), int) { return true; }
    void InterruptEnable(bool) {}
};
extern Input ConnectorA9, ConnectorA10, ConnectorA11, ConnectorA12;
struct MotorDriver {
    enum { MOVE_TARGET_ABSOLUTE, HLFB_ASSERTED, HLFB_HAS_MEASUREMENT,
           HLFB_MODE_HAS_BIPOLAR_PWM, HLFB_CARRIER_482_HZ };
    enum { HLFB_DEASSERTED = 10, MOTOR_DISABLED, MOTOR_ENABLING, MOTOR_READY };
    struct Status {
        struct {
            bool AlertsPresent = false, Enabled = false, StepsActive = false, MotorInFault = false, InEStopSensor = false;
            int ReadyState = MOTOR_DISABLED;
        } bit;
    } status;
    bool staleHlfb = false;
    union AlertRegMotor {
        uint32_t reg;
        struct {
            uint32_t MotionCanceledInAlert : 1, MotionCanceledPositiveLimit : 1,
                     MotionCanceledNegativeLimit : 1, MotionCanceledSensorEStop : 1,
                     MotionCanceledMotorDisabled : 1, MotorFaulted : 1;
        } bit;
        AlertRegMotor() : reg(0) {}
    } alert;
    bool enabled = false, done = true, holdMoves = false;
    int hlfb = HLFB_ASSERTED;
    float torque = 0;
    int32_t pos = 0, velocity = 0;
    Status &StatusReg() { return status; }
    AlertRegMotor &AlertReg() { return alert; }
    void ClearAlerts(uint32_t mask) { alert.reg &= ~mask; status.bit.AlertsPresent = alert.reg != 0; }
    int32_t lastRelative = 0;
    bool Move(int32_t n) { if (!enabled) return false; lastRelative = n; pos += n; done = !holdMoves; velocity = 0; return true; }
    bool Move(int32_t n, int) { if (!enabled) return false; pos = n; done = !holdMoves; velocity = 0; return true; }
    bool MoveVelocity(int32_t v) { if (!enabled) return false; velocity = v; done = false; return true; }
    void MoveStopAbrupt() { velocity = 0; done = true; }
    bool StepsComplete() { return done; }
    int HlfbState() { return enabled || staleHlfb ? hlfb : HLFB_DEASSERTED; }
    float HlfbPercent() { return torque; }
    void HlfbMode(int) {}
    bool HlfbCarrier(int) { return true; }
    bool EStopConnector(int) { return true; }
    uint32_t velocityLimit = 0;
    void VelMax(uint32_t limit) { velocityLimit = limit; }
    uint32_t accelLimit = 0, decelLimit = 0;
    void AccelMax(uint32_t value) { accelLimit = value; }
    void EStopDecelMax(uint32_t value) { decelLimit = value; }
    void PolarityInvertSDDirection(bool) {}
    void EnableRequest(bool v) {
        enabled = status.bit.Enabled = v;
        status.bit.ReadyState = v ? MOTOR_READY : MOTOR_DISABLED;
    }
    int32_t VelocityRefCommanded() { return velocity; }
    int32_t PositionRefCommanded() { return pos; }
    void PositionRefSet(int32_t v) { pos = v; }
};
extern MotorDriver ConnectorM0, ConnectorM1, ConnectorM2;
struct MotorManager {
    enum { CLOCK_RATE_NORMAL, MOTOR_ALL };
    void MotorInputClocking(int) {}
    void MotorModeSet(int, int) {}
};
extern MotorManager MotorMgr;
struct ComPort { void Mode(int) {} void PortOpen() {} };
extern ComPort ConnectorCOM0;
using ClearCorePins = int;
// Model all three boards for commissioning. CCIO timing runs independently
// of the TCP session. Stop-before-replace is required to restart immediately.
struct CcioPin {
    int index = 0;
    bool active = false;
    uint32_t on = 0, off = 0, last = 0, starts = 0, stops = 0;
    uint64_t elapsed = 0;
    uint16_t count = 0;
    int State() const { return fakePins[index]; }
    bool State(int value) { fakePins[index] = value; return true; }
    void OutputPulsesStart(uint32_t high, uint32_t low, uint16_t n, bool block) {
        if (block || !high || !low || active) __builtin_trap();
        ++starts;
        on = high; off = low; count = n;
        elapsed = 0;
        last = fakeMs;
        active = true;
        State(HIGH);
    }
    void OutputPulsesStop(bool immediately) {
        if (!immediately) __builtin_trap();
        ++stops;
        active = false;
        State(LOW);
    }
    void tick() {
        if (!active) return;
        elapsed += uint32_t(fakeMs - last);
        last = fakeMs;
        const uint64_t period = on + off;
        if (count && elapsed >= period * (count - 1) + on) active = false;
        State(active && elapsed % period < on);
    }
};
struct CCIOManager {
    bool broken = false;
    int boards = 3;
    int CcioCount() { return boards; }
    bool LinkBroken() { return broken; }
    void CcioRediscoverEnable(bool) {}
    CcioPin pins[24];
    CcioPin *PinByIndex(int index) {
        const unsigned n = index - CLEARCORE_PIN_CCIO_BASE;
        if (n >= 24) return nullptr;
        pins[n].index = index;
        return &pins[n];
    }
    void tick() { for (auto &p : pins) p.tick(); }
    uint64_t OutputPulsesActive() const {
        uint64_t mask = 0;
        for (unsigned i = 0; i < 24; ++i)
            if (pins[i].active) mask |= 1ULL << i;
        return mask;
    }
};
extern CCIOManager CcioMgr;
struct SerialFake { void begin(int) {} };
extern SerialFake Serial;
