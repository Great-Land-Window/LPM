#pragma once
#include <math.h>
#include <limits.h>
#include "drill_task.h"
#include "eject_task.h"
#include "clamp_control.h"
#include "fault_supervisor.h"
#include "lineal_home_task.h"
#include "axis_driver_units.h"
#include "machine_geometry.h"
#include "beam_sweep.h"
#include "spindle_bank.h"
#include "spindle_feedback.h"
#include "startup_task.h"

// All physical values must be confirmed before setting verified=true.
// Logical digitalRead() result during a fault. Grounding a DI gives HIGH.
enum class AlarmLevel : uint8_t { Unverified, FaultHigh, FaultLow };
struct RuntimeToolConfig {
    int32_t offsetXUm, offsetYUm, offsetZUm;
    uint32_t fullScaleRpm;
    bool feedbackVerified;
    AlarmLevel alarmLevel;
};
struct RuntimeConfig {
    bool verified;
    MachineGeometry geometry;
    ClampConfig clamps;
    uint32_t fullScaleCurrentUa; // current required for 10 V at the drive
    int32_t minPositionUm[3], maxPositionUm[3];
    double countsPerMm[3];
    uint32_t axisMaxVelocityUmPerSecond[3], axisMaxAccelerationUmPerSecond2[3];
    uint32_t axisEStopDecelerationUmPerSecond2[3];
    int32_t zClearanceUm;
    bool zClearanceVerified;
    uint32_t maxFeedUmPerSecond;
    uint32_t motionTimeoutMs;
    int32_t minimumPressureMv; // exclusive A12 cutoff, verify against gauge
    uint32_t rpmTolerancePercent;
    uint32_t spinupTimeoutMs, rpmDeviationMs, rpmFeedbackTimeoutMs;
    TorqueLimits torque[3];
    RuntimeToolConfig tools[3];
    StartupConfig startup;
    LinealHomeConfig home;
    EjectConfig eject;
};

// Owner-supplied starting values. No verification or motion permission implied.
inline RuntimeConfig initialRuntimeConfig() {
    RuntimeConfig cfg{};
    cfg.geometry = nominalMachineGeometry();
    cfg.axisMaxVelocityUmPerSecond[0] = xSpeedCeilingUmPerSecond;
    cfg.clamps.linealDirection = 1;
    const int32_t wheelXUm[] = {-265000, -75000, 55000, 245000};
    for (size_t i = 0; i < 4; ++i) {
        cfg.clamps.wheels[i].xUm = wheelXUm[i];
        cfg.clamps.wheels[i].responseTimeMs = 100; // estimate, not a measured bound
    }
    // Raw beam X equals the outer end position only for a square cut.
    cfg.clamps.leadingAtBeam1Um = cfg.geometry.beam1.xUm;
    cfg.clamps.trailingAtBeam1Um = cfg.geometry.beam1.xUm;
    cfg.clamps.leadingAtBeam3Um = cfg.geometry.beam3.xUm;
    cfg.clamps.trailingAtBeam2Um = cfg.geometry.beam2.xUm;
    cfg.minimumPressureMv = 4500; // provisional 30 psi point from legacy observations
    cfg.fullScaleCurrentUa = 20000;
    cfg.tools[0].fullScaleRpm = 12000;
    cfg.tools[1].fullScaleRpm = 24000;
    cfg.tools[2].fullScaleRpm = 12000;
    return cfg;
}

static LowPulseCapture lpmPulse1, lpmPulse3;
static void lpmRpm1Interrupt() { lpmPulse1.onEdge(ConnectorA9.StateRT(), micros()); }
static void lpmRpm3Interrupt() { lpmPulse3.onEdge(ConnectorA11.StateRT(), micros()); }

class ClearCoreRuntime {
public:
    ClearCoreRuntime() : xMove_(Xaxis), yMove_(Yaxis), zMove_(Zaxis),
        bank_(spindles_, 3), supervisor_(*this), startup_(*this), home_(*this),
        drill_(*this), eject_(*this), clamps_(*this) {}

    void initialize() {
        analogReadResolution(adcResolution);
        pinMode(power4hubPin, OUTPUT);
        pinMode(EstopPin, INPUT);
        CcioPort.Mode(Connector::CCIO);
        CcioPort.PortOpen();
        // The vendor's automatic rediscovery calls a synchronous discovery
        // routine. On link loss, latch a fault and require explicit service.
        CcioMgr.CcioRediscoverEnable(false);
        ccioBoardCount = CcioMgr.CcioCount();
        ccioPinCount = ccioBoardCount * CCIO_PINS_PER_BOARD;
        pinMode(spindleSpeedPin, OUTPUT);
        pinMode(spindleDirPin, OUTPUT);
        pinMode(spindle1EnPin, OUTPUT); pinMode(spindle2EnPin, OUTPUT); pinMode(spindle3EnPin, OUTPUT);
        pinMode(redMastPin, OUTPUT); pinMode(yellowMastPin, OUTPUT); pinMode(greenMastPin, OUTPUT);
        for (size_t i = 0; i < CLAMP_COUNT; ++i) pinMode(clampPins[i], OUTPUT);
        pinMode(laser1Pin, OUTPUT); pinMode(laser2Pin, OUTPUT); pinMode(laser3Pin, OUTPUT);
        pinMode(beam1Pin, INPUT); pinMode(beam2Pin, INPUT); pinMode(beam3Pin, INPUT);
        digitalWrite(laser1Pin, HIGH); digitalWrite(laser2Pin, HIGH); digitalWrite(laser3Pin, HIGH);
        pinMode(spindle1AlarmPin, INPUT); pinMode(spindle2AlarmPin, INPUT); pinMode(spindle3AlarmPin, INPUT);
        ConnectorA9.Mode(Connector::INPUT_DIGITAL);
        ConnectorA11.Mode(Connector::INPUT_DIGITAL);
        ConnectorA9.FilterLength(0); ConnectorA11.FilterLength(0);
        ConnectorA10.Mode(Connector::INPUT_ANALOG);
        ConnectorA12.Mode(Connector::INPUT_ANALOG);
        const bool p1 = ConnectorA9.InterruptHandlerSet(lpmRpm1Interrupt, InputManager::CHANGE);
        const bool p3 = ConnectorA11.InterruptHandlerSet(lpmRpm3Interrupt, InputManager::CHANGE);
        InputMgr.InterruptsEnabled(true);
        inputsReady_ = p1 && p3 && ccioBoardCount >= 3 && !CcioMgr.LinkBroken();
        stopAll();
        if (!inputsReady_) supervisor_.raise(SupervisorFault::Configuration);
    }

