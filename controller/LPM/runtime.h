#pragma once
#include <math.h>
#include <limits.h>
#include "drill_task.h"
#include "calibration_curve.h"
#include "pressure_monitor.h"
#include "eject_task.h"
#include "clamp_control.h"
#include "fault_supervisor.h"
#include "lineal_home_task.h"
#include "axis_driver_units.h"
#include "machine_geometry.h"
#include "beam_sweep.h"
#include "forward_geometry.h"
#include "reference_pass.h"
#include "spindle_bank.h"
#include "spindle_feedback.h"
#include "startup_task.h"
#include "mast.h"

#ifdef LPM_PNEUMATIC_TEST
#ifndef LPM_ETHERNET_COMMISSIONING
#error "Pneumatic tests require the motion-disabled Ethernet commissioning firmware"
#endif
constexpr bool pneumaticBench = true;
#else
constexpr bool pneumaticBench = false;
#endif

#ifdef LPM_ETHERNET_COMMISSIONING
constexpr bool mastCommissioning = true;
#else
constexpr bool mastCommissioning = false;
#endif

// All physical values must be confirmed before setting verified=true.
// Logical digitalRead() result during a fault. Grounding a DI gives HIGH.
enum class AlarmLevel : uint8_t { Unverified, FaultHigh, FaultLow };
struct RuntimeToolConfig {
    int32_t offsetXUm, offsetYUm, offsetZUm;
    uint32_t fullScaleRpm;
    bool feedbackVerified;
    AlarmLevel alarmLevel;
    int32_t lengthOffsetUm; // signed correction in addition to spindle mounting Z
    uint32_t minRpm, maxFeedUmPerSecond, rpmTolerancePercent;
    uint32_t spinupTimeoutMs, rpmDeviationMs, rpmFeedbackTimeoutMs, coastMs;
    bool reverseAllowed;
    CalibrationCurve speed;
    int32_t effectiveZUm() const {
        return static_cast<int32_t>(int64_t(offsetZUm) + lengthOffsetUm);
    }
};
struct RuntimeConfig {
    bool verified;
    MachineGeometry geometry;
    ClampConfig clamps;
    uint32_t fullScaleCurrentUa; // current required for 10 V at the drive
    int32_t minPositionUm[3], maxPositionUm[3]; // Y/Z only, X rolls continuously
    double countsPerMm[3];
    uint32_t axisMaxVelocityUmPerSecond[3], axisMaxAccelerationUmPerSecond2[3];
    uint32_t axisEStopDecelerationUmPerSecond2[3];
    int32_t zClearanceUm;
    bool zClearanceVerified;
    uint32_t maxFeedUmPerSecond;
    uint32_t motionTimeoutMs, loadingTimeoutMs;
    int32_t minimumPressureMv; // exclusive A12 cutoff, verify against gauge
    CalibrationCurve pressure;
    uint32_t minimumMilliPsi;
    TorqueLimits torque[3], drillTorque[3];
    RuntimeToolConfig tools[3];
    StartupConfig startup;
    LinealHomeConfig home;
    EjectConfig eject;
    int32_t stockHeightUm; // overall profile height for trailing miter grip
    // Local commissioning data. V1 configure cannot grant these permissions.
    uint32_t maxJogUmPerSecond[3];
    bool spindleTestVerified, reverseSpindleVerified, indicatorsVerified;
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
        if (mastCommissioning) {
            hubPower(false);
            MotorDriver *axes[] = {&Xaxis, &Yaxis, &Zaxis};
            for (unsigned i=0;i<3;++i) {
                axes[i]->EnableRequest(false);
                axes[i]->HlfbMode(MotorDriver::HLFB_MODE_HAS_BIPOLAR_PWM);
                commissioningCarrier_[i]=axes[i]->HlfbCarrier(MotorDriver::HLFB_CARRIER_482_HZ);
            }
        }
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
        if (mastCommissioning) {
            if (pneumaticBench) {
                pinMode(airBurstPin, OUTPUT);
                digitalWrite(airBurstPin, LOW);
                if (ccioBoardCount == 3 && !CcioMgr.LinkBroken()) {
                    for (auto pin : clampPins) {
                        pinMode(pin, OUTPUT);
                        digitalWrite(pin, LOW);
                    }
                }
            }
            pinMode(buzzMastPin, OUTPUT);
            if (ccioBoardCount == 3 && !CcioMgr.LinkBroken())
                for (unsigned i=0; i<4; ++i) mast_.steady(i,false);
        } else {
            for (size_t i = 0; i < CLAMP_COUNT; ++i) pinMode(clampPins[i], OUTPUT);
        }
        pinMode(laser1Pin, OUTPUT); pinMode(laser2Pin, OUTPUT); pinMode(laser3Pin, OUTPUT);
        pinMode(beam1Pin, INPUT); pinMode(beam2Pin, INPUT); pinMode(beam3Pin, INPUT);
        for (unsigned i=0; i<3; ++i) emitter(i,!mastCommissioning);
        pinMode(spindle1AlarmPin, INPUT); pinMode(spindle2AlarmPin, INPUT); pinMode(spindle3AlarmPin, INPUT);
        ConnectorA9.Mode(Connector::INPUT_DIGITAL);
        ConnectorA11.Mode(Connector::INPUT_DIGITAL);
        ConnectorA9.FilterLength(0); ConnectorA11.FilterLength(0);
        ConnectorA10.Mode(Connector::INPUT_ANALOG);
        ConnectorA12.Mode(Connector::INPUT_ANALOG);
        const bool p1 = ConnectorA9.InterruptHandlerSet(lpmRpm1Interrupt, InputManager::CHANGE);
        const bool p3 = ConnectorA11.InterruptHandlerSet(lpmRpm3Interrupt, InputManager::CHANGE);
        InputMgr.InterruptsEnabled(true);
        inputsReady_ = p1 && p3 && (mastCommissioning ? ccioBoardCount == 3 : ccioBoardCount >= 3) && !CcioMgr.LinkBroken();
        stopAll();
        if (!inputsReady_) supervisor_.raise(SupervisorFault::Configuration);
    }

    // Only independently approved settings reach this installation path.
    bool configure(const RuntimeConfig &cfg) { return !mastCommissioning && validateOrInstall(cfg, false); }
