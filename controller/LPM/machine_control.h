#pragma once
#include "api_request.h"
#include "runtime.h"
#include "config_transfer.h"

// Installed-machine review must bound the entire swept path of all three
// cutters, travel per press and reduced speed. No network permission bit.
struct TouchStep {
    int32_t positionUm[3];
    int64_t leadingUm, trailingUm;
    int32_t targetUm, speedUmPerSec;
    uint8_t axis, tool;
};
using TouchReview = bool (*)(const RuntimeConfig &, const TouchStep &);

// Controller-side job and interruption policy. No socket or client IDs here.
// Runtime owns hardware, tasks, physical configuration and the first-fault latch.
class MachineControl {
    using Cmd = V1::Command;
    enum class Stage { Coast, Park, Trailing, Running, AwaitRetry };
    ClearCoreRuntime &m;
    const RuntimeConfig &cfg;
    CalibrationReview review_;
    TouchReview reviewStep_;
    static_assert(CLAMP_COUNT == 8, "v1 expects eight valve channels followed by I/O-1");
    static constexpr uint32_t airLeaseMs = 3000;
    uint16_t airMask_ = 0;
    uint32_t airRenewed_ = 0;
    bool airReady() {
        return pneumaticBench && !m.supervisorFault() && !m.estopActive() &&
               !m.fault() && ccioBoardCount == 3 && CcioMgr.CcioCount() == 3 &&
               !CcioMgr.LinkBroken() && m.beamsSampled() && m.opticsPassed() && !m.darkMask();
    }
    void clearAir() {
        if (!airMask_) return;
        digitalWrite(airBurstPin, LOW);
        for (auto pin : clampPins) digitalWrite(pin, LOW);
        airMask_ = 0;
    }
    const char *testAir(const V1::Request &r, uint32_t now) {
        if (!pneumaticBench) return "NOT_CONFIGURED";
        if (r.channel > 9) return "OUT_OF_RANGE";
        // Reject a late renewal even when dispatch falls between supervisor ticks.
        if (airMask_ && now - airRenewed_ >= airLeaseMs) clearAir();
        if (r.outputOn) {
            if (transfer_.active()) return "BUSY";
            if (!airReady()) {
                clearAir();
                return "NOT_READY";
            }
            if (r.channel || airMask_) airRenewed_ = now;
        }
        if (!r.channel) {
            if (!r.outputOn) clearAir();
            return nullptr;
        }
        const unsigned i = r.channel - 1;
        digitalWrite(i == 8 ? airBurstPin : clampPins[i], r.outputOn ? HIGH : LOW);
        if (r.outputOn) airMask_ |= 1u << i;
        else airMask_ &= ~(1u << i);
        return nullptr;
    }
    bool cancelPending_ = false, ejectRequired_ = false;
    bool calibrationLoad_ = false;
    bool trailingChecked_ = false, checkBeforeHole_ = false;
    int32_t reviewErrorUm_ = 0;
    ConfigTransfer transfer_;
    ConfigImage active_{};
    Cmd op_ = Cmd::None;
    Stage stage_ = Stage::Running;
    DrillRequest hole_{};
    bool leading_ = false, paused_ = false, pendingPause_ = false, rejected_ = false;
    bool started_ = false, lostDuringJob_ = false;
    int32_t revision_ = 0, load_ = 0, lastLoad_ = 0, expected_ = 0, tolerance_ = 1000;
    uint32_t idleMs_ = 10000, idleAt_ = 0, began_ = 0, loadRequestedAt_ = 0, lease_ = 0;
    StartupAxis manual_ = StartupAxis::X;
    int32_t jogSpeed_ = 0;