    // Called only in idle state by the future configuration/HMI layer.
    bool configure(const RuntimeConfig &cfg) {
        if (supervisorFault() || clamps_.tracking() || startup_.result() == StartupResult::Running ||
            home_.result() == HomeResult::Running || eject_.result() == EjectResult::Running ||
            recovering_ || bank_.active() != SpindleBank::NoSpindle ||
            drill_.result() == DrillResult::Running || !cfg.verified || !cfg.zClearanceVerified ||
            cfg.axisMaxVelocityUmPerSecond[0] > xSpeedCeilingUmPerSecond ||
            !ClampControl<ClearCoreRuntime>::valid(cfg.clamps, cfg.axisMaxVelocityUmPerSecond[0]) ||
            !cfg.fullScaleCurrentUa || cfg.fullScaleCurrentUa > 20000 ||
            !cfg.motionTimeoutMs || cfg.motionTimeoutMs >= 0x80000000UL ||
            cfg.minimumPressureMv <= 0 || cfg.minimumPressureMv >= 10000 || !cfg.maxFeedUmPerSecond ||
            !cfg.rpmTolerancePercent || cfg.rpmTolerancePercent >= 100 ||
            cfg.spinupTimeoutMs <= 100 || !cfg.rpmDeviationMs || cfg.rpmFeedbackTimeoutMs <= 100 ||
            cfg.spinupTimeoutMs >= 0x80000000UL || cfg.rpmDeviationMs >= 0x80000000UL ||
            cfg.rpmFeedbackTimeoutMs >= 0x80000000UL || !inputsReady_) return false;
        if (cfg.startup.phaseTimeoutMs <= 2000 || cfg.startup.phaseTimeoutMs >= 0x80000000UL ||
            cfg.home.phaseTimeoutMs <= 500 || cfg.home.phaseTimeoutMs >= 0x80000000UL ||
            cfg.home.forwardSeekVelocityUmPerSecond <= 0 ||
            cfg.home.forwardFineVelocityUmPerSecond <= 0 || cfg.home.forwardSlowVelocityUmPerSecond <= 0 ||
            cfg.home.forwardSlowVelocityUmPerSecond > cfg.home.forwardSeekVelocityUmPerSecond ||
            cfg.home.reverseSlowVelocityUmPerSecond > cfg.home.reverseFastVelocityUmPerSecond ||
            cfg.home.forwardBackoffUm >= 0 || cfg.home.forwardBeamOffsetUm < 0 ||
            cfg.home.reverseFastVelocityUmPerSecond <= 0 || cfg.home.reverseSlowVelocityUmPerSecond <= 0 ||
            cfg.home.reverseBackVelocityUmPerSecond >= 0 || cfg.home.reverseFineVelocityUmPerSecond <= 0 ||
            cfg.home.reverseBeamOffsetUm < 0 || cfg.eject.seekVelocityUmPerSecond <= 0 ||
            cfg.eject.maxSeekDistanceUm <= 0 || !cfg.eject.advanceVelocityUmPerSecond ||
            cfg.eject.advanceDistanceUm <= 0 || !cfg.eject.timeoutMs ||
            cfg.eject.timeoutMs >= 0x80000000UL) return false;
        for (size_t i = 0; i < 3; ++i) {
            const TorqueLimits &t = cfg.torque[i];
            const AlarmLevel level = cfg.tools[i].alarmLevel;
            if (level != AlarmLevel::FaultHigh && level != AlarmLevel::FaultLow) return false;
            if (!cfg.tools[i].feedbackVerified || !cfg.tools[i].fullScaleRpm ||
                cfg.minPositionUm[i] >= cfg.maxPositionUm[i] ||
                !isfinite(cfg.countsPerMm[i]) || cfg.countsPerMm[i] <= 0.0 ||
                !cfg.axisMaxVelocityUmPerSecond[i] || !cfg.axisMaxAccelerationUmPerSecond2[i] ||
                !cfg.axisEStopDecelerationUmPerSecond2[i] ||
                !isfinite(t.minimumPercent) || !isfinite(t.maximumPercent) ||
                t.minimumPercent < -100.0f || t.maximumPercent > 100.0f ||
                t.minimumPercent > t.maximumPercent || !t.outOfRangeDelayMs ||
                t.outOfRangeDelayMs >= 0x80000000UL ||
                torque_[i].status() == TorqueStatus::Fault) return false;
        }
        AxisDriverUnits drivers[3]{};
        for (size_t i = 0; i < 3; ++i) {
            if (!drivers[i].configure(cfg.countsPerMm[i], cfg.axisMaxVelocityUmPerSecond[i],
                                      cfg.axisMaxAccelerationUmPerSecond2[i],
                                      cfg.axisEStopDecelerationUmPerSecond2[i])) return false;
        }
        // Reject unrepresentable commands before cycling hub power or moving.
        const LinealHomeConfig &h = cfg.home;
        const int32_t speeds[] = {h.forwardSeekVelocityUmPerSecond,
            h.forwardFineVelocityUmPerSecond, h.forwardSlowVelocityUmPerSecond,
            h.reverseFastVelocityUmPerSecond, h.reverseSlowVelocityUmPerSecond,
            h.reverseBackVelocityUmPerSecond, h.reverseFineVelocityUmPerSecond,
            cfg.eject.seekVelocityUmPerSecond};
        int32_t converted;
        const int64_t xLimit = cfg.axisMaxVelocityUmPerSecond[0];
        for (int32_t speed : speeds) {
            if (speed < -xLimit || speed > xLimit || !drivers[0].velocity(speed, converted)) return false;
        }
        const int32_t distances[] = {h.forwardBackoffUm, h.forwardBeamOffsetUm, h.forwardReferenceUm,
            h.reverseStartUm, h.reverseBeamOffsetUm, h.reverseReferenceUm,
            cfg.eject.maxSeekDistanceUm, cfg.eject.advanceDistanceUm};
        for (int32_t distance : distances) {
            if (!drivers[0].position(distance, converted)) return false;
        }
        if (cfg.eject.advanceVelocityUmPerSecond > xLimit ||
            cfg.eject.advanceVelocityUmPerSecond > INT32_MAX ||
            !drivers[0].velocity(static_cast<int32_t>(cfg.eject.advanceVelocityUmPerSecond), converted) ||
            !drivers[1].position(cfg.startup.yHomeOffsetUm, converted) ||
            !drivers[2].position(cfg.startup.zHomeOffsetUm, converted) ||
            !drivers[2].position(cfg.startup.zParkUm, converted)) return false;
        {
            const uint32_t cap = ClampControl<ClearCoreRuntime>::loadingLimit(cfg.clamps, xLimit);
            if (!drivers[0].velocity(static_cast<int32_t>(cap), converted)) return false;
        }
        // Startup programs the drive limits and establishes the Y/Z origins.
        bool needsStartup = cfg.startup.yHomeOffsetUm != config_.startup.yHomeOffsetUm ||
                            cfg.startup.zHomeOffsetUm != config_.startup.zHomeOffsetUm;
        for (size_t i = 0; i < 3; ++i) {
            if (cfg.countsPerMm[i] != config_.countsPerMm[i] ||
                cfg.axisMaxVelocityUmPerSecond[i] != config_.axisMaxVelocityUmPerSecond[i] ||
                cfg.axisMaxAccelerationUmPerSecond2[i] != config_.axisMaxAccelerationUmPerSecond2[i] ||
                cfg.axisEStopDecelerationUmPerSecond2[i] != config_.axisEStopDecelerationUmPerSecond2[i])
                needsStartup = true;
            drivers_[i] = drivers[i];
        }
        if (needsStartup) homed_ = false;
        // A new job or calibration cannot inherit another lineal's position.
        clamps_.invalidate();
        sweep_.reset();
        linealReferenceValid_ = false;
        config_ = cfg;
        for (size_t i = 0; i < 3; ++i) torque_[i].configure(cfg.torque[i]);
        configured_ = true;
        return true;
    }
    bool requestStartup(uint32_t now) {
        if (!basePermitted() || clamps_.tracking() || startup_.result() == StartupResult::Running ||
            drill_.result() == DrillResult::Running ||
            home_.result() == HomeResult::Running || eject_.result() == EjectResult::Running ||
            bank_.active() != SpindleBank::NoSpindle) return false;
        if (!pressureAboveCutoff()) return false;
        homed_ = false; linealReferenceValid_ = false;
        return startup_.start(config_.startup, now);
    }
    bool requestHome(HomeEnd end, uint32_t now) {
        if (!homed_ || !basePermitted() || startup_.result() == StartupResult::Running ||
            home_.result() == HomeResult::Running || drill_.result() == DrillResult::Running ||
            eject_.result() == EjectResult::Running ||
            bank_.active() != SpindleBank::NoSpindle) return false;
        if (end == HomeEnd::Forward && (clamps_.tracking() || ::beam1() || ::beam2() || ::beam3())) return false;
        if (end == HomeEnd::Reverse && (!linealReferenceValid_ || !clamps_.tracking())) return false;
        if (!pressureAboveCutoff()) return false;
        if (!home_.start(end, config_.home, now)) return false;
        sweep_.reset();
        observedEnd_ = end;
        if (end == HomeEnd::Forward) clamps_.invalidate();
        linealReferenceValid_ = false;
        return true;
    }
    bool requestDrill(const DrillRequest &request, uint32_t now) {
        if (!homed_ || !linealReferenceValid_ || startup_.result() == StartupResult::Running ||
            home_.result() == HomeResult::Running || eject_.result() == EjectResult::Running ||
            bank_.active() != SpindleBank::NoSpindle || !basePermitted()) return false;
        if (!pressureAboveCutoff()) return false;
        return drill_.start(request, now);
    }
    bool requestEject(uint32_t now) {
        if (!permitted() || startup_.result() == StartupResult::Running ||
            home_.result() == HomeResult::Running || drill_.result() == DrillResult::Running ||
            bank_.active() != SpindleBank::NoSpindle ||
            static_cast<uint32_t>(config_.eject.seekVelocityUmPerSecond) > config_.axisMaxVelocityUmPerSecond[0] ||
            config_.eject.advanceVelocityUmPerSecond > config_.axisMaxVelocityUmPerSecond[0]) return false;
        if (!pressureAboveCutoff()) return false;
        if (!eject_.start(config_.eject, now)) return false;
        clamps_.beginEject();
        return true;
    }
    ClampState clampState() const { return clamps_.state(); }
    uint32_t clampSpeedLimitUmPerSecond() const { return clamps_.tracking() ? clamps_.speedLimit() : 0; }
    uint8_t commandedClamps() const { return clamps_.commandedDown(); }
    bool endSlope(HomeEnd end, EndSlope &out) const {
        return linealReferenceValid_ && observedEnd_ == end &&
               sweep_.estimate(config_.geometry, config_.clamps.linealDirection, out);
    }
    bool measuredLengthUm(int32_t &length) const { return clamps_.measuredLengthUm(length); }
    bool linealEndsUm(int64_t &leading, int64_t &trailing) const {
        if (!clamps_.lengthKnown()) return false;
        leading = clamps_.leadingUm();
        trailing = clamps_.trailingUm();
        return true;
    }
    SupervisorFault currentFault() const { return supervisor_.fault(); }
    StartupResult startupStatus() const { return startup_.result(); }
    HomeResult homeStatus() const { return home_.result(); }
    DrillResult drillStatus() const { return drill_.result(); }
    EjectResult ejectStatus() const { return eject_.result(); }
    bool linealReferenceValid() const { return linealReferenceValid_; }
    bool recovering() const { return recovering_; }
    TorqueStatus torqueStatus(size_t axis) const { return axis < 3 ? torque_[axis].status() : TorqueStatus::Disabled; }
    bool torquePercent(size_t axis, float &percent) const {
        if (axis >= 3 || !torqueValid_[axis]) return false;
        percent = torqueReading_[axis]; return true;
    }
    bool spindleRpm(size_t toolIndex, uint32_t now, uint32_t &rpm) const {
        if (toolIndex >= 3 || bank_.active() != toolIndex || !rpmValid_[toolIndex] ||
            static_cast<uint32_t>(now - rpmSampleMs_[toolIndex]) >= config_.rpmFeedbackTimeoutMs) return false;
        rpm = rpmReading_[toolIndex]; return true;
    }
    // Commanded step reference only. End-finding can reset its origin.
    bool positionUm(size_t index, int32_t &um) const {
        if (!configured_ || index >= 3) return false;
        const int32_t counts = index == 0 ? Xaxis.PositionRefCommanded() :
                               index == 1 ? Yaxis.PositionRefCommanded() : Zaxis.PositionRefCommanded();
        return LinearUnits::countsToUm(counts, drivers_[index].countsPerMm, um);
    }
    bool beamState(size_t index, bool &broken) const {
        if (index >= 3) return false;
        broken = beams_[index]; return true;
    }