private:
    // All axes must fit both driver counts and firmware coordinates.
    // Only the gantry has physical travel endpoints.
    static bool inRange(const RuntimeConfig &c, unsigned axis, double um) {
        if (!axis) return um >= INT32_MIN && um <= INT32_MAX;
        return um >= c.minPositionUm[axis] && um <= c.maxPositionUm[axis];
    }
    static bool inside(const RuntimeConfig &c, unsigned axis, int64_t um) {
        if (!inRange(c, axis, um)) return false;
        int32_t counts;
        if (!LinearUnits::umToCounts(int32_t(um), c.countsPerMm[axis], counts)) return false;
        const double actual = double(counts) * 1000 / c.countsPerMm[axis];
        return inRange(c, axis, actual);
    }
    // Tip height = gantry Z minus the combined signed correction. The
    // smallest correction identifies the highest tip on the shared carriage.
    static bool sharedPark(const RuntimeConfig &c, int32_t &counts) {
        if (c.startup.zParkUm >= 0 || c.zClearanceUm > -5000 ||
            c.startup.zHomeOffsetUm == INT32_MIN) return false;
        int64_t target = c.startup.zParkUm;
        for (const auto &t : c.tools) {
            const int64_t limit = int64_t(c.zClearanceUm) + t.offsetZUm + t.lengthOffsetUm;
            if (limit < target) target = limit;
        }
        if (target < c.minPositionUm[2] || target > c.maxPositionUm[2]) return false;
        const double scale = c.countsPerMm[2];
        // Round toward retraction so the furthest tip never rounds above the cap.
        if (!LinearUnits::roundedInt32(floor(target * scale / 1000.0), counts)) return false;
        const double actual = counts * 1000.0 / scale;
        return actual >= c.minPositionUm[2] && actual <= c.maxPositionUm[2] && actual <= target;
    }
    static bool validNetworkTargets(const RuntimeConfig &c) {
        const auto &g = c.geometry;
        if (g.beam2.zUm <= g.beam3.zUm || c.maxFeedUmPerSecond > c.axisMaxVelocityUmPerSecond[2] ||
            !inside(c, 0, c.home.reverseStartUm) || !inside(c, 1, 0) || !inside(c, 2, 0))
            return false;
        for (unsigned i = 1; i < 4; ++i)
            if (g.driveXUm[i] <= g.driveXUm[i - 1]) return false;
        for (unsigned i = 0; i < 3; ++i) {
            const auto &t = c.tools[i];
            int32_t ignored;
            if (i && (!LinearUnits::umToCounts(c.minPositionUm[i], c.countsPerMm[i], ignored) ||
                !LinearUnits::umToCounts(c.maxPositionUm[i], c.countsPerMm[i], ignored)))
                return false;
            uint32_t current;
            if (t.speed.count ? (!t.speed.read(t.minRpm, current) || !current)
                              : uint64_t(t.minRpm) * c.fullScaleCurrentUa < t.fullScaleRpm)
                return false;
        }
        return true;
    }
    bool validateOrInstall(const RuntimeConfig &cfg, bool checkOnly) {
        if (networkMotion_ || supervisorFault() || clamps_.tracking() || startup_.result() == StartupResult::Running ||
            home_.result() == HomeResult::Running || eject_.result() == EjectResult::Running ||
            recovering_ || bank_.active() != SpindleBank::NoSpindle ||
            drill_.result() == DrillResult::Running || (!checkOnly && (!cfg.verified || !cfg.zClearanceVerified)) ||
            cfg.axisMaxVelocityUmPerSecond[0] > xSpeedCeilingUmPerSecond ||
            !ClampControl<ClearCoreRuntime>::valid(cfg.clamps, cfg.axisMaxVelocityUmPerSecond[0], checkOnly) ||
            !cfg.fullScaleCurrentUa || cfg.fullScaleCurrentUa > 20000 ||
            !cfg.motionTimeoutMs || cfg.motionTimeoutMs >= 0x80000000UL ||
            cfg.minimumPressureMv <= 0 || cfg.minimumPressureMv > 10000 - PressureMonitor::marginMv || !cfg.maxFeedUmPerSecond ||
            !inputsReady_) return false;
        if (cfg.pressure.count && (!cfg.pressure.valid() ||
            cfg.pressure.points[cfg.pressure.count-1].x > 10000 ||
            cfg.pressure.points[cfg.pressure.count-1].x < uint32_t(cfg.minimumPressureMv + PressureMonitor::marginMv) ||
            cfg.minimumMilliPsi < cfg.pressure.points[0].y ||
            uint64_t(cfg.minimumMilliPsi) + PressureMonitor::marginMilliPsi > cfg.pressure.points[cfg.pressure.count-1].y)) return false;
        if (cfg.startup.phaseTimeoutMs <= 2000 || cfg.startup.phaseTimeoutMs >= 0x80000000UL ||
            cfg.home.phaseTimeoutMs <= 500 || cfg.home.phaseTimeoutMs >= 0x80000000UL ||
            cfg.home.forwardSeekVelocityUmPerSecond <= 0 ||
            cfg.home.fineVelocityUmPerSecond <= 0 || cfg.home.forwardSlowVelocityUmPerSecond <= 0 ||
            cfg.home.forwardSlowVelocityUmPerSecond > cfg.home.forwardSeekVelocityUmPerSecond ||
            cfg.home.reverseSlowVelocityUmPerSecond > cfg.home.reverseFastVelocityUmPerSecond ||
            cfg.home.backoffUm >= 0 || cfg.home.forwardBeamOffsetUm < 0 ||
            cfg.home.reverseFastVelocityUmPerSecond <= 0 || cfg.home.reverseSlowVelocityUmPerSecond <= 0 ||
            cfg.home.backoffVelocityUmPerSecond <= 0 || !cfg.loadingTimeoutMs || cfg.loadingTimeoutMs > 60000 ||
            cfg.home.reverseBeamOffsetUm < 0 || cfg.eject.seekVelocityUmPerSecond <= 0 ||
            !cfg.eject.advanceVelocityUmPerSecond ||
            cfg.eject.advanceVelocityUmPerSecond > uint32_t(cfg.eject.seekVelocityUmPerSecond) ||
            cfg.eject.releaseMarginUm < 0 || !cfg.eject.timeoutMs ||
            cfg.eject.timeoutMs >= 0x80000000UL) return false;
        for (size_t i = 0; i < 3; ++i) {
            TorqueMonitor check;
            if (!check.configure(cfg.torque[i]) || !check.configure(cfg.drillTorque[i])) return false;
            const RuntimeToolConfig &tool = cfg.tools[i];
            const int64_t z = int64_t(tool.offsetZUm) + tool.lengthOffsetUm;
            if (z < INT32_MIN || z > INT32_MAX ||
                !tool.rpmTolerancePercent || tool.rpmTolerancePercent >= 100 ||
                tool.spinupTimeoutMs <= 100 || !tool.rpmDeviationMs || tool.rpmFeedbackTimeoutMs <= 100 ||
                tool.spinupTimeoutMs >= 0x80000000UL || tool.rpmDeviationMs >= 0x80000000UL ||
                tool.rpmFeedbackTimeoutMs >= 0x80000000UL || !tool.coastMs || tool.coastMs >= cfg.motionTimeoutMs ||
                !tool.minRpm || tool.minRpm > tool.fullScaleRpm ||
                !tool.maxFeedUmPerSecond || tool.maxFeedUmPerSecond > cfg.maxFeedUmPerSecond ||
                cfg.maxJogUmPerSecond[i] > cfg.axisMaxVelocityUmPerSecond[i]) return false;
            if (tool.speed.count && (!tool.speed.valid() || tool.speed.points[0].x || tool.speed.points[0].y ||
                tool.speed.points[tool.speed.count-1].x != tool.fullScaleRpm ||
                tool.speed.points[tool.speed.count-1].y > cfg.fullScaleCurrentUa)) return false;
            const AlarmLevel level = cfg.tools[i].alarmLevel;
            if (level != AlarmLevel::FaultHigh && level != AlarmLevel::FaultLow) return false;
            if ((!checkOnly && !cfg.tools[i].feedbackVerified) || !cfg.tools[i].fullScaleRpm ||
                (i && cfg.minPositionUm[i] >= cfg.maxPositionUm[i]) ||
                !isfinite(cfg.countsPerMm[i]) || cfg.countsPerMm[i] <= 0.0 ||
                !cfg.axisMaxVelocityUmPerSecond[i] || cfg.axisMaxVelocityUmPerSecond[i] > INT32_MAX ||
                !cfg.axisMaxAccelerationUmPerSecond2[i] ||
                !cfg.axisEStopDecelerationUmPerSecond2[i] ||
                torque_[i].status() == TorqueStatus::Fault) return false;
        }
        AxisDriverUnits drivers[3]{};
        for (size_t i = 0; i < 3; ++i) {
            if (!drivers[i].configure(cfg.countsPerMm[i], cfg.axisMaxVelocityUmPerSecond[i],
                                      cfg.axisMaxAccelerationUmPerSecond2[i],
                                      cfg.axisEStopDecelerationUmPerSecond2[i])) return false;
        }
        // Reject unrepresentable commands before cycling hub power or moving.
        LinealHomeConfig h = cfg.home;
        if (!resolveForward(cfg.geometry, cfg.clamps, drivers[0], h)) return false;
        if (!inside(cfg, 0, cfg.clamps.leadingAtBeam3Um)) return false;
        const int32_t speeds[] = {h.forwardSeekVelocityUmPerSecond,
            h.fineVelocityUmPerSecond, h.forwardSlowVelocityUmPerSecond,
            h.reverseFastVelocityUmPerSecond, h.reverseSlowVelocityUmPerSecond,
            h.backoffVelocityUmPerSecond,
            cfg.eject.seekVelocityUmPerSecond};
        int32_t converted;
        const int64_t xLimit = cfg.axisMaxVelocityUmPerSecond[0];
        for (int32_t speed : speeds) {
            if (speed < -xLimit || speed > xLimit || !drivers[0].velocity(speed, converted)) return false;
        }
        const int32_t distances[] = {h.backoffUm, h.forwardBeamOffsetUm,
            h.reverseStartUm, h.reverseBeamOffsetUm};
        for (int32_t distance : distances) {
            if (!drivers[0].position(distance, converted)) return false;
        }
        if (cfg.eject.advanceVelocityUmPerSecond > xLimit ||
            cfg.eject.advanceVelocityUmPerSecond > INT32_MAX ||
            !drivers[0].velocity(static_cast<int32_t>(cfg.eject.advanceVelocityUmPerSecond), converted) ||
            !drivers[1].position(cfg.startup.yHomeOffsetUm, converted) ||
            !drivers[2].position(cfg.startup.zHomeOffsetUm, converted) ||
            !drivers[2].position(cfg.startup.zParkUm, converted)) return false;
        int32_t park;
        // Y homes while Z is at motor home. Require at least park clearance there.
        if (!sharedPark(cfg, park) ||
            !drivers[2].position(-cfg.startup.zHomeOffsetUm, converted) || converted > park) return false;
        {
            const uint32_t cap = ClampControl<ClearCoreRuntime>::loadingLimit(cfg.clamps, xLimit);
            if (!drivers[0].velocity(static_cast<int32_t>(cap), converted)) return false;
        }
        if (checkOnly) return true;
        // Startup programs the drive limits and establishes the Y/Z origins.
        bool needsStartup = park != parkCounts_ || cfg.startup.yHomeOffsetUm != config_.startup.yHomeOffsetUm ||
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
        if (cfg.indicatorsVerified) {
            pinMode(buzzMastPin, OUTPUT);
            digitalWrite(buzzMastPin, LOW);
        }
        parkCounts_ = park;
        config_ = cfg;
        pressure_ = PressureMonitor{};
        for (size_t i = 0; i < 3; ++i) torque_[i].configure(cfg.torque[i]);
        cuttingLimits_ = false;
        configured_ = true;
        return true;
    }