    bool validateImage(ConfigImage &image) {
        auto &c = image.machine;
        if (!m.validNetworkTargets(c)) return false;
        for (unsigned i = 0; i < image.layoutCount; ++i) {
            c.clamps = image.layouts[i].clamps;
            const auto &g = c.clamps;
            const int32_t lastDrive = c.geometry.driveXUm[g.linealDirection > 0 ? 3 : 0];
            // Check both ends of the permitted length range before commissioning.
            const int32_t lengths[] = {minimumLinealUm(g.profile, g.minimumLengthUm), g.maximumLengthUm};
            for (int32_t length : lengths) {
                const int64_t span = int64_t(length) * g.linealDirection;
                if (!m.inside(c, 0, span + g.trailingAtBeam2Um) ||
                    !m.inside(c, 0, span + g.exitXUm)) return false;
            }
            if ((int64_t(g.exitXUm) - lastDrive) * g.linealDirection <= 0 ||
                (int64_t(g.exitXUm) - g.trailingAtBeam2Um) * g.linealDirection <= g.uncertaintyUm ||
                !m.validateOrInstall(c, true)) return false;
        }
        c.clamps = image.layouts[0].clamps;
        return true;
    }
    const char *commit() {
        if (!transfer_.complete()) return "CONFIG_INCOMPLETE";
        auto &image = transfer_.image();
        transfer_.abort();
        if (!validateImage(image)) return "INVALID_CONFIG";
        // Commissioning is local and specific to the entire proposed image.
        // Uncommissioned builds can exercise the transfer without enabling I/O.
        const bool approved = !mastCommissioning && review_ && review_(image);
        if (!approved && m.configured_) return "NOT_COMMISSIONED";
        auto &c = image.machine;
        if (approved) {
            c.verified = c.zClearanceVerified = true;
            c.spindleTestVerified = c.reverseSpindleVerified = image.enableSpindleTest;
            c.indicatorsVerified = image.enableIndicators;
            for (auto &tool : c.tools)
                tool.feedbackVerified = true;
            for (unsigned i = 0; i < image.layoutCount; ++i) {
                auto &g = image.layouts[i].clamps;
                g.verified = g.timedValvesVerified = g.energizedDownVerified = true;
                for (auto &rule : g.rules)
                    rule.verified = true;
            }
            c.clamps = image.layouts[0].clamps;
            if (!m.configure(c)) return "INVALID_CONFIG";
        }
        active_ = image;
        revision_ = image.revision;
        tolerance_ = image.toleranceUm;
        idleMs_ = image.idleMs;
        started_ = m.homed_ = false;
        return nullptr;
    }
    const char *configuration(const V1::Request &r, uint32_t now) {
        if (r.command == Cmd::ConfigAbort) {
            if (!transfer_.matches(r.revision)) return "NO_TRANSFER";
            transfer_.abort();
            return nullptr;
        }
        if (m.supervisorFault() || m.estopActive() || m.fault() || CcioMgr.LinkBroken()) return "FAULT";
        if (op_ != Cmd::None || m.recovering() || load_ || toolNumber() || coasting(now) ||
            m.clamps_.tracking() || m.mast_.busy())
            return "BUSY";
        if (m.beam1() || m.beam2() || m.beam3()) return "LOADED";
        if (r.command == Cmd::ConfigBegin) {
            if (transfer_.active()) return "BUSY";
            if (r.revision <= revision_) return "STALE_REVISION";
            return transfer_.begin(r, now);
        }
        if (!transfer_.matches(r.revision)) return "NO_TRANSFER";
        if (r.command == Cmd::ConfigSet) return transfer_.set(r, now);
        return commit();
    }
    void clearLoad() {
        load_ = expected_ = 0;
        cancelPending_ = ejectRequired_ = false;
        calibrationLoad_ = false;
        trailingChecked_ = checkBeforeHole_ = false;
        reviewErrorUm_ = 0;
        rejected_ = paused_ = pendingPause_ = lostDuringJob_ = false;
    }
    void finish() {
        op_ = Cmd::None;
        m.networkMotion_ = false;
    }
    void trip(SupervisorFault f) {
        m.supervisor_.raise(f);
        clearLoad();
        finish();
    }
    void stopManual() {
        m.task(manual_).cancel();
        if (op_ == Cmd::Jog && toolNumber()) m.stopSpindle();
        m.axis(manual_).VelMax(m.drivers_[size_t(manual_)].velocityCountsPerSecond);
        finish();
    }
    bool coasting(uint32_t now) {
        // stopSpindle may sample millis() just after this loop's timestamp.
        if (m.coasting_ && now - m.stoppedAt_ < 0x80000000UL && now - m.stoppedAt_ >= m.coastMs_)
            m.coasting_ = false;
        return m.coasting_;
    }
    void begin(Cmd cmd, uint32_t now, Stage stage = Stage::Running) {
        began_ = now;
        if (cmd == Cmd::Load) loadRequestedAt_ = now;
        op_ = cmd;
        stage_ = stage;
        m.networkMotion_ = true;
    }
    const char *touchStep(const V1::Request &r, uint32_t now) {
        if (!load_ || !m.linealReferenceValid()) return "NO_LOAD";
        if (load_ != r.loadId) return "WRONG_LOAD";
        if (expected_ || rejected_) return "JOB_CHANGED";
        if (cfg.clamps.upperCut.milliDegreesFromSquare || cfg.clamps.lowerCut.milliDegreesFromSquare)
            return "UNSUPPORTED_CUT";
        if (!reviewStep_ || !cfg.maxJogUmPerSecond[r.axis]) return "NOT_CONFIGURED";
        if (!m.permitted() || CcioMgr.LinkBroken() || !m.clamps_.drillReady()) return "CAUSE_ACTIVE";
        TouchStep step{};
        step.tool = r.hole.tool;
        step.axis = r.axis;
        step.speedUmPerSec = r.speed;
        if (r.speed <= 0 || uint32_t(r.speed) > cfg.maxJogUmPerSecond[r.axis]) return "OUT_OF_RANGE";
        if (!m.linealEndsUm(step.leadingUm, step.trailingUm)) return "NO_LOAD";
        for (unsigned i = 0; i < 3; ++i) {
            const auto axis = static_cast<StartupAxis>(i);
            if (!m.axis(axis).StepsComplete() || !m.ready(axis) || !m.positionUm(i, step.positionUm[i]))
                return "BUSY";
            if (m.driveAlarm(i)) return "FAULT";
        }
        const auto a = static_cast<StartupAxis>(r.axis);
        int32_t counts, rate;
        if (!m.targetCounts(r.axis, step.positionUm[r.axis], r.target, counts) ||
            counts == m.axis(a).PositionRefCommanded() ||
            !LinearUnits::countsToUm(counts, cfg.countsPerMm[r.axis], step.targetUm) ||
            !m.drivers_[r.axis].velocity(r.speed, rate)) return "OUT_OF_RANGE";
        if (!reviewStep_(cfg, step)) return "OUT_OF_RANGE";
        if (a == StartupAxis::X) {
            if (!m.clamps_.canTraverse(int64_t(step.targetUm) - step.positionUm[0])) return "CAUSE_ACTIVE";
        } else m.axis(a).VelMax(rate);
        if (!m.move(a, counts, true, now, uint32_t(r.speed))) {
            trip(SupervisorFault::Operation);
            return "FAULT";
        }
        calibrationLoad_ = true;
        manual_ = a;
        begin(Cmd::Move, now);
        return nullptr;
    }
    const char *manual(const V1::Request &r, uint32_t now) {
        const bool jog = r.command == Cmd::Jog;
        const StartupAxis axis = static_cast<StartupAxis>(r.axis);
        const size_t i = r.axis;
        if (load_) return "LOADED";
        if (op_ == Cmd::Jog) {
            if (axis != manual_ || r.speed != jogSpeed_) return "BUSY";
            lease_ = now;
            return nullptr;
        }
        if (m.beam1() || m.beam2() || m.beam3()) return "LOADED";
        const int64_t speed = r.speed < 0 ? -int64_t(r.speed) : r.speed;
        if ((jog && speed > cfg.maxJogUmPerSecond[i]) || speed > cfg.axisMaxVelocityUmPerSecond[i])
            return "OUT_OF_RANGE";
        int32_t pos, counts, rate;
        if (!m.positionUm(i, pos)) return "NOT_HOMED";
        if (!m.drivers_[i].velocity(speed ? int32_t(speed) : int32_t(cfg.axisMaxVelocityUmPerSecond[i]),
                                     rate)) return "OUT_OF_RANGE";
        if (jog) {
            if (!m.jogTargetCounts(i, r.speed > 0, rate, counts)) return "OUT_OF_RANGE";
            const int32_t current = m.axis(axis).PositionRefCommanded();
            if (r.speed > 0 ? counts <= current : counts >= current) return "OUT_OF_RANGE";
        } else {
            const int64_t goal = int64_t(r.target) + (r.relative ? pos : 0);
            if (goal < INT32_MIN || goal > INT32_MAX ||
                !m.targetCounts(i, int32_t(goal), 0, counts)) return "OUT_OF_RANGE";
        }
        m.axis(axis).VelMax(rate);
        if (!m.task(axis).start(counts, true, now, cfg.motionTimeoutMs)) {
            m.axis(axis).VelMax(m.drivers_[i].velocityCountsPerSecond);
            return "BUSY";
        }
        manual_ = axis;
        lease_ = now;
        jogSpeed_ = r.speed;
        begin(r.command, now);
        return nullptr;
    }
    const char *spindle(const V1::Request &r, uint32_t now) {
        const unsigned tool = r.hole.tool;
        const uint32_t rpm = r.hole.spindleRpm;
        if (load_) return "LOADED";
        if (toolNumber() && (tool != toolNumber() || (rpm && r.ccw != m.ccw_))) return "SPINDLE_ACTIVE";
        if (!rpm) {
            m.stopSpindle();
            return nullptr;
        }
        if (!cfg.spindleTestVerified ||
            (r.ccw && (!cfg.reverseSpindleVerified || !cfg.tools[tool - 1].reverseAllowed)))
            return "NOT_CONFIGURED";
        if (m.beam1() || m.beam2() || m.beam3()) return "LOADED";
        if (!m.validSpindleSpeed(tool, rpm)) return "OUT_OF_RANGE";
        // A jog stop may have been requested while the axes are still settling.
        for (StartupAxis axis : {StartupAxis::X, StartupAxis::Y, StartupAxis::Z})
            if (!m.axis(axis).StepsComplete() || !m.ready(axis)) return "BUSY";
        if (m.driveAlarm(tool - 1)) return "FAULT";
        if (!toolNumber() || rpm != m.setRpm_) {
            m.activeTool_ = tool;
            if (!m.armSpindle(tool, rpm, r.ccw, now)) {
                trip(SupervisorFault::SpindleDrive);
                return "FAULT";
            }
        }
        idleAt_ = now;
        return nullptr;
    }
    const char *indicate(const V1::Request &r) {
        if (!m.inputsReady_ || CcioMgr.LinkBroken()) return "FAULT";
        if (mastCommissioning) {
            if (m.supervisorFault() || m.estopActive()) return "FAULT";
            if (physicalRevision() && !active_.enableIndicators) return "NOT_CONFIGURED";
        } else if (!m.configured_ || !cfg.indicatorsVerified) return "NOT_CONFIGURED";
        if (r.onMs) {
            if (r.channel == Mast::Red && m.supervisorFault()) return "FAULT";
            m.mast_.start(r.channel, r.onMs, r.offMs, r.pulseCount);
        } else if (r.stopPulse) {
            m.mast_.steady(r.channel, false);
        } else {
            for (unsigned i = 0; i < 3; ++i)
                if (r.changed & (1u << i)) m.mast_.steady(i, r.lamps & (1u << i));
            if (r.beep) m.mast_.start(Mast::Buzzer, uint16_t(r.beep), 1, 1);
        }
        return nullptr;
    }
    const char *drill(const V1::Request &r, uint32_t now) {
        if (rejected_) return "LENGTH_MISMATCH";
        const ClampConfig &c = cfg.clamps;
        if (r.expected < minimumLinealUm(c.profile, c.minimumLengthUm) || r.expected > c.maximumLengthUm)
            return "OUT_OF_RANGE";
        if (expected_ && expected_ != r.expected) return "JOB_CHANGED";
        int32_t length;
        if (!m.linealReferenceValid() || !m.measuredLengthUm(length)) return "NO_LOAD";
        if (m.driveAlarm(r.hole.tool - 1)) return "FAULT";
        if (!m.validateDrill(r.hole)) return "OUT_OF_RANGE";
        const int64_t difference = int64_t(length) - r.expected;
        if (difference > tolerance_ || difference < -tolerance_) {
            rejected_ = true;
            m.stopSpindle();
            return "LENGTH_MISMATCH";
        }
        checkBeforeHole_ = !trailingChecked_ && 2LL * r.hole.xUm > length;
        if (toolNumber() && (checkBeforeHole_ || !m.compatibleSpindle(r.hole))) m.stopSpindle();
        expected_ = r.expected;
        hole_ = r.hole;
        begin(Cmd::Drill, now, Stage::Coast);
        return nullptr;
    }
    // Any stock reposition independent of drilling must start with Z parked.
    bool startStock(uint32_t now) {
        if (op_ == Cmd::Eject) return m.requestEject(now);
        if (op_ == Cmd::Load) return m.requestHome(HomeEnd::Forward, now);
        if (op_ == Cmd::Drill || !leading_) return m.requestHome(HomeEnd::Reverse, now, tolerance_);
        int32_t target, counts;
        if (!m.clamps_.holeMotorTargetUm(0, cfg.clamps.leadingAtBeam3Um, target) ||
            !m.targetCounts(0, target, cfg.home.backoffUm, counts))
            return false;
        const int32_t backoff = int32_t(int64_t(target) + cfg.home.backoffUm);
        m.sweep_.reset();
        m.observedEnd_ = HomeEnd::Forward;
        m.linealReferenceValid_ = false;
        LinealHomeConfig h = cfg.home;
        return resolveForward(cfg.geometry, cfg.clamps, m.drivers_[0], h) &&
               m.home_.refindLeading(h, backoff, now);
    }
    void advance(uint32_t now) {
        if (stage_ == Stage::Coast) {
            if (coasting(now)) return;
            if (op_ == Cmd::Drill && !checkBeforeHole_) {
                if (!m.requestDrill(hole_, now, true)) return trip(SupervisorFault::Operation);
                stage_ = Stage::Running;
            } else {
                if (!m.parkZ(now))
                    return trip(SupervisorFault::Operation);
                stage_ = Stage::Park;
            }
            return;
        }
        if (stage_ == Stage::Park) {
            const MoveResult s = m.zMove_.tick(now);
            if (s == MoveResult::Running) return;
            if (s != MoveResult::Complete || !startStock(now)) return trip(SupervisorFault::Operation);
            stage_ = op_ == Cmd::Drill ? Stage::Trailing : Stage::Running;
            return;
        }
        if (stage_ == Stage::Trailing || (op_ == Cmd::Find && !leading_)) {
            if (m.homeStatus() != HomeResult::Complete) return;
            if (!m.linealReferenceValid()) return trip(SupervisorFault::Clamp);
            if (m.trailingErrorUm_) {
                reviewErrorUm_ = m.trailingErrorUm_;
                paused_ = ejectRequired_ = true;
                pendingPause_ = cancelPending_ = false;
                m.stopSpindle();
                finish();
                return;
            }
            trailingChecked_ = true;
            if (stage_ == Stage::Trailing) {
                checkBeforeHole_ = false;
                stage_ = Stage::Coast; // requestDrill validates the corrected target again
                return;
            }
        }
        // Eject clears load state, including the pending flag.
        const bool pauseAfter = pendingPause_;
        switch (op_) {
        case Cmd::Startup:
            if (m.startupStatus() != StartupResult::Complete) return;
            started_ = true;
            break;
        case Cmd::Load:
        case Cmd::Find: {
            if (m.homeStatus() != HomeResult::Complete) return;
            int32_t length;
            if (!m.linealReferenceValid() || !m.measuredLengthUm(length)) return trip(SupervisorFault::Clamp);
            if (op_ == Cmd::Load) {
                load_ = ++lastLoad_;
                const int64_t error = int64_t(length) - expected_;
                rejected_ = expected_ && (error > tolerance_ || error < -tolerance_);
            }
            if (op_ == Cmd::Load || leading_) trailingChecked_ = false;
            break;
        }
        case Cmd::Drill:
            if (m.drillStatus() != DrillResult::Complete) return;
            idleAt_ = now;
            break;
        case Cmd::Eject:
            if (m.ejectStatus() != EjectResult::Complete) return;
            clearLoad();
            break;
        case Cmd::Move:
        case Cmd::Jog: {
            if (calibrationLoad_) {
                if (!m.linealReferenceValid() || !m.clamps_.drillReady()) return trip(SupervisorFault::Clamp);
                if (m.pendingX_ != ClearCoreRuntime::PendingX::None) return;
            } else if (m.beam1() || m.beam2() || m.beam3()) return trip(SupervisorFault::Interrupted);
            const MoveResult s = m.task(manual_).tick(now);
            if (s == MoveResult::Running) return;
            if (s != MoveResult::Complete) return trip(SupervisorFault::Timeout);
            if (calibrationLoad_ && manual_ == StartupAxis::X) m.clamps_.stopped();
            stopManual();
            break;
        }
        default:
            return;
        }
        if (cancelPending_) {
            // The accepted hole has returned to its start Z under normal supervision.
            cancelPending_ = false;
            ejectRequired_ = true;
        }
        if (pauseAfter || ejectRequired_) {
            pendingPause_ = false;
            paused_ = true;
            m.stopSpindle();
        }
        if (op_ != Cmd::None) finish();
    }

public:
    explicit MachineControl(ClearCoreRuntime &runtime, CalibrationReview review = nullptr,
                            TouchReview step = nullptr)
        : m(runtime), cfg(runtime.config_), review_(review), reviewStep_(step) {}
    int32_t physicalRevision() const { return active_.revision; }
    bool supportsTouchOff() const { return reviewStep_ != nullptr; }
    bool commissioned() const { return m.configured_; }
    bool pressurePsi(double &psi) const {
        return m.configured_ && m.pressure_.display(psi);
    }
    ClearCoreRuntime &runtime() { return m; }
    Cmd operation() const { return op_; }
    bool paused() const { return paused_; }
    bool awaitingRetry() const { return op_ == Cmd::Load && stage_ == Stage::AwaitRetry; }
    bool cancelPending() const { return cancelPending_; }
    bool ejectRequired() const { return ejectRequired_; }
    bool pausePending() const { return pendingPause_; }
    int32_t reviewErrorUm() const { return reviewErrorUm_; }
    bool rejected() const { return rejected_; }
    const ConfigImage::Layout *profileDimensions(LinealProfile profile) const {
        for (unsigned i = 0; i < active_.layoutCount; ++i)
            if (active_.layouts[i].clamps.profile == profile) return &active_.layouts[i];
        return nullptr;
    }
    int32_t revision() const { return revision_; }
    int32_t load() const { return load_; }
    bool homed() const { return started_ && m.homed_ && m.axesEnabled_; }
    bool indicator(Mast::Channel channel) const {
        if (!mastCommissioning && channel == Mast::Buzzer && (!m.configured_ || !cfg.indicatorsVerified)) return false;
        return m.mast_.level(channel);
    }
    unsigned toolNumber() const {
        return m.bank_.active() == SpindleBank::NoSpindle ? 0 : unsigned(m.bank_.active() + 1);
    }
    bool ccw() const { return m.ccw_; }
    bool leadingTip(int64_t &value) const {
        if (!m.clamps_.tracking()) return false;
        value = m.clamps_.leadingUm();
        return true;
    }
    struct Preview {
        int64_t xRate = 0, xTarget = 0;
        int32_t zRate = 0, zTarget = 0;
        bool hasTarget = false;
    };
    Preview preview() const {
        Preview p;
        if (!homed() || m.supervisorFault() || m.estopActive() || paused_ || m.recovering() ||
            op_ == Cmd::None || op_ == Cmd::Startup || op_ == Cmd::Jog || op_ == Cmd::Move)
            return p;
        // Read actual step-generator commands, never the configured velocity ceiling.
        int32_t rate;
        if (m.clamps_.tracking() && m.clamps_.moving() &&
            m.pendingX_ == ClearCoreRuntime::PendingX::None && !Xaxis.StepsComplete() &&
            LinearUnits::countsToUm(Xaxis.VelocityRefCommanded(), cfg.countsPerMm[0], rate) && rate) {
            p.xRate = int64_t(rate) * cfg.clamps.linealDirection;
            p.hasTarget = op_ != Cmd::Load && op_ != Cmd::Find && m.clamps_.targetLeadingUm(p.xTarget);
            if (p.hasTarget && (p.xRate > 0 ? p.xTarget <= m.clamps_.leadingUm()
                                             : p.xTarget >= m.clamps_.leadingUm())) p = Preview{};
        }
        int32_t z, target;
        if (m.zMove_.result() == MoveResult::Running && !Zaxis.StepsComplete() &&
            LinearUnits::countsToUm(Zaxis.VelocityRefCommanded(), cfg.countsPerMm[2], rate) && rate &&
            LinearUnits::countsToUm(m.previewZCounts_, cfg.countsPerMm[2], target) &&
            m.positionUm(2, z) && (rate > 0 ? z < target : z > target)) {
            p.zRate = rate;
            p.zTarget = target;
        }
        return p;
    }
    bool moving(unsigned axis) const {
        return !m.axis(static_cast<StartupAxis>(axis)).StepsComplete() ||
               (axis == 0 && m.clamps_.moving() && m.pendingX_ == ClearCoreRuntime::PendingX::None);
    }
    const char *phase() const {
        if (awaitingRetry()) return "awaitStock";
        if (stage_ == Stage::Trailing) return "reference";
        if (stage_ == Stage::Park) return "park";
        if (stage_ == Stage::Coast) return "clear";
        switch (op_) {
        case Cmd::Startup:
            return "homing";
        case Cmd::Find:
            return "reference";
        case Cmd::Load:
            return m.home_.phaseName();
        case Cmd::Drill:
            return m.drill_.phaseName();
        case Cmd::Eject:
            return "eject";
        case Cmd::Move:
            return "move";
        case Cmd::Jog:
            return "jog";
        default:
            return nullptr;
        }
    }
    bool airAvailable() { return airReady() && !transfer_.active(); }
    uint16_t airMask() const { return airMask_; }
    void tick(uint32_t now) {
        if (airMask_ && (now - airRenewed_ >= airLeaseMs || !airReady())) clearAir();
        transfer_.tick(now);
        if (m.supervisorFault() || m.beam1() || m.beam2() || m.beam3()) transfer_.abort();
        coasting(now);
        if (m.supervisorFault()) {
            if (op_ == Cmd::Move || op_ == Cmd::Jog) stopManual();
            clearLoad();
            finish();
            return;
        }
        if (awaitingRetry()) return;
        if (op_ == Cmd::Jog && (now - lease_ >= 500 || (toolNumber() && now - idleAt_ >= idleMs_)))
            return stopManual();
        // The empty-feed wait has its own deadline. Restart the normal
        // operation budget when beam 1 acquires stock.
        if (op_ == Cmd::Load && !m.clamps_.tracking() && now - loadRequestedAt_ >= cfg.loadingTimeoutMs) {
            // Never turn a stalled park, a missed edge or a measured-stock fault into a retry.
            if (stage_ != Stage::Running ||
                (!m.home_.awaitingStock() && m.homeStatus() != HomeResult::StockTimeout) ||
                m.beam1() || m.beam2() || m.beam3())
                return trip(SupervisorFault::Timeout);
            m.home_.cancel(); // stops X and discards any pending velocity command
            m.clamps_.invalidate();
            paused_ = true;
            pendingPause_ = false;
            stage_ = Stage::AwaitRetry;
            return;
        }
        if (op_ == Cmd::Load && m.home_.awaitingStock()) began_ = now;
        if (op_ != Cmd::None && now - began_ >= cfg.motionTimeoutMs) return trip(SupervisorFault::Timeout);
        if (op_ == Cmd::None && toolNumber()) {
            if (!load_ && (m.beam1() || m.beam2() || m.beam3())) return trip(SupervisorFault::Interrupted);
            if (now - idleAt_ >= idleMs_)
                m.stopSpindle();
            else if (m.spindleEnablePending_ && m.spindleStatus(now) == DrillMoveStatus::Failed)
                trip(SupervisorFault::SpindleDrive);
        }
        if (op_ != Cmd::None) advance(now);
    }
    void disconnect() {
        clearAir();
        if (mastCommissioning) m.clearMast();
        transfer_.abort();
        // A stopped, empty load has no physical stock or cross-session request ID.
        // Keep the hold, discard the retry and require a fresh load on reconnect.
        if (awaitingRetry()) finish();
        lostDuringJob_ = load_ != 0;
        if (op_ == Cmd::Drill) {
            pendingPause_ = true;
            return;
        }
        if (op_ == Cmd::Jog) stopManual();
        if (op_ != Cmd::None || m.recovering()) return trip(SupervisorFault::LinkLost);
        m.stopSpindle();
        paused_ = paused_ || load_ != 0;
    }
    // Returns a v1 rejection reason, or null if applied or started.
    const char *apply(const V1::Request &r, uint32_t now) {
        const Cmd c = r.command;
        if (c == Cmd::ConfigStatus) return nullptr;
        if (c == Cmd::PneumaticTest) return testAir(r, now);
        if (airMask_) return "BUSY";
        if (c >= Cmd::ConfigBegin && c <= Cmd::ConfigAbort) {
            if (mastCommissioning && !m.beamsSampled() && c != Cmd::ConfigAbort) return "BUSY";
            return configuration(r, now);
        }
        if (mastCommissioning && c != Cmd::Indicator && c != Cmd::Acknowledge)
            return "NOT_COMMISSIONED";
        if (transfer_.active()) return "BUSY";
        if (c == Cmd::Indicator) return indicate(r);
        if (c == Cmd::Acknowledge) {
            if (!m.supervisorFault()) return "NO_FAULT";
            return m.acknowledge() ? nullptr : "CAUSE_ACTIVE";
        }
        if (m.supervisorFault() || m.estopActive() || m.fault()) return "FAULT";
        if (m.recovering()) return "BUSY";
        if (awaitingRetry()) {
            if (c == Cmd::Cancel) {
                finish();
                clearLoad();
                return nullptr;
            }
            if (c == Cmd::Pause) return nullptr;
            if (c != Cmd::Resume) return "PAUSED";
            if (!homed() || !m.permitted() || CcioMgr.LinkBroken() || !m.pressureAboveCutoff() ||
                m.beam1() || m.beam2() || m.beam3() || toolNumber() || coasting(now))
                return "CAUSE_ACTIVE";
            for (StartupAxis a : {StartupAxis::X, StartupAxis::Y, StartupAxis::Z})
                if (!m.axis(a).StepsComplete() || !m.ready(a)) return "BUSY";
            if (!m.requestHome(HomeEnd::Forward, now)) return "CAUSE_ACTIVE";
            paused_ = false;
            begin(Cmd::Load, now);
            return nullptr;
        }
        if (cancelPending_) return "BUSY";
        if (ejectRequired_ && op_ == Cmd::None && c != Cmd::Eject) return "EJECT_REQUIRED";
        if (c == Cmd::Pause) {
            if (pendingPause_) return "BUSY";
            if (op_ != Cmd::None && op_ != Cmd::Jog) {
                pendingPause_ = true;
                return nullptr;
            }
            if (!homed()) return "NOT_HOMED";
            if (op_ == Cmd::Jog) stopManual();
            m.stopSpindle();
            paused_ = true;
            return nullptr;
        }
        if (c == Cmd::Cancel) {
            if (op_ == Cmd::Drill) {
                cancelPending_ = true;
                return nullptr;
            }
            if (op_ == Cmd::None && !paused_ && !load_ && !toolNumber()) return "NOT_ACTIVE";
            // A disconnected, paused job still needs explicit Resume or Eject.
            if (op_ == Cmd::None && lostDuringJob_) return "PAUSED";
            if (op_ == Cmd::None && load_) {
                m.stopSpindle();
                ejectRequired_ = paused_ = true;
                return nullptr;
            }
            if (op_ == Cmd::Jog || (op_ == Cmd::Move && !calibrationLoad_))
                stopManual();
            else if (op_ != Cmd::None)
                trip(SupervisorFault::Interrupted);
            m.stopSpindle();
            pendingPause_ = paused_ = false;
            return nullptr;
        }
        if (c == Cmd::JogStop) {
            if (op_ == Cmd::Jog) stopManual();
            return op_ == Cmd::None ? nullptr : "BUSY";
        }
        if (op_ == Cmd::Jog && c == Cmd::Spindle && !r.hole.spindleRpm && toolNumber() == r.hole.tool) {
            stopManual();
            return nullptr;
        }
        if (op_ != Cmd::None && !(op_ == Cmd::Jog && c == Cmd::Jog)) return "BUSY";
        if (paused_ && c != Cmd::Resume && c != Cmd::Eject) return "PAUSED";
        if (c == Cmd::Configure) {
            if (load_ || toolNumber() || m.clamps_.tracking() || m.mast_.busy()) return "BUSY";
            if (r.revision <= revision_) return "STALE_REVISION";
            m.homed_ = false;
            revision_ = r.revision;
            tolerance_ = r.tolerance;
            idleMs_ = r.idleMs;
            started_ = false;
            return nullptr;
        }
        if (!revision_ || !m.configured_) return "NOT_CONFIGURED";
        if (c == Cmd::Startup) {
            if (load_ || toolNumber() || coasting(now)) return "BUSY";
            if (!m.pressureAboveCutoff()) return "LOW_PRESSURE";
            if (m.beam1() || m.beam2() || m.beam3()) return "LOADED";
            if (!m.requestStartup(now)) return "FAULT";
            started_ = false;
            begin(c, now);
            return nullptr;
        }
        if (!homed()) return "NOT_HOMED";
        if (c == Cmd::Resume) {
            if (!paused_) return "NOT_PAUSED";
            if (rejected_) return "LENGTH_MISMATCH";
            if (!m.pressureAboveCutoff() || (load_ && (!m.linealReferenceValid() || !m.supported())))
                return "CAUSE_ACTIVE";
            paused_ = lostDuringJob_ = false;
            return nullptr;
        }
        if (c == Cmd::Eject || c == Cmd::Drill) {
            if (!load_) return "NO_LOAD";
            if (load_ != r.loadId) return "WRONG_LOAD";
        }
        if (!m.pressureAboveCutoff()) return "LOW_PRESSURE";
        if (c == Cmd::Eject) {
            if (!m.clampManagerPermitsEject()) return "NO_LOAD";
            m.stopSpindle();
            paused_ = false;
            begin(c, now, Stage::Coast);
            return nullptr;
        }
        if (calibrationLoad_ && (c == Cmd::Drill || c == Cmd::Find)) return "JOB_CHANGED";
        if (c == Cmd::Drill) return drill(r, now);
        if (c == Cmd::Spindle && !r.hole.spindleRpm) return spindle(r, now);
        if (c == Cmd::Find && load_) {
            m.stopSpindle();
            leading_ = r.leading;
            begin(c, now, Stage::Coast);
            return nullptr;
        }
        if (coasting(now)) return "SPINDLE_ACTIVE";
        if (c == Cmd::Spindle) return spindle(r, now);
        // A test hold may accompany an already enabled, at-speed standalone
        // spindle. Never arm or retune a spindle from a jog request.
        if (c == Cmd::Jog && r.spindleTest) {
            if (!cfg.spindleTestVerified) return "NOT_CONFIGURED";
            if (load_) return "LOADED";
            if (!toolNumber() || m.spindleEnablePending_ || now - idleAt_ >= idleMs_ ||
                m.bank_.tick(now) != SpindleMonitorState::Ready) return "BUSY";
            uint32_t rpm;
            if (!m.spindleRpm(toolNumber() - 1, now, rpm)) return "BUSY";
            const uint32_t delta = rpm > m.setRpm_ ? rpm - m.setRpm_ : m.setRpm_ - rpm;
            if (uint64_t(delta) * 100 > uint64_t(m.setRpm_) * cfg.tools[toolNumber() - 1].rpmTolerancePercent)
                return "BUSY";
            return manual(r, now);
        }
        if (toolNumber()) return "SPINDLE_ACTIVE";
        if (c == Cmd::Move && r.loadId) return touchStep(r, now);
        if (c == Cmd::Move || c == Cmd::Jog) return manual(r, now);
        if (c == Cmd::Load) {
            if (load_) return "LOADED";
            if (lastLoad_ == INT32_MAX) return "STOCK_LIMIT";
            if (active_.revision) {
                const ClampConfig *match = nullptr;
                bool hasProfile = false;
                for (unsigned i = 0; i < active_.layoutCount; ++i) {
                    const auto &layout = active_.layouts[i].clamps;
                    if (layout.profile != r.profile) continue;
                    hasProfile = true;
                    const bool right = layout.linealDirection > 0;
                    if (r.angleLead == (right ? layout.upperCut : layout.lowerCut).milliDegreesFromSquare &&
                        r.angleTail == (right ? layout.lowerCut : layout.upperCut).milliDegreesFromSquare) {
                        m.config_.stockHeightUm = active_.layouts[i].overallHeightUm;
                        match = &layout;
                        break;
                    }
                }
                if (!match)
                    return hasProfile || minimumLinealUm(r.profile) ? "UNSUPPORTED_CUT" : "MISSING_MINIMUM";
                m.config_.clamps = *match;
            }
            const ClampConfig &g = cfg.clamps;
            if (g.lengthUm) return "NOT_CONFIGURED";
            if (g.profile != r.profile)
                return minimumLinealUm(r.profile) ? "UNSUPPORTED_CUT" : "MISSING_MINIMUM";
            const bool right = g.linealDirection > 0;
            if (r.angleLead != (right ? g.upperCut : g.lowerCut).milliDegreesFromSquare ||
                r.angleTail != (right ? g.lowerCut : g.upperCut).milliDegreesFromSquare)
                return "UNSUPPORTED_CUT";
            if (m.beam1() || m.beam2() || m.beam3()) return "LOADED";
            if (r.expected && (r.expected < minimumLinealUm(g.profile, g.minimumLengthUm) ||
                               r.expected > g.maximumLengthUm)) return "OUT_OF_RANGE";
            // Bind the job without treating a barcode as verified stock coverage.
            expected_ = r.expected;
        } else if (c == Cmd::Find) return "NO_LOAD";
        else
            return "UNKNOWN_COMMAND";
        begin(c, now, Stage::Coast);
        return nullptr;
    }
};