    // Called on every loop pass. No state machine is allowed to wait in place.
    void tick(uint32_t now) {
        beams_[0] = ::beam1(); beams_[1] = ::beam2(); beams_[2] = ::beam3();
        const bool eStop = estopActive();
        // Air to the clamps is vented during E-stop. Until workpiece retention
        // is confirmed, a recovered axis reference is not proof the lineal has
        // remained in place. This does not rehome the motor axes.
        if (eStop) linealReferenceValid_ = false;
        const bool motorAlert = fault();
        TorqueStatus ts[3] = {sampleTorque(Xaxis, 0, now), sampleTorque(Yaxis, 1, now), sampleTorque(Zaxis, 2, now)};
        sampleRpm(now);
        const SpindleMonitorState rpm = bank_.tick(now);
        supervisor_.tick(eStop, motorAlert, ts, 3, rpm);
        if (CcioMgr.LinkBroken()) supervisor_.raise(SupervisorFault::CcioLink);
        // Watch the selected drive through positioning, enable delay and cutting.
        if (drill_.result() == DrillResult::Running && driveAlarm(activeTool_ - 1))
            supervisor_.raise(SupervisorFault::SpindleDrive);
        if (configured_ && !pressureAboveCutoff() &&
            (clamps_.tracking() || recovering_ || startup_.result() == StartupResult::Running || home_.result() == HomeResult::Running ||
             drill_.result() == DrillResult::Running || eject_.result() == EjectResult::Running))
            supervisor_.raise(SupervisorFault::Pressure);
        if (!supervisorFault() && !recovering_) {
            if (home_.result() == HomeResult::Running && clamps_.state() == ClampState::Inactive) {
                if (beam1() || beam2() || beam3()) supervisor_.raise(SupervisorFault::Clamp);
                else clamps_.begin(config_.clamps, config_.axisMaxVelocityUmPerSecond[0], now);
            }
            if (clamps_.state() != ClampState::Inactive) {
                int32_t x;
                if (!positionUm(0, x) || !clamps_.tick(now, x, beam1()) ||
                    (bank_.active() != SpindleBank::NoSpindle && !clamps_.drillReady()))
                    clampFault();
                else if (home_.observingLeading()) sweep_.sample(x, beams_[1], beams_[2]);
                else if (home_.observingTrailing()) sweep_.sample(x, !beams_[1], !beams_[2]);
                else if (home_.result() == HomeResult::Running && home_.reverseReapproach())
                    sweep_.reset();
            }
        }
        if (!supervisorFault() && pendingX_ != PendingX::None) {
            if (now - xMoveStarted_ >= config_.motionTimeoutMs) supervisor_.raise(SupervisorFault::Clamp);
            else if (!clamps_.settled()) return;
            else if (!issueX(now)) supervisor_.raise(SupervisorFault::Operation);
            else return;
        }
        if (supervisor_.fault() != SupervisorFault::None) {
            startup_.cancel(); home_.cancel(); drill_.cancel(); eject_.cancel();
            digitalWrite(redMastPin, HIGH);
            return;
        }
        digitalWrite(redMastPin, LOW);
        if (recovering_) {
            if (static_cast<uint32_t>(now - recoveryStarted_) >= config_.motionTimeoutMs) {
                recovering_ = false;
                supervisor_.raise(SupervisorFault::Operation);
            } else if (Xaxis.HlfbState() == MotorDriver::HLFB_ASSERTED &&
                       Yaxis.HlfbState() == MotorDriver::HLFB_ASSERTED &&
                       Zaxis.HlfbState() == MotorDriver::HLFB_ASSERTED) {
                recovering_ = false;
                axesEnabled_ = true;
            }
            return;
        }
        if (startup_.result() == StartupResult::Running) {
            StartupResult r = startup_.tick(now);
            if (r == StartupResult::Complete) { homed_ = true; axesEnabled_ = true; }
            else if (r != StartupResult::Running) supervisor_.raise(SupervisorFault::Operation);
        } else if (home_.result() == HomeResult::Running) {
            HomeResult r = home_.tick(now);
            if (r == HomeResult::Complete) {
                linealReferenceValid_ = clamps_.lengthKnown() && clamps_.supported();
                if (!linealReferenceValid_) supervisor_.raise(SupervisorFault::Clamp);
                else {
                    clamps_.restoreLimit(config_.axisMaxVelocityUmPerSecond[0]);
                    Xaxis.VelMax(drivers_[0].velocityCountsPerSecond);
                }
            }
            else if (r != HomeResult::Running) supervisor_.raise(SupervisorFault::Operation);
        } else if (drill_.result() == DrillResult::Running) {
            if (drill_.tick(now) == DrillResult::Fault) supervisor_.raise(SupervisorFault::Operation);
        } else if (eject_.result() == EjectResult::Running) {
            EjectResult r = eject_.tick(now);
            if (r != EjectResult::Running) {
                linealReferenceValid_ = false;
                clamps_.invalidate();
            }
            if (r != EjectResult::Running && r != EjectResult::Complete) supervisor_.raise(SupervisorFault::Operation);
        }
    }