public:
    bool requestStartup(uint32_t now) {
        if (!basePermitted() || clamps_.tracking() || startup_.result() == StartupResult::Running ||
            drill_.result() == DrillResult::Running ||
            home_.result() == HomeResult::Running || eject_.result() == EjectResult::Running ||
            bank_.active() != SpindleBank::NoSpindle) return false;
        if (!pressureAboveCutoff()) return false;
        homed_ = false; linealReferenceValid_ = false;
        return startup_.start(config_.startup, now);
    }
    bool requestHome(HomeEnd end, uint32_t now, int32_t toleranceUm = INT32_MAX) {
        if (!homed_ || !basePermitted() || startup_.result() == StartupResult::Running ||
            home_.result() == HomeResult::Running || drill_.result() == DrillResult::Running ||
            eject_.result() == EjectResult::Running ||
            bank_.active() != SpindleBank::NoSpindle) return false;
        if (end == HomeEnd::Forward && (clamps_.tracking() || ::beam1() || ::beam2() || ::beam3())) return false;
        if (end == HomeEnd::Reverse && (!linealReferenceValid_ || !clamps_.tracking())) return false;
        if (!pressureAboveCutoff()) return false;
        if (end == HomeEnd::Reverse) {
            const auto &g = config_.clamps;
            if (!clamps_.lengthKnown() || !inside(config_, 0, int64_t(g.trailingAtBeam2Um) +
                clamps_.leadingUm() - clamps_.trailingUm())) return false;
        }
        LinealHomeConfig h = config_.home;
        if (!resolveForward(config_.geometry, config_.clamps, drivers_[0], h) ||
            !home_.start(end, h, now, config_.loadingTimeoutMs)) return false;
        if (end == HomeEnd::Reverse && !h.reverseStartUm && !h.reverseBeamOffsetUm) {
            const auto &c = config_.clamps;
            // Net motor travel to the corrected B2 crossing, less approach room.
            const int64_t travel = (int64_t(c.trailingAtBeam2Um) - clamps_.trailingUm()) *
                                   c.linealDirection + h.backoffUm - c.uncertaintyUm;
            int32_t current, target;
            if (!positionUm(0, current) || travel < INT32_MIN || travel > INT32_MAX ||
                !targetCounts(0, current, int32_t(travel), target) ||
                !move(StartupAxis::X, target, true, now, h.reverseFastVelocityUmPerSecond)) {
                home_.cancel();
                return false;
            }
            home_.trackedApproachIssued(now);
        }
        sweep_.reset();
        referencePass_ = ReferencePass{};
        trailingToleranceUm_ = toleranceUm;
        trailingErrorUm_ = 0;
        observedEnd_ = end;
        if (end == HomeEnd::Forward) clamps_.invalidate();
        linealReferenceValid_ = false;
        return true;
    }
    bool requestDrill(const DrillRequest &request, uint32_t now, bool keepSpindle = false) {
        if (!homed_ || !linealReferenceValid_ || startup_.result() == StartupResult::Running ||
            home_.result() == HomeResult::Running || eject_.result() == EjectResult::Running ||
            !basePermitted() || !pressureAboveCutoff()) return false;
        if (bank_.active() != SpindleBank::NoSpindle &&
            (!keepSpindle || !compatibleSpindle(request))) return false;
        if (!drill_.start(request, now, keepSpindle)) return false;
        activeTool_ = request.tool;
        return true;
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
    bool clampCommandsKnown() const { return clampCommandsKnown_; }
    bool beamsSampled() const { return beamsSampled_; }
    bool endSlope(HomeEnd end, EndSlope &out) const {
        return linealReferenceValid_ && observedEnd_ == end &&
               sweep_.estimate(config_.geometry, config_.clamps.linealDirection, out);
    }
    bool referenceTravelUm(int32_t &span, int32_t &b2, int32_t &b3) const {
        return linealReferenceValid_ && referencePass_.read(span, b2, b3);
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
            static_cast<uint32_t>(now - rpmSampleMs_[toolIndex]) >= config_.tools[toolIndex].rpmFeedbackTimeoutMs) return false;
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
        beamsSampled_ = inputsReady_;
        const bool eStop = estopActive();
        if (mastCommissioning) {
            // No job, motor recovery, spindle or clamp state machine runs here.
            supervisor_.tick(eStop, fault(), nullptr, 0, SpindleMonitorState::Idle);
            if (CcioMgr.LinkBroken()) supervisor_.raise(SupervisorFault::CcioLink);
            serviceCommissioningOptics(now);
            return;
        }
        // Air to the clamps is vented during E-stop. Until workpiece retention
        // is confirmed, a recovered axis reference is not proof the lineal has
        // remained in place. This does not rehome the motor axes.
        if (eStop) linealReferenceValid_ = false;
        const bool motorAlert = fault();
        if (configured_ && !supervisorFault() && cuttingLimits_ != drill_.feeding()) {
            cuttingLimits_ = drill_.feeding();
            for (size_t i=0; i<3; ++i)
                if (!torque_[i].configure(cuttingLimits_ ? config_.drillTorque[i] : config_.torque[i]))
                    supervisor_.raise(SupervisorFault::Torque);
        }
        TorqueStatus ts[3] = {sampleTorque(Xaxis, 0, now), sampleTorque(Yaxis, 1, now), sampleTorque(Zaxis, 2, now)};
        sampleRpm(now);
        const SpindleMonitorState rpm = bank_.tick(now);
        supervisor_.tick(eStop, motorAlert, ts, 3, rpm);
        if (CcioMgr.LinkBroken()) supervisor_.raise(SupervisorFault::CcioLink);
        // Watch the selected drive through positioning, enable delay and cutting.
        if ((drill_.result() == DrillResult::Running || bank_.active() != SpindleBank::NoSpindle)
            && driveAlarm(activeTool_ - 1))
            supervisor_.raise(SupervisorFault::SpindleDrive);
        if (configured_ && !pressureAboveCutoff() &&
            (clamps_.tracking() || networkMotion_ || bank_.active() != SpindleBank::NoSpindle || recovering_ || startup_.result() == StartupResult::Running || home_.result() == HomeResult::Running ||
             drill_.result() == DrillResult::Running || eject_.result() == EjectResult::Running))
            supervisor_.raise(SupervisorFault::Pressure);
        if (!supervisorFault() && !recovering_) {
            if (home_.result() == HomeResult::Running && clamps_.state() == ClampState::Inactive) {
                if (beam1() || beam2() || beam3()) supervisor_.raise(SupervisorFault::Clamp);
                else clamps_.begin(config_.clamps, config_.axisMaxVelocityUmPerSecond[0], now);
            }
            if (clamps_.state() != ClampState::Inactive) {
                int32_t x;
                if (!positionUm(0, x) ||
                    !clamps_.tick(now, x, beam1()) ||
                    (bank_.active() != SpindleBank::NoSpindle && !clamps_.drillReady()))
                    clampFault();
                else if (home_.result() == HomeResult::Running) {
                    referencePass_.sample(x, beam1(), beam2());
                    if (home_.observingLeading()) sweep_.sample(x, beams_[1], beams_[2]);
                    else if (home_.observingTrailing()) sweep_.sample(x, !beams_[1], !beams_[2]);
                    else if (home_.reverseReapproach()) sweep_.reset();
                }
            }
        }
        if (!supervisorFault() && pendingX_ != PendingX::None) {
            if (eject_.expired(now)) supervisor_.raise(SupervisorFault::Timeout);
            else if (now - xMoveStarted_ >= config_.motionTimeoutMs) supervisor_.raise(SupervisorFault::Clamp);
            else if (!clamps_.settled()) return;
            else if (!issueX(now)) supervisor_.raise(SupervisorFault::Operation);
            else return;
        }
        if (supervisor_.fault() != SupervisorFault::None) {
            startup_.cancel(); home_.cancel(); drill_.cancel(); eject_.cancel();
            return;
        }
        if (recovering_) {
            if (static_cast<uint32_t>(now - recoveryStarted_) >= config_.motionTimeoutMs) {
                recovering_ = false;
                supervisor_.raise(SupervisorFault::Timeout);
            } else if (ready(StartupAxis::X) && ready(StartupAxis::Y) && ready(StartupAxis::Z)) {
                recovering_ = false;
                axesEnabled_ = true;
            }
            return;
        }
        if (startup_.result() == StartupResult::Running) {
            StartupResult r = startup_.tick(now);
            if (r == StartupResult::Complete) { homed_ = true; axesEnabled_ = true; }
            else if (r != StartupResult::Running) supervisor_.raise(
                r == StartupResult::LaserFault ? SupervisorFault::LaserCheckFailed :
                r == StartupResult::Interrupted ? SupervisorFault::Interrupted :
                r == StartupResult::TimedOut ? SupervisorFault::Timeout : SupervisorFault::Operation);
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
            else if (r == HomeResult::StockTimeout && networkMotion_) {
                // X already stopped. The Ethernet owner holds the pending load for Resume.
                clamps_.invalidate();
            }
            else if (r != HomeResult::Running) supervisor_.raise(
                r == HomeResult::BeamOrder ? SupervisorFault::BeamOrder :
                (r == HomeResult::TimedOut || r == HomeResult::StockTimeout) ? SupervisorFault::Timeout : SupervisorFault::Operation);
        } else if (drill_.result() == DrillResult::Running) {
            if (drill_.tick(now) == DrillResult::Fault) supervisor_.raise(SupervisorFault::Operation);
        } else if (eject_.result() == EjectResult::Running) {
            EjectResult r = eject_.tick(now);
            if (r != EjectResult::Running) {
                linealReferenceValid_ = false;
                clamps_.invalidate();
            }
            if (r != EjectResult::Running && r != EjectResult::Complete)
                supervisor_.raise(r == EjectResult::TimedOut ? SupervisorFault::Timeout : SupervisorFault::Operation);
        }
    }

    // Explicit acknowledgement permits the motor-configured position recovery
    // after a released E-stop. It does not resume the interrupted job.
    bool acknowledge() {
        if (estopActive() || CcioMgr.LinkBroken() || startup_.result() == StartupResult::Running ||
            home_.result() == HomeResult::Running || drill_.result() == DrillResult::Running ||
            eject_.result() == EjectResult::Running) return false;
        const SupervisorFault prior = supervisor_.fault();
        if (!inputsReady_ || prior == SupervisorFault::None) return false;
        if (mastCommissioning) {
            if (fault() || prior == SupervisorFault::CcioLink || !supervisor_.acknowledge(true)) return false;
            mast_.fault(false);
            return true;
        }
        if (prior == SupervisorFault::LaserCheckFailed && darkMask()) return false;
        if ((homed_ || prior == SupervisorFault::Pressure) && !pressureAboveCutoff()) return false;
        if (prior == SupervisorFault::SpindleDrive &&
            (!activeTool_ || driveAlarm(activeTool_ - 1))) return false;
        MotorDriver::AlertRegMotor permitted;
        permitted.bit.MotionCanceledSensorEStop = true;
        permitted.bit.MotionCanceledMotorDisabled = true;
        permitted.bit.MotionCanceledInAlert = true;
        MotorDriver *axes[] = {&Xaxis, &Yaxis, &Zaxis};
        for (auto motor : axes) {
            if (motor->AlertReg().reg & ~permitted.reg) return false;
            // Require the disabled state before accepting fresh settled feedback.
            if (homed_ && (motor->StatusReg().bit.ReadyState != MotorDriver::MOTOR_DISABLED ||
                           motor->StatusReg().bit.InEStopSensor ||
                           motor->HlfbState() != MotorDriver::HLFB_DEASSERTED ||
                           !motor->StepsComplete())) return false;
        }
        for (auto motor : axes) motor->ClearAlerts(permitted.reg);
        // ClearAlerts changes the alert register immediately. StatusReg is sampled later.
        if (fault() || estopActive() || CcioMgr.LinkBroken()) return false;
        for (size_t i = 0; i < 3; ++i) {
            if (torque_[i].status() == TorqueStatus::Fault) {
                torque_[i].disable();
                if (!torque_[i].configure(config_.torque[i])) return false;
            }
        }
        if (!supervisor_.acknowledge(true)) return false;
        mast_.fault(false);
        if (homed_) {
            recovering_ = true; recoveryStarted_ = millis();
            Zaxis.EnableRequest(true); Yaxis.EnableRequest(true); Xaxis.EnableRequest(true);
        }
        return true;
    }

    // Hardware operations shared by startup, homing, cycle and drill tasks.
    bool estopActive() { return !digitalRead(EstopPin); }
    bool fault() { return Xaxis.AlertReg().reg || Yaxis.AlertReg().reg || Zaxis.AlertReg().reg; }
    bool permitted() { return basePermitted() && homed_ && axesEnabled_; }
    bool drillPermitted() { return permitted(); }
    bool drillFault() { return supervisorFault(); }
    bool supervisorFault() { return supervisor_.fault() != SupervisorFault::None; }
    unsigned darkMask() const {
        return unsigned(beams_[0]) | (unsigned(beams_[1]) << 1) | (unsigned(beams_[2]) << 2);
    }
    void emitter(unsigned channel, bool on) {
        if (channel == 0) laser1(on);
        else if (channel == 1) laser2(on);
        else if (channel == 2) laser3(on);
    }
    void safeOutputs() { stopAll(); }
    void clearMast() {
        if (!inputsReady_ || CcioMgr.LinkBroken()) return;
        for (unsigned i=0; i<4; ++i) mast_.steady(i,false);
    }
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
        clampCommandsKnown_ = false;
        if (mastCommissioning) clearMast();
        if (supervisorFault() && (!mastCommissioning || (inputsReady_ && !CcioMgr.LinkBroken())))
            mast_.fault(true);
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
    bool ready(StartupAxis a) {
        auto &motor = axis(a);
        const auto &state = motor.StatusReg().bit;
        // With ASG-Position + torque, MOTOR_READY can include torque PWM.
        // AtTargetPosition also depends on the previous move being positional.
        return state.Enabled && state.ReadyState == MotorDriver::MOTOR_READY &&
               !state.InEStopSensor && !state.AlertsPresent && !state.MotorInFault && !state.StepsActive &&
               !motor.AlertReg().reg && motor.StepsComplete() &&
               motor.HlfbState() == MotorDriver::HLFB_ASSERTED;
    }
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
    bool backoffUm(int32_t um, int32_t speed) {
        int32_t counts;
        return um < 0 && speed > 0 && drivers_[0].position(um, counts) &&
               move(StartupAxis::X, counts, false, millis(), uint32_t(speed));
    }
    bool absoluteUm(int32_t um) { return absoluteUm(StartupAxis::X, um); }
    HomeMove moveStatus() {
        MoveResult r = xMove_.tick(millis());
        if (r == MoveResult::Complete) {
            clamps_.stopped();
            Xaxis.VelMax(drivers_[0].velocityCountsPerSecond);
        }
        return r == MoveResult::Complete ? HomeMove::Complete : r == MoveResult::Running ? HomeMove::Running : HomeMove::Failed;
    }
    bool supported() const { return clamps_.supported(); }
    bool contactRequested() const { return clamps_.commandedDown() != 0; }
    bool readyForFine() const { return supported() && clamps_.settled(); }
    bool lengthKnown() const { return clamps_.lengthKnown(); }
    bool wheelsRaised() const { return clamps_.state() == ClampState::Seeking; }
    bool captureLeading() {
        int32_t x;
        if (!positionUm(0, x) || !clamps_.captureLeading(x)) return false;
        if (!config_.clamps.upperCut.milliDegreesFromSquare &&
            !config_.clamps.lowerCut.milliDegreesFromSquare && !beam2() && !beam3())
            referencePass_.start(x);
        return true;
    }
    bool setEndReferenceUm(bool forward) {
        const auto &g = config_.clamps;
        int64_t tip = g.leadingAtBeam3Um;
        // Check both bounds before changing the motor reference. The independent
        // clamp uncertainty remains a hard limit even for a generous job tolerance.
        if (!forward) {
            if (!clamps_.lengthKnown() || !clamps_.supported()) return clampFault();
            const int64_t error = clamps_.trailingUm() - config_.clamps.trailingAtBeam2Um;
            tip = clamps_.leadingUm() - error; // B2 trailing tip + signed tracked length
            const int64_t limit = config_.clamps.uncertaintyUm;
            if (error < -limit || error > limit) return clampFault();
            if (error < -int64_t(trailingToleranceUm_) || error > trailingToleranceUm_) {
                trailingErrorUm_ = int32_t(error);
                return true; // stopped sample complete, preserve the previous anchor for review
            }
        }
        if (!inside(config_, 0, tip)) return false;
        const int32_t um = int32_t(tip);
        int32_t x, before;
        if (!positionUm(0, before) || !setReferenceUm(StartupAxis::X, um) || !positionUm(0, x)) return false;
        if (forward) referencePass_.fineReference(before, x);
        if (clamps_.reference(forward, x)) return true;
        return clampFault();
    }
    bool clampManagerPermitsEject() const {
        return linealReferenceValid_ && clamps_.lengthKnown();
    }
    // Round toward the exit so the estimated tail actually clears the
    // boundary. Check the quantized endpoint before issuing either leg.
    bool ejectCounts(int32_t distance, int32_t &counts) const {
        const double scale = config_.countsPerMm[0];
        if (distance <= 0 || !LinearUnits::roundedInt32(ceil(distance * scale / 1000), counts) ||
            counts <= 0) return false;
        const int64_t target = int64_t(Xaxis.PositionRefCommanded()) + counts;
        const double um = target * 1000.0 / scale;
        return target <= INT32_MAX && inRange(config_, 0, um);
    }
    bool planEject(int32_t &first, int32_t &total) const {
        const auto &g = config_.clamps;
        int32_t counts;
        return clampManagerPermitsEject() &&
            ejectDistances(clamps_.trailingUm(), g.linealDirection, g.trailingAtBeam2Um,
                           g.exitXUm, g.uncertaintyUm, first, total) && ejectCounts(total, counts);
    }
    int32_t ejectEndCounts_ = 0, ejectSwitchCounts_ = 0;
    bool ejectFast_ = false;
    bool ejectBeamOk() {
        const auto &g = config_.clamps;
        return (clamps_.trailingUm() - g.trailingAtBeam2Um) * g.linealDirection <
               g.uncertaintyUm || !beam2();
    }
    bool startTrackedEject(uint32_t now) {
        const auto &g = config_.clamps;
        const auto &e = config_.eject;
        const bool right = g.linealDirection > 0;
        const int32_t drive = config_.geometry.driveXUm[right ? 3 : 0];
        int32_t checkpoint, total, counts;
        if (!planEject(checkpoint, total) || !ejectBeamOk() || !ejectCounts(total, counts) ||
            (int64_t(g.exitXUm) - drive) * g.linealDirection <= 0) return false;
        const int32_t start = Xaxis.PositionRefCommanded();
        ejectEndCounts_ = start + counts; // checked by ejectCounts
        const auto &cut = right ? g.lowerCut : g.upperCut;
        const double step = 1000.0 / drivers_[0].countsPerMm;
        const int32_t fast = ejectFastTravel((drive - clamps_.trailingUm()) * g.linealDirection,
            ejectSetbackUm(config_.stockHeightUm, cut.milliDegreesFromSquare),
            e.releaseMarginUm, g.uncertaintyUm, step);
        const uint32_t cap = uint32_t(e.seekVelocityUmPerSecond);
        const uint32_t v = cap < clamps_.speedLimit() ? cap : clamps_.speedLimit();
        const double reserve = ejectBrakeReserve(v, drivers_[0].accelerationCountsPerSecond2 * step,
                                                 g.maxTickMs);
        ejectFast_ = v > e.advanceVelocityUmPerSecond && fast > reserve + step;
        if (!ejectFast_) return startEjectMoveUm(total, e.advanceVelocityUmPerSecond, now);
        int32_t trigger;
        if (!LinearUnits::roundedInt32(floor((fast - reserve) / step), trigger) ||
            trigger <= 0 || trigger >= counts) return false;
        ejectSwitchCounts_ = start + trigger;
        return startEjectMoveUm(fast, v, now);
    }
    EjectMove trackedEjectStatus(uint32_t now) {
        if (!ejectBeamOk()) return EjectMove::Failed;
        if (ejectFast_ && Xaxis.PositionRefCommanded() >= ejectSwitchCounts_) {
            const int32_t speed = int32_t(config_.eject.advanceVelocityUmPerSecond);
            int32_t rate, target;
            if (!drivers_[0].velocity(speed, rate) ||
                !LinearUnits::countsToUm(ejectEndCounts_, drivers_[0].countsPerMm, target) ||
                !clamps_.prepare(speed, now, true, target)) return EjectMove::Failed;
            Xaxis.VelMax(rate);
            if (!xMove_.extendAbsolute(ejectEndCounts_)) return EjectMove::Failed;
            ejectFast_ = false;
            return EjectMove::Running;
        }
        const EjectMove status = ejectMoveStatus(now);
        return ejectFast_ && status == EjectMove::Complete ? EjectMove::Failed : status;
    }
    bool startEjectMoveUm(int32_t um, uint32_t speed, uint32_t now) {
        int32_t counts;
        return speed && speed <= config_.axisMaxVelocityUmPerSecond[0] && ejectCounts(um, counts) &&
               move(StartupAxis::X, counts, false, now, speed);
    }
    EjectMove ejectMoveStatus(uint32_t now) {
        const MoveResult r = xMove_.tick(now);
        if (r == MoveResult::Complete) {
            clamps_.stopped();
            return clamps_.settled() ? EjectMove::Complete : EjectMove::Running;
        }
        return r == MoveResult::Running ? EjectMove::Running : EjectMove::Failed;
    }
    bool exitConfirmed() { return clamps_.exited() && !beam1() && !beam2() && !beam3(); }
    void stopEject() { stop(); Xaxis.VelMax(drivers_[0].velocityCountsPerSecond); }
    void finishEject() { Xaxis.VelMax(drivers_[0].velocityCountsPerSecond); }

    bool validateDrill(const DrillRequest &r) {
        if (!permitted() || r.tool < 1 || r.tool > 3 || !r.spindleRpm ||
            !validSpindleSpeed(r.tool, r.spindleRpm) || !r.feedUmPerSecond ||
            r.feedUmPerSecond > config_.tools[r.tool-1].maxFeedUmPerSecond) return false;
        if (driveAlarm(r.tool - 1)) return false;
        const RuntimeToolConfig &t = config_.tools[r.tool - 1];
        int32_t unused, start, stop, targetUm;
        uint32_t rate;
        const bool valid = holeTargetCounts(r.xUm, t.offsetXUm, unused) &&
               LinearUnits::countsToUm(unused, config_.countsPerMm[0], targetUm) &&
               clamps_.canDrillAt(targetUm) &&
               targetCounts(1, r.yUm, t.offsetYUm, unused) &&
               targetCounts(2, r.zStartUm, t.effectiveZUm(), start) &&
               targetCounts(2, r.zStopUm, t.effectiveZUm(), stop) && start != stop &&
               zFeedCounts(r.feedUmPerSecond, rate);

        return valid;
    }
    bool parkZ(uint32_t now) {
        if (!configured_ || supervisorFault()) return false;
        activeAxis_ = StartupAxis::Z;
        Zaxis.VelMax(drivers_[2].velocityCountsPerSecond);
        return move(StartupAxis::Z, parkCounts_, true, now);
    }
    bool startDrillMove(DrillAxis a, int32_t um, uint32_t feed, uint32_t now) {
        if (activeTool_ < 1 || activeTool_ > 3) return false;
        const size_t index = a == DrillAxis::X ? 0 : a == DrillAxis::Y ? 1 : 2;
        const RuntimeToolConfig &t = config_.tools[activeTool_ - 1];
        int32_t counts;
        if (a == DrillAxis::X) {
            if (!holeTargetCounts(um, t.offsetXUm, counts)) return false;
        } else if (!targetCounts(index, um, index == 1 ? t.offsetYUm : t.effectiveZUm(), counts)) return false;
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
        if (!clamps_.drillReady() || tool < 1 || tool > 3 || tool != activeTool_) return false;
        if (bank_.active() != SpindleBank::NoSpindle)
            return bank_.active() == size_t(tool - 1) && setRpm_ == rpm && !ccw_;
        return armSpindle(tool, rpm, false, now);
    }