    // Explicit acknowledgement permits the motor-configured position recovery
    // after a released E-stop. It does not resume the interrupted job.
    bool acknowledge() {
        if (estopActive() || CcioMgr.LinkBroken() || startup_.result() == StartupResult::Running ||
            home_.result() == HomeResult::Running || drill_.result() == DrillResult::Running ||
            eject_.result() == EjectResult::Running) return false;
        const SupervisorFault prior = supervisor_.fault();
        if (prior == SupervisorFault::None) return false;
        if ((homed_ || prior == SupervisorFault::Pressure) && !pressureAboveCutoff()) return false;
        if (prior == SupervisorFault::SpindleDrive &&
            (!activeTool_ || driveAlarm(activeTool_ - 1))) return false;
        MotorDriver::AlertRegMotor permitted;
        permitted.bit.MotionCanceledSensorEStop = true;
        permitted.bit.MotionCanceledMotorDisabled = true;
        permitted.bit.MotionCanceledInAlert = true;
        MotorDriver *axes[] = {&Xaxis, &Yaxis, &Zaxis};
        for (size_t i = 0; i < 3; ++i)
            if (axes[i]->AlertReg().reg & ~permitted.reg) return false;
        for (size_t i = 0; i < 3; ++i) axes[i]->ClearAlerts(permitted.reg);
        if (fault()) return false;
        for (size_t i = 0; i < 3; ++i) {
            if (torque_[i].status() == TorqueStatus::Fault) {
                torque_[i].disable();
                if (!torque_[i].configure(config_.torque[i])) return false;
            }
        }
        if (!supervisor_.acknowledge(true)) return false;
        if (homed_) {
            recovering_ = true; recoveryStarted_ = millis();
            Zaxis.EnableRequest(true); Yaxis.EnableRequest(true); Xaxis.EnableRequest(true);
        }
        return true;
    }

    // Hardware operations shared by startup, homing, cycle and drill tasks.
    bool estopActive() { return !digitalRead(EstopPin); }
    bool fault() { return Xaxis.StatusReg().bit.AlertsPresent || Yaxis.StatusReg().bit.AlertsPresent || Zaxis.StatusReg().bit.AlertsPresent; }
    bool permitted() { return basePermitted() && homed_ && axesEnabled_; }
    bool drillPermitted() { return permitted(); }
    bool drillFault() { return supervisorFault(); }
    bool supervisorFault() { return supervisor_.fault() != SupervisorFault::None; }
    void safeOutputs() { stopAll(); }
    void hubPower(bool on) { digitalWrite(power4hubPin, on ? HIGH : LOW); }
    // Used by lineal homing for a normal X stop. Startup failures are escalated
    // by tick() to the supervisor, which stops all axes and disables spindles.
    void stop() {
        pendingX_ = PendingX::None;
        Xaxis.MoveStopAbrupt();
        xMove_.cancel();
        clamps_.stopped();
    }
    void stopAll() {
        pendingX_ = PendingX::None;
        linealReferenceValid_ = false;
        clamps_.invalidate();
        axesEnabled_ = false; recovering_ = false;
        Xaxis.MoveStopAbrupt(); Yaxis.MoveStopAbrupt(); Zaxis.MoveStopAbrupt();
        if (configured_) Xaxis.VelMax(drivers_[0].velocityCountsPerSecond);
        Xaxis.EnableRequest(false); Yaxis.EnableRequest(false); Zaxis.EnableRequest(false);
        xMove_.cancel(); yMove_.cancel(); zMove_.cancel();
        stopSpindle();
    }
    bool configureAxes() {
        MotorMgr.MotorInputClocking(MotorManager::CLOCK_RATE_NORMAL);
        MotorMgr.MotorModeSet(MotorManager::MOTOR_ALL, Connector::CPM_MODE_STEP_AND_DIR);
        MotorDriver *axes[] = {&Xaxis, &Yaxis, &Zaxis};
        for (size_t i = 0; i < 3; ++i) {
            axes[i]->HlfbMode(MotorDriver::HLFB_MODE_HAS_BIPOLAR_PWM);
            if (!axes[i]->HlfbCarrier(MotorDriver::HLFB_CARRIER_482_HZ) ||
                !axes[i]->EStopConnector(EstopPin)) return false;
            axes[i]->VelMax(drivers_[i].velocityCountsPerSecond);
            axes[i]->AccelMax(drivers_[i].accelerationCountsPerSecond2);
            axes[i]->EStopDecelMax(drivers_[i].decelerationCountsPerSecond2);
            axes[i]->PolarityInvertSDDirection(true);
        }
        return true;
    }
    bool enable(StartupAxis a) { axis(a).EnableRequest(true); return true; }
    bool ready(StartupAxis a) { return axis(a).HlfbState() == MotorDriver::HLFB_ASSERTED; }
    bool relativeUm(StartupAxis a, int32_t um) { return moveUm(a, um, false, millis()); }
    bool absoluteUm(StartupAxis a, int32_t um) { return moveUm(a, um, true, millis()); }
    StartupMove moveStatus(StartupAxis a) {
        MoveResult r = task(a).tick(millis());
        return r == MoveResult::Complete ? StartupMove::Complete : r == MoveResult::Running ? StartupMove::Running : StartupMove::Failed;
    }
    bool setReferenceUm(StartupAxis a, int32_t um) {
        int32_t counts;
        if (!drivers_[static_cast<size_t>(a)].position(um, counts)) return false;
        axis(a).PositionRefSet(counts);
        return true;
    }
    bool beam1() { return beams_[0]; } bool beam2() { return beams_[1]; } bool beam3() { return beams_[2]; }
    // Homing and ejection are mutually exclusive. Convert the difference once.
    void markX() { xMarkCounts_ = Xaxis.PositionRefCommanded(); }
    bool xTravelUm(int32_t &um) const {
        return drivers_[0].travelUm(xMarkCounts_, Xaxis.PositionRefCommanded(), um);
    }
    bool velocityUmPerSecond(int32_t speed) {
        int32_t rate;
        const int32_t limit = static_cast<int32_t>(clamps_.speedLimit());
        if (speed > limit) speed = limit;
        if (speed < -limit) speed = -limit;
        if (!drivers_[0].velocity(speed, rate)) return false;
        const bool moving = clamps_.moving();
        if (!clamps_.prepare(speed, millis())) return clampFault();
        if (moving) return Xaxis.MoveVelocity(rate);
        return stageX(PendingX::Velocity, rate, millis());
    }
    bool relativeUm(int32_t um) { return relativeUm(StartupAxis::X, um); }
    bool absoluteUm(int32_t um) { return absoluteUm(StartupAxis::X, um); }
    HomeMove moveStatus() {
        MoveResult r = xMove_.tick(millis());
        if (r == MoveResult::Complete) clamps_.stopped();
        return r == MoveResult::Complete ? HomeMove::Complete : r == MoveResult::Running ? HomeMove::Running : HomeMove::Failed;
    }
    bool supported() const { return clamps_.supported(); }
    bool contactRequested() const { return clamps_.commandedDown() != 0; }
    bool readyForFine() const { return supported() && clamps_.settled(); }
    bool lengthKnown() const { return clamps_.lengthKnown(); }
    bool wheelsRaised() const { return clamps_.state() == ClampState::Seeking; }
    bool captureLeading() {
        int32_t x;
        return positionUm(0, x) && clamps_.captureLeading(x);
    }
    bool setEndReferenceUm(bool forward, int32_t um) {
        int32_t x;
        if (!setReferenceUm(StartupAxis::X, um) || !positionUm(0, x)) return false;
        if (clamps_.reference(forward, x)) return true;
        return clampFault();
    }
    bool clampManagerPermitsEject() const {
        return linealReferenceValid_ && clamps_.lengthKnown();
    }
    bool startEjectMoveUm(int32_t um, uint32_t speedUmPerSecond, uint32_t now) {
        int32_t rate;
        if (speedUmPerSecond > config_.axisMaxVelocityUmPerSecond[0] || speedUmPerSecond > INT32_MAX ||
            !drivers_[0].velocity(static_cast<int32_t>(speedUmPerSecond), rate)) return false;
        return moveUm(StartupAxis::X, um, false, now);
    }
    EjectMove ejectMoveStatus(uint32_t now) {
        MoveResult r = xMove_.tick(now);
        if (r == MoveResult::Complete && !clamps_.settled()) return EjectMove::Running;
        if (r == MoveResult::Complete && !clamps_.exited()) return EjectMove::Failed;
        return r == MoveResult::Complete ? EjectMove::Complete :
               r == MoveResult::Running ? EjectMove::Running : EjectMove::Failed;
    }
    void stopEject() { stop(); Xaxis.VelMax(drivers_[0].velocityCountsPerSecond); }
    void finishEject() { Xaxis.VelMax(drivers_[0].velocityCountsPerSecond); }