private:
    friend class MachineControl;
    // Only reuse through a reposition if the required support mask remains
    // geometrically valid. A change in support must never bypass supervision.
    bool compatibleSpindle(const DrillRequest &r) const {
        if (!r.tool || r.tool > 3 || bank_.active() != size_t(r.tool - 1) ||
            ccw_ || setRpm_ != r.spindleRpm || !clamps_.drillReady()) return false;
        int32_t target, current;
        int32_t counts;
        return holeTargetCounts(r.xUm, config_.tools[r.tool-1].offsetXUm, counts)
            && LinearUnits::countsToUm(counts, config_.countsPerMm[0], target)
            && positionUm(0,current) && clamps_.canTraverse(int64_t(target)-current);
    }
    bool validSpindleSpeed(uint8_t tool, uint32_t rpm) const {
        if (!tool || tool > 3 || !rpm) return false;
        const auto &t = config_.tools[tool - 1];
        uint32_t current;
        return rpm >= t.minRpm && rpm <= t.fullScaleRpm && spindleCurrent(t, rpm, current) &&
               static_cast<uint64_t>(rpm) * (100 + t.rpmTolerancePercent) / 100 <= UINT32_MAX;
    }
    bool spindleCurrent(const RuntimeToolConfig &t, uint32_t rpm, uint32_t &current) const {
        if (t.speed.count) return t.speed.read(rpm, current) && current > 0;
        current = static_cast<uint64_t>(rpm) * config_.fullScaleCurrentUa / t.fullScaleRpm;
        return current > 0;
    }
    bool armSpindle(uint8_t tool, uint32_t rpm, bool ccw, uint32_t now) {
        const RuntimeToolConfig &t = config_.tools[tool - 1];
        if (!t.feedbackVerified || !validSpindleSpeed(tool, rpm)) return false;
        if (driveAlarm(tool - 1)) {
            supervisor_.raise(SupervisorFault::SpindleDrive);
            return false;
        }
        uint32_t current;
        if (!spindleCurrent(t,rpm,current)) return false;
        const uint32_t tolerance = static_cast<uint32_t>(static_cast<uint64_t>(rpm) * t.rpmTolerancePercent / 100);
        SpindleMonitorConfig monitor{rpm - tolerance, rpm + tolerance, t.spinupTimeoutMs,
                                    t.rpmDeviationMs, t.rpmFeedbackTimeoutMs};
        const bool retune = bank_.active() != SpindleBank::NoSpindle;
        if (retune) {
            if (bank_.active() != size_t(tool - 1) || ccw_ != ccw) return false;
            bank_.stop(); // replace the monitor without pulsing the drive enable
        }
        if (!bank_.start(tool - 1, monitor, now)) return false;
        rpmValid_[tool - 1] = false;
        ConnectorA9.InterruptEnable(false); ConnectorA11.InterruptEnable(false);
        lpmPulse1.reset(); lpmPulse3.reset();
        ConnectorA9.InterruptEnable(true); ConnectorA11.InterruptEnable(true);
        if (!retune) {
            digitalWrite(spindle1EnPin, LOW); digitalWrite(spindle2EnPin, LOW); digitalWrite(spindle3EnPin, LOW);
        }
        ccw_ = ccw;
        setRpm_ = rpm;
        digitalWrite(spindleDirPin, ccw ? HIGH : LOW);
        analogWrite(spindleSpeedPin, current, CURRENT, MICROAMPS);
        if (retune && !spindleEnablePending_) return true;
        spindleEnablePending_ = true;
        spindleArmStarted_ = now;
        return true;
    }