    bool validateDrill(const DrillRequest &r) {
        if (!permitted() || r.tool < 1 || r.tool > 3 || !r.spindleRpm ||
            r.spindleRpm > config_.tools[r.tool - 1].fullScaleRpm || !r.feedUmPerSecond ||
            r.feedUmPerSecond > config_.maxFeedUmPerSecond) return false;
        if (driveAlarm(r.tool - 1)) return false;
        const RuntimeToolConfig &t = config_.tools[r.tool - 1];
        int32_t unused, start, stop;
        uint32_t rate;
        const bool valid = holeTargetCounts(r.xUm, t.offsetXUm, unused) &&
               targetCounts(1, r.yUm, t.offsetYUm, unused) &&
               targetCounts(2, r.zStartUm, t.offsetZUm, start) &&
               targetCounts(2, r.zStopUm, t.offsetZUm, stop) && start != stop &&
               targetCounts(2, clearanceUm(), t.offsetZUm, unused) &&
               zFeedCounts(r.feedUmPerSecond, rate);
        if (valid) activeTool_ = r.tool;
        return valid;
    }
    int32_t clearanceUm() { return config_.zClearanceUm; }
    bool startDrillMove(DrillAxis a, int32_t um, uint32_t feed, uint32_t now) {
        if (activeTool_ < 1 || activeTool_ > 3) return false;
        const size_t index = a == DrillAxis::X ? 0 : a == DrillAxis::Y ? 1 : 2;
        const RuntimeToolConfig &t = config_.tools[activeTool_ - 1];
        int32_t counts;
        if (a == DrillAxis::X) {
            if (!holeTargetCounts(um, t.offsetXUm, counts)) return false;
        } else if (!targetCounts(index, um, index == 1 ? t.offsetYUm : t.offsetZUm, counts)) return false;
        if (a == DrillAxis::Z) {
            if (feed) {
                uint32_t stepsPerSecond;
                if (!zFeedCounts(feed, stepsPerSecond)) return false;
                Zaxis.VelMax(stepsPerSecond);
            } else Zaxis.VelMax(drivers_[2].velocityCountsPerSecond);
        }
        activeAxis_ = a == DrillAxis::X ? StartupAxis::X : a == DrillAxis::Y ? StartupAxis::Y : StartupAxis::Z;
        return move(activeAxis_, counts, true, now);
    }
    DrillMoveStatus drillMoveStatus(uint32_t now) {
        MoveResult r = task(activeAxis_).tick(now);
        if (r == MoveResult::Complete && activeAxis_ == StartupAxis::X) clamps_.stopped();
        if (r == MoveResult::Complete && activeAxis_ == StartupAxis::X && !clamps_.drillReady()) {
            if (!clamps_.settled() && now - xMoveStarted_ < config_.motionTimeoutMs)
                return DrillMoveStatus::Running;
            supervisor_.raise(SupervisorFault::Clamp);
            return DrillMoveStatus::Failed;
        }
        return r == MoveResult::Complete ? DrillMoveStatus::Complete : r == MoveResult::Running ? DrillMoveStatus::Running : DrillMoveStatus::Failed;
    }
    void stopDrillMotion() { Xaxis.MoveStopAbrupt(); Yaxis.MoveStopAbrupt(); Zaxis.MoveStopAbrupt(); }
    bool startSpindle(uint8_t tool, uint32_t rpm, uint32_t now) {
        if (!clamps_.drillReady() || tool < 1 || tool > 3 || tool != activeTool_ || bank_.active() != SpindleBank::NoSpindle) return false;
        const RuntimeToolConfig &t = config_.tools[tool - 1];
        if (!t.feedbackVerified || !t.fullScaleRpm || rpm > t.fullScaleRpm) return false;
        if (driveAlarm(tool - 1)) {
            supervisor_.raise(SupervisorFault::SpindleDrive);
            return false;
        }
        const uint32_t tolerance = static_cast<uint32_t>(static_cast<uint64_t>(rpm) * config_.rpmTolerancePercent / 100);
        SpindleMonitorConfig monitor{rpm - tolerance, rpm + tolerance, config_.spinupTimeoutMs,
                                    config_.rpmDeviationMs, config_.rpmFeedbackTimeoutMs};
        if (!bank_.start(tool - 1, monitor, now)) return false;
        rpmValid_[tool - 1] = false;
        ConnectorA9.InterruptEnable(false); ConnectorA11.InterruptEnable(false);
        lpmPulse1.reset(); lpmPulse3.reset();
        ConnectorA9.InterruptEnable(true); ConnectorA11.InterruptEnable(true);
        const uint32_t current = static_cast<uint32_t>(static_cast<uint64_t>(rpm) * config_.fullScaleCurrentUa / t.fullScaleRpm);
        digitalWrite(spindle1EnPin, LOW); digitalWrite(spindle2EnPin, LOW); digitalWrite(spindle3EnPin, LOW);
        digitalWrite(spindleDirPin, LOW);
        analogWrite(spindleSpeedPin, current, CURRENT, MICROAMPS);
        spindleEnablePending_ = true;
        spindleArmStarted_ = now;
        return true;
    }
    DrillMoveStatus spindleStatus(uint32_t now) {
        if (spindleEnablePending_) {
            if (static_cast<uint32_t>(now - spindleArmStarted_) < 100) return DrillMoveStatus::Running;
            ConnectorA9.InterruptEnable(false); ConnectorA11.InterruptEnable(false);
            lpmPulse1.reset(); lpmPulse3.reset();
            ConnectorA9.InterruptEnable(true); ConnectorA11.InterruptEnable(true);
            const int pin = activeTool_ == 1 ? spindle1EnPin : activeTool_ == 2 ? spindle2EnPin : spindle3EnPin;
            digitalWrite(pin, HIGH);
            spindleEnablePending_ = false;
            return DrillMoveStatus::Running;
        }
        SpindleMonitorState s = bank_.tick(now);
        return s == SpindleMonitorState::Ready ? DrillMoveStatus::Complete :
               s == SpindleMonitorState::SpinningUp ? DrillMoveStatus::Running : DrillMoveStatus::Failed;
    }
    void stopSpindle() {
        spindleEnablePending_ = false;
        for (size_t i = 0; i < 3; ++i) rpmValid_[i] = false;
        digitalWrite(spindle1EnPin, LOW); digitalWrite(spindle2EnPin, LOW); digitalWrite(spindle3EnPin, LOW);
        analogWrite(spindleSpeedPin, 0, CURRENT, MICROAMPS);
        bank_.stop();
        if (configured_) Zaxis.VelMax(drivers_[2].velocityCountsPerSecond);
    }

private:
    friend class ClampControl<ClearCoreRuntime>;
    void writeWheel(size_t index, bool down) {
        digitalWrite(clampPins[index], down ? HIGH : LOW);
    }
    bool driveAlarm(size_t index) const {
        const int pins[] = {spindle1AlarmPin, spindle2AlarmPin, spindle3AlarmPin};
        if (index >= 3) return true;
        const AlarmLevel level = config_.tools[index].alarmLevel;
        if (level == AlarmLevel::FaultHigh) return digitalRead(pins[index]) == HIGH;
        if (level == AlarmLevel::FaultLow) return digitalRead(pins[index]) == LOW;
        return true;
    }
    bool pressureAboveCutoff() const {
        if (!configured_) return false;
        const int mv = analogRead(manifoldPressurePin, MILLIVOLTS);
        return mv > config_.minimumPressureMv && mv <= 10000;
    }
    bool basePermitted() { return configured_ && inputsReady_ && !recovering_ && !estopActive() && !fault() && !supervisorFault(); }
    TorqueStatus sampleTorque(MotorDriver &motor, size_t index, uint32_t now) {
        if (motor.HlfbState() != MotorDriver::HLFB_HAS_MEASUREMENT) {
            torqueValid_[index] = false;
            return torque_[index].unavailable();
        }
        const float value = motor.HlfbPercent();
        torqueValid_[index] = isfinite(value) && value >= -100.0f && value <= 100.0f;
        if (!torqueValid_[index]) return torque_[index].unavailable();
        torqueReading_[index] = value;
        return torque_[index].sample(value, now);
    }
    bool holeTargetCounts(int32_t partXUm, int32_t toolMachineXUm, int32_t &counts) const {
        int32_t motorUm;
        return linealReferenceValid_ && clamps_.holeMotorTargetUm(partXUm, toolMachineXUm, motorUm) &&
               targetCounts(0, motorUm, 0, counts);
    }
    bool targetCounts(size_t i, int32_t um, int32_t offsetUm, int32_t &counts) const {
        const int64_t target = static_cast<int64_t>(um) + offsetUm;
        if (target < config_.minPositionUm[i] || target > config_.maxPositionUm[i]) return false;
        const double scale = config_.countsPerMm[i];
        if (!LinearUnits::umToCounts(static_cast<int32_t>(target), scale, counts)) return false;
        // A nearest step can put the commanded point just beyond a soft limit.
        const double steppedUm = static_cast<double>(counts) * LinearUnits::umPerMm / scale;
        return steppedUm >= config_.minPositionUm[i] && steppedUm <= config_.maxPositionUm[i];
    }
    bool zFeedCounts(uint32_t feed, uint32_t &rate) const {
        return feed <= config_.axisMaxVelocityUmPerSecond[2] &&
               LinearUnits::rateToCounts(feed, config_.countsPerMm[2], INT32_MAX, rate) &&
               rate <= drivers_[2].velocityCountsPerSecond;
    }
    MotorDriver &axis(StartupAxis a) { return a == StartupAxis::X ? Xaxis : a == StartupAxis::Y ? Yaxis : Zaxis; }
    MotionTask<MotorDriver> &task(StartupAxis a) { return a == StartupAxis::X ? xMove_ : a == StartupAxis::Y ? yMove_ : zMove_; }
    bool moveUm(StartupAxis a, int32_t um, bool absolute, uint32_t now) {
        int32_t counts;
        if (!drivers_[static_cast<size_t>(a)].position(um, counts)) return false;
        if (!absolute) {
            const int64_t end = static_cast<int64_t>(axis(a).PositionRefCommanded()) + counts;
            if (end < INT32_MIN || end > INT32_MAX) return false;
        }
        return move(a, counts, absolute, now);
    }
    enum class PendingX : uint8_t { None, Velocity, Relative, Absolute };
    bool clampFault() {
        supervisor_.raise(clamps_.tooShort() ? SupervisorFault::LinealTooShort : SupervisorFault::Clamp);
        return false;
    }
    bool issueX(uint32_t now) {
        const PendingX command = pendingX_;
        pendingX_ = PendingX::None;
        if (command == PendingX::Velocity) return Xaxis.MoveVelocity(pendingValue_);
        return xMove_.start(pendingValue_, command == PendingX::Absolute, now, config_.motionTimeoutMs);
    }
    // A start or reversal may require a wheel to finish lifting first. The main
    // loop continues sampling sensors and faults while the command is pending.
    bool stageX(PendingX command, int32_t value, uint32_t now) {
        pendingX_ = command;
        pendingValue_ = value;
        xMoveStarted_ = now;
        return !clamps_.settled() || issueX(now);
    }
    bool move(StartupAxis a, int32_t counts, bool absolute, uint32_t now) {
        if (a != StartupAxis::X) return task(a).start(counts, absolute, now, config_.motionTimeoutMs);
        if (!clamps_.tracking()) return false;
        const int32_t current = Xaxis.PositionRefCommanded();
        const int64_t end = absolute ? counts : static_cast<int64_t>(current) + counts;
        int32_t targetUm, rate;
        if (end < INT32_MIN || end > INT32_MAX ||
            !LinearUnits::countsToUm(static_cast<int32_t>(end), config_.countsPerMm[0], targetUm)) return false;
        const uint32_t limit = eject_.result() == EjectResult::Running &&
            config_.eject.advanceVelocityUmPerSecond < clamps_.speedLimit() ?
            config_.eject.advanceVelocityUmPerSecond : clamps_.speedLimit();
        if (!drivers_[0].velocity(static_cast<int32_t>(limit), rate)) return false;
        Xaxis.VelMax(static_cast<uint32_t>(rate));
        const int32_t speed = static_cast<int32_t>(limit);
        if (!clamps_.prepare(end < current ? -speed : speed, now, true, targetUm)) return clampFault();
        return stageX(absolute ? PendingX::Absolute : PendingX::Relative, counts, now);
    }
    void sampleRpm(uint32_t now) {
        size_t active = bank_.active();
        if (active == SpindleBank::NoSpindle || spindleEnablePending_) return;
        uint32_t rpm = 0;
        if (active == 1) {
            if (static_cast<uint32_t>(now - lastAnalogMs_) < 10) return;
            lastAnalogMs_ = now;
            if (spindle2FeedbackMvToRpm(analogRead(spindle2RPMPin, MILLIVOLTS), rpm)) recordRpm(active, rpm, now);
            return;
        }
        uint32_t width = 0, capturedUs = 0;
        if (active == 0) {
            ConnectorA9.InterruptEnable(false);
            bool got = lpmPulse1.takeDurationUs(width, capturedUs);
            ConnectorA9.InterruptEnable(true);
            if (got && static_cast<uint32_t>(micros() - capturedUs) / 1000 < config_.rpmFeedbackTimeoutMs &&
                spindlePulseDurationToRpm(width, rpm)) recordRpm(active, rpm, now);
        } else if (active == 2) {
            ConnectorA11.InterruptEnable(false);
            bool got = lpmPulse3.takeDurationUs(width, capturedUs);
            ConnectorA11.InterruptEnable(true);
            if (got && static_cast<uint32_t>(micros() - capturedUs) / 1000 < config_.rpmFeedbackTimeoutMs &&
                spindlePulseDurationToRpm(width, rpm)) recordRpm(active, rpm, now);
        }
    }
    void recordRpm(size_t index, uint32_t rpm, uint32_t now) {
        rpmReading_[index] = rpm; rpmSampleMs_[index] = now; rpmValid_[index] = true;
        bank_.sample(index, rpm, now);
    }
    AxisDriverUnits drivers_[3]{};
    int32_t xMarkCounts_ = 0;
    PendingX pendingX_ = PendingX::None;
    int32_t pendingValue_ = 0;
    uint32_t xMoveStarted_ = 0;
    RuntimeConfig config_{};
    bool configured_ = false, inputsReady_ = false, homed_ = false, linealReferenceValid_ = false;
    bool recovering_ = false, axesEnabled_ = false;
    uint8_t activeTool_ = 0;
    StartupAxis activeAxis_ = StartupAxis::X;
    uint32_t lastAnalogMs_ = 0, recoveryStarted_ = 0, spindleArmStarted_ = 0;
    bool spindleEnablePending_ = false;
    MotionTask<MotorDriver> xMove_, yMove_, zMove_;
    SpindleMonitor spindles_[3];
    SpindleBank bank_;
    TorqueMonitor torque_[3];
    bool torqueValid_[3]{};
    float torqueReading_[3]{};
    bool beams_[3]{};
    bool rpmValid_[3]{};
    uint32_t rpmReading_[3]{}, rpmSampleMs_[3]{};
    FaultSupervisor<ClearCoreRuntime> supervisor_;
    StartupTask<ClearCoreRuntime> startup_;
    LinealHomeTask<ClearCoreRuntime> home_;
    DrillTask<ClearCoreRuntime> drill_;
    EjectTask<ClearCoreRuntime> eject_;
    ClampControl<ClearCoreRuntime> clamps_;
    BeamSweep sweep_;
    HomeEnd observedEnd_ = HomeEnd::Forward;
};