public:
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
        if (bank_.active() != SpindleBank::NoSpindle) {
            coastMs_ = config_.tools[bank_.active()].coastMs;
            stoppedAt_ = millis();
            coasting_ = true;
        }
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
        // ClampControl begins by writing all four in the same loop pass.
        clampCommandsKnown_ = true;
    }
    bool driveAlarm(size_t index) const {
        const int pins[] = {spindle1AlarmPin, spindle2AlarmPin, spindle3AlarmPin};
        if (index >= 3) return true;
        const AlarmLevel level = config_.tools[index].alarmLevel;
        if (level == AlarmLevel::FaultHigh) return digitalRead(pins[index]) == HIGH;
        if (level == AlarmLevel::FaultLow) return digitalRead(pins[index]) == LOW;
        return true;
    }
    PressureMonitor pressure_;
    bool pressureAboveCutoff() {
        return configured_ && pressure_.sample(millis(), analogRead(manifoldPressurePin, MILLIVOLTS),
            config_.minimumPressureMv, config_.pressure, config_.minimumMilliPsi);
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
        if (!inRange(config_, i, target)) return false;
        const double scale = config_.countsPerMm[i];
        if (!LinearUnits::umToCounts(static_cast<int32_t>(target), scale, counts)) return false;
        // A nearest step can put the commanded point just beyond a soft limit.
        const double steppedUm = static_cast<double>(counts) * LinearUnits::umPerMm / scale;
        return inRange(config_, i, steppedUm);
    }
    // Round a jog bound inward. A nearest-step absolute move to the
    // identical coordinate may legitimately fail targetCounts().
    bool jogTargetCounts(size_t i, bool positive, int32_t rate, int32_t &counts) const {
        if (!i) {
            // Bound the hardware command even if Ethernet or the loop stalls.
            // The normal 500 ms jog lease stops this move much earlier.
            const int64_t span = int64_t(rate) * config_.motionTimeoutMs / 1000;
            const int64_t end = int64_t(Xaxis.PositionRefCommanded()) + (positive ? span : -span);
            int32_t um;
            if (!span || span > INT32_MAX || end < INT32_MIN || end > INT32_MAX ||
                !LinearUnits::countsToUm(int32_t(end), config_.countsPerMm[0], um)) return false;
            counts = int32_t(end);
            return true;
        }
        const double scale = config_.countsPerMm[i];
        const int32_t bound = positive ? config_.maxPositionUm[i] : config_.minPositionUm[i];
        const double steps = bound * scale / LinearUnits::umPerMm;
        if (!LinearUnits::roundedInt32(positive ? floor(steps) : ceil(steps), counts)) return false;
        const double steppedUm = static_cast<double>(counts) * LinearUnits::umPerMm / scale;
        return inRange(config_, i, steppedUm);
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
    bool move(StartupAxis a, int32_t counts, bool absolute, uint32_t now, uint32_t cap = 0) {
        if (a != StartupAxis::X) {
            if (!task(a).start(counts, absolute, now, config_.motionTimeoutMs)) return false;
            if (a == StartupAxis::Z && absolute) previewZCounts_ = counts;
            return true;
        }
        if (!clamps_.tracking()) return false;
        const int32_t current = Xaxis.PositionRefCommanded();
        const int64_t end = absolute ? counts : static_cast<int64_t>(current) + counts;
        int32_t targetUm, rate;
        if (end < INT32_MIN || end > INT32_MAX ||
            !LinearUnits::countsToUm(static_cast<int32_t>(end), config_.countsPerMm[0], targetUm)) return false;
        const uint32_t limit = cap && cap < clamps_.speedLimit() ? cap : clamps_.speedLimit();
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
            if (got && static_cast<uint32_t>(micros() - capturedUs) / 1000 < config_.tools[active].rpmFeedbackTimeoutMs &&
                spindlePulseDurationToRpm(width, rpm)) recordRpm(active, rpm, now);
        } else if (active == 2) {
            ConnectorA11.InterruptEnable(false);
            bool got = lpmPulse3.takeDurationUs(width, capturedUs);
            ConnectorA11.InterruptEnable(true);
            if (got && static_cast<uint32_t>(micros() - capturedUs) / 1000 < config_.tools[active].rpmFeedbackTimeoutMs &&
                spindlePulseDurationToRpm(width, rpm)) recordRpm(active, rpm, now);
        }
    }
    void recordRpm(size_t index, uint32_t rpm, uint32_t now) {
        rpmReading_[index] = rpm; rpmSampleMs_[index] = now; rpmValid_[index] = true;
        bank_.sample(index, rpm, now);
    }
    AxisDriverUnits drivers_[3]{};
    int32_t previewZCounts_ = 0;
    int32_t parkCounts_ = 0;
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
    uint32_t coastMs_ = 0, setRpm_ = 0, stoppedAt_ = 0;
    bool ccw_ = false, coasting_ = false, networkMotion_ = false;
    Mast mast_;
    // Start once after boot or explicit fault acknowledgement. A failed
    // optical response is diagnostic only in this motion-locked image.
    LaserCheck optics_{LaserCheck::Timing::Startup};
    bool opticsStarted_=false, commissioningCarrier_[3]{};
    void serviceCommissioningOptics(uint32_t now) {
        beamsSampled_=false;
        if (supervisorFault()) {
            if (opticsStarted_ && !CcioMgr.LinkBroken()) {
                optics_.cancel(*this);
                for (unsigned i=0;i<3;++i) emitter(i,false);
            }
            opticsStarted_=false;
            return;
        }
        if (!opticsStarted_) opticsStarted_=optics_.start(now);
        if (optics_.running()) {
            optics_.tick(*this,now,true);
            if (!optics_.running())
                for (unsigned i=0;i<3;++i) emitter(i,true);
        } else beamsSampled_=inputsReady_;
    }
public:
    bool feedbackAvailable(unsigned i) const { return i<3 && commissioningCarrier_[i]; }
    bool opticsPassed() const { return opticsStarted_ && optics_.passed(); }
    const char *opticsResult() const { return opticsStarted_ ? optics_.result() : "pending"; }
    unsigned opticsChannel() const { return optics_.channel(); }
private:
    bool spindleEnablePending_ = false;
    MotionTask<MotorDriver> xMove_, yMove_, zMove_;
    SpindleMonitor spindles_[3];
    SpindleBank bank_;
    bool cuttingLimits_ = false;
    TorqueMonitor torque_[3];
    bool torqueValid_[3]{};
    float torqueReading_[3]{};
    bool clampCommandsKnown_ = false, beamsSampled_ = false;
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
    int32_t trailingToleranceUm_ = INT32_MAX, trailingErrorUm_ = 0;
    ReferencePass referencePass_;
    HomeEnd observedEnd_ = HomeEnd::Forward;
};
