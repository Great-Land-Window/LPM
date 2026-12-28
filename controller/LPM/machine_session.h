#pragma once
#include "firmware_version.h"
#include "machine_control.h"

// The transport may stop draining at any time. Ownership of active work
// stays with the controller, while request IDs belong only to a connection.
class MachineSession {
    using Cmd = V1::Command;
    MachineControl control;
    ClearCoreRuntime &m;
    char input[512]{}, output[4096]{};
    size_t used = 0, head = 0, end = 0;
    bool online = false, failed = false;
    int32_t lastId = 0, activeId = 0, pauseId = 0, cancelId = 0;
    uint32_t lastStatus = 0, queued = 0;
    // Read cached input and output states only. No pin writes or extra bus transactions.
    struct IoState {
        int clamps = -1, beams = -1;
        bool differs(const IoState &other) const {
            return clamps != other.clamps || beams != other.beams;
        }
    } lastIo;
    uint32_t lastIoAt = 0;
    MachineControl::Preview lastMotion;
    bool lastCancel = false, lastEjectRequired = false, lastRecovering = false;
    bool changesDue(uint32_t elapsed) {
        if (lastRecovering != m.recovering()) return true;
        if (lastCancel != control.cancelPending() || lastEjectRequired != control.ejectRequired()) return true;
        if (elapsed < 20) return false;
        if (sampleIo().differs(lastIo)) return true;
        const auto p = control.preview();
        const auto &q = lastMotion;
        if (bool(p.xRate) != bool(q.xRate) || bool(p.zRate) != bool(q.zRate) ||
            p.hasTarget != q.hasTarget || p.xTarget != q.xTarget || p.zTarget != q.zTarget ||
            (p.xRate < 0) != (q.xRate < 0) || (p.zRate < 0) != (q.zRate < 0)) return true;
        return elapsed >= 100 && (p.xRate != q.xRate || p.zRate != q.zRate);
    }
    IoState sampleIo() {
        IoState io;
        if (m.supervisorFault() || m.estopActive()) return io;
        if (m.clampCommandsKnown()) io.clamps = m.commandedClamps();
        if (m.beamsSampled() && m.startupStatus() != StartupResult::Running)
            io.beams = int(m.darkMask());
        return io;
    }
    static void levels(JsonArray out, int mask, unsigned count) {
        for (unsigned i = 0; i < count; ++i) {
            if (mask < 0) out.add(nullptr);
            else out.add(bool(mask & (1u << i)));
        }
    }
    SupervisorFault reported = SupervisorFault::None;
    static const char *faultName(SupervisorFault f) {
        switch (f) {
        case SupervisorFault::None:
            return nullptr;
        case SupervisorFault::EStop:
            return "ESTOP";
        case SupervisorFault::Pressure:
            return "LOW_PRESSURE";
        case SupervisorFault::LinealTooShort:
            return "STOCK_LIMIT";
        case SupervisorFault::LinkLost:
            return "LINK_LOST";
        case SupervisorFault::Interrupted:
            return "INTERRUPTED";
        case SupervisorFault::LaserCheckFailed: return "LASER_CHECK_FAILED";
        case SupervisorFault::BeamOrder: return "BEAM_ORDER";
        case SupervisorFault::Timeout:
            return "TIMEOUT";
        case SupervisorFault::Motor:
            return "MOTOR";
        case SupervisorFault::Torque:
            return "TORQUE";
        case SupervisorFault::SpindleSpeed:
            return "SPINDLE_SPEED";
        case SupervisorFault::SpindleFeedback:
            return "SPINDLE_FEEDBACK";
        case SupervisorFault::SpindleSpinup:
            return "SPINDLE_SPINUP";
        case SupervisorFault::SpindleDrive:
            return "SPINDLE_DRIVE";
        case SupervisorFault::CcioLink:
            return "CCIO_LINK";
        case SupervisorFault::Clamp:
            return "CLAMP";
        case SupervisorFault::Configuration:
            return "CONFIGURATION";
        default:
            return "FAULT";
        }
    }
    void queue(JsonDocument &doc, uint32_t now) {
        if (!online || failed) return;
        const size_t bytes = measureJson(doc);
        if (doc.overflowed() || bytes >= sizeof(output) - end ||
            serializeJson(doc, output + end, sizeof(output) - end) != bytes) {
            failed = true;
            return;
        }
        if (!end) queued = now;
        end += bytes;
        output[end++] = '\n';
    }
    void positions(JsonDocument &doc, uint32_t now, bool status) {
        doc["sampleTimeMs"] = now;
        JsonObject axes = doc["commandedMm"].to<JsonObject>();
        unsigned i = 0;
        for (const char *key : {"x", "y", "z"}) {
            int32_t um;
            if (control.homed() && m.positionUm(i, um))
                axes[key] = LinearUnits::umToMm(um);
            else
                axes[key] = nullptr;
            if (status) {
                JsonObject a = doc["axes"][key].to<JsonObject>();
                a["positionMm"] = axes[key];
                float torque;
                if (m.torquePercent(i, torque))
                    a["torquePct"] = torque;
                else
                    a["torquePct"] = nullptr;
                a["state"] = m.supervisorFault() ? "fault"
                             : m.recovering() ? (m.ready(static_cast<StartupAxis>(i)) ? "holding" : "moving")
                             : (control.homed() || control.operation() == Cmd::Startup) && control.moving(i)
                                 ? "moving"
                             : control.homed() ? "holding"
                                               : "disabled";
            }
            ++i;
        }
        JsonObject stock = doc["lineal"].to<JsonObject>();
        int64_t lead, tail;
        int32_t length;
        if (control.leadingTip(lead))
            stock["leadingXmm"] = lead / 1000.0;
        else
            stock["leadingXmm"] = nullptr;
        if (m.measuredLengthUm(length) && m.linealEndsUm(lead, tail)) {
            stock["trailingXmm"] = tail / 1000.0;
            stock["measuredLengthMm"] = LinearUnits::umToMm(length);
        } else {
            stock["trailingXmm"] = nullptr;
            stock["measuredLengthMm"] = nullptr;
        }
    }
    void status(uint32_t now) {
        reported = m.currentFault();
        JsonDocument d;
        d["v"] = 1;
        d["type"] = "status";
        d["source"] = "clearcore";
        d["firmwareVersion"] = LPM_FIRMWARE_VERSION;
        d["firmwareBuild"] = LPM_FIRMWARE_BUILD;
        d["configSchemaVersion"] = 2;
        if (mastCommissioning) {
            auto diag = d["diagnostics"].to<JsonObject>();
            diag["v"] = 1;
            diag["estopInput"] = bool(digitalRead(EstopPin));
            const int mv = analogRead(manifoldPressurePin, MILLIVOLTS);
            if (mv >= 0 && mv <= 10000) diag["pressureMv"] = mv;
            else diag["pressureMv"] = nullptr;
            diag["ccioCount"] = ccioBoardCount;
            diag["ccioLink"] = !CcioMgr.LinkBroken();
            diag["laserCheck"] = m.opticsResult();
            diag["laserChannel"] = m.opticsChannel();
            auto alarms = diag["spindleAlarmInput"].to<JsonArray>();
            alarms.add(bool(digitalRead(spindle1AlarmPin)));
            alarms.add(bool(digitalRead(spindle2AlarmPin)));
            alarms.add(bool(digitalRead(spindle3AlarmPin)));
            auto enables = diag["motorEnabled"].to<JsonArray>();
            auto alerts = diag["motorAlert"].to<JsonArray>();
            auto feedback = diag["hlfbAsserted"].to<JsonArray>();
            MotorDriver *axes[] = {&Xaxis,&Yaxis,&Zaxis};
            for (unsigned i=0;i<3;++i) {
                auto axis=axes[i];
                enables.add(false); // commissioning never requests a motor enable
                alerts.add(bool(axis->AlertReg().reg));
                const auto state = axis->HlfbState();
                if (!m.feedbackAvailable(i)) feedback.add(nullptr);
                else if (state == MotorDriver::HLFB_ASSERTED) feedback.add(true);
                else if (state == MotorDriver::HLFB_DEASSERTED) feedback.add(false);
                else feedback.add(nullptr);
            }
        }
        const bool busy = control.operation() != Cmd::None;
        d["state"] = m.supervisorFault()   ? "fault"
                     : m.recovering() ? "paused"
                     : control.awaitingRetry() ? "paused"
                     : busy                ? V1::name(control.operation())
                     : !control.revision() ? "unconfigured"
                     : !control.homed()    ? "needsStartup"
                     : control.paused()    ? "paused"
                                           : "idle";
        if (busy)
            d["phase"] = control.phase();
        else
            d["phase"] = nullptr;
        if (activeId)
            d["activeId"] = activeId;
        else
            d["activeId"] = nullptr;
        if (control.revision())
            d["configuredRevision"] = control.revision();
        else
            d["configuredRevision"] = nullptr;
        d["homed"] = control.homed();
        d["estop"] = m.estopActive();
        if (m.supervisorFault())
            d["fault"] = faultName(reported);
        else
            d["fault"] = nullptr;
        lastRecovering = m.recovering();
        d["recovering"] = lastRecovering;
        d["recoveryRequired"] = m.supervisorFault();
        double psi;
        if (control.pressurePsi(psi))
            d["pressurePsi"] = psi;
        else
            d["pressurePsi"] = nullptr;
        if (control.load())
            d["loadId"] = control.load();
        else
            d["loadId"] = nullptr;
        if (control.reviewErrorUm()) d["trailingErrorMm"] = LinearUnits::umToMm(control.reviewErrorUm());
        d["lengthRejected"] = control.rejected();
        d["cancelPending"] = control.cancelPending();
        d["ejectRequired"] = control.ejectRequired();
        d["pausePending"] = control.pausePending();
        JsonArray rpm = d["spindleRpm"].to<JsonArray>();
        for (unsigned i = 0; i < 3; ++i) {
            uint32_t value;
            if (m.spindleRpm(i, now, value))
                rpm.add(i == 1 ? spindle2DisplayRpm(value) : value);
            else
                rpm.add(nullptr);
        }
        if (control.toolNumber()) {
            d["activeTool"] = control.toolNumber();
            d["direction"] = control.ccw() ? "ccw" : "cw";
        } else {
            d["activeTool"] = nullptr;
            d["direction"] = nullptr;
        }
        positions(d, now, true);
        lastCancel = control.cancelPending();
        lastEjectRequired = control.ejectRequired();
        lastMotion = control.preview();
        if (lastMotion.xRate) {
            JsonObject x = d["linealMotion"].to<JsonObject>();
            x["velocityMmPerSec"] = lastMotion.xRate / 1000.0;
            if (lastMotion.hasTarget) x["targetLeadingXmm"] = lastMotion.xTarget / 1000.0;
            else x["targetLeadingXmm"] = nullptr;
        }
        if (lastMotion.zRate) {
            JsonObject z = d["zMotion"].to<JsonObject>();
            z["velocityMmPerSec"] = lastMotion.zRate / 1000.0;
            z["targetZmm"] = lastMotion.zTarget / 1000.0;
        }
        lastIo = sampleIo();
        lastIoAt = now;
        levels(d["clampCommandedDown"].to<JsonArray>(), lastIo.clamps, 4);
        levels(d["beamBlocked"].to<JsonArray>(), lastIo.beams, 3);
        if (pneumaticBench) {
            auto outputs = d["pneumaticTest"].to<JsonArray>();
            const bool available = control.airAvailable();
            for (unsigned i=0; i<9; ++i) {
                if (available) outputs.add(bool(control.airMask() & (1u << i)));
                else outputs.add(nullptr);
            }
        }
        JsonObject lights = d["indicator"].to<JsonObject>();
        lights["red"] = control.indicator(Mast::Red);
        lights["yellow"] = control.indicator(Mast::Yellow);
        lights["green"] = control.indicator(Mast::Green);
        lights["buzzer"] = control.indicator(Mast::Buzzer);
        queue(d, now);
    }
    void reply(int32_t id, const char *result, uint32_t now, const char *reason = nullptr,
               Cmd extra = Cmd::None) {
        JsonDocument d;
        d["v"] = 1;
        if (id)
            d["id"] = id;
        else
            d["id"] = nullptr;
        d["result"] = result;
        if (reason) d["reason"] = reason;
        if (extra == Cmd::Position) positions(d, now, false);
        if (extra == Cmd::ConfigCommit || extra == Cmd::ConfigStatus) {
            d["commissioned"] = control.commissioned();
            JsonObject features = d["features"].to<JsonObject>();
            features["spindleTestJog"] = !mastCommissioning;
            if (mastCommissioning) features["mastCommissioning"] = true;
            if (pneumaticBench) features["pneumaticTest"] = true;
            features["mastPulse"] = true;
            features["touchOff"] = control.supportsTouchOff();
            features["profileHeights"] = true;
            features["leadingTipX"] = true;
            features["continuousX"] = true;
            features["trackedEject"] = true;
            features["expectedLoadLength"] = true;
            auto heights = d["profileHeights"].to<JsonObject>();
            const auto add = [&](LinealProfile profile, const char *name) {
                const auto *layout = control.profileDimensions(profile);
                if (!layout) return;
                auto item = heights[name].to<JsonObject>();
                item["heightMm"] = LinearUnits::umToMm(layout->heightUm);
                if (layout->overallHeightUm)
                    item["overallHeightMm"] = LinearUnits::umToMm(layout->overallHeightUm);
                else item["overallHeightMm"] = nullptr;
            };
            add(LinealProfile::Frame, "frame");
            add(LinealProfile::Mullion, "mullion");
            add(LinealProfile::Sash, "sash");
            add(LinealProfile::DoorSash, "doorSash");
            if (control.physicalRevision())
                d["physicalRevision"] = control.physicalRevision();
            else
                d["physicalRevision"] = nullptr;
            if (control.revision())
                d["revision"] = control.revision();
            else
                d["revision"] = nullptr;
        }
        if (extra == Cmd::Configure) d["revision"] = control.revision();
        if (extra == Cmd::Load || extra == Cmd::Find) {
            int32_t length;
            if (!m.measuredLengthUm(length)) {
                failed = true;
                return;
            }
            d["loadId"] = control.load();
            d["measuredLengthMm"] = LinearUnits::umToMm(length);
            int32_t span, b2, b3;
            if (extra == Cmd::Load && m.referenceTravelUm(span, b2, b3)) {
                auto travel = d["referenceTravelMm"].to<JsonObject>();
                travel["beam1Span"] = LinearUnits::umToMm(span);
                travel["beam1To2"] = LinearUnits::umToMm(b2);
                travel["beam1To3"] = LinearUnits::umToMm(b3);
            }
        }
        queue(d, now);
    }
    void finals(uint32_t now, const char *result, const char *reason, Cmd op = Cmd::None) {
        if (activeId) reply(activeId, result, now, reason, op);
        if (pauseId) reply(pauseId, result, now, reason);
        if (cancelId) reply(cancelId, result, now, reason);
        activeId = pauseId = cancelId = 0;
    }
    void request(uint32_t now) {
        V1::Request r;
        const char *error = V1::decode(input, used, lastId, r);
        const Cmd cmd = r.command;
        const auto previousAir = control.airMask();
        if (!error && cmd != Cmd::Position) error = control.apply(r, now);
        if (error) {
            reply(r.id, "rejected", now, error);
            if (previousAir != control.airMask()) status(now);
            return;
        }
        if (cmd == Cmd::Cancel && control.cancelPending()) {
            cancelId = r.id;
            return reply(r.id, "accepted", now);
        }
        if (cmd == Cmd::Cancel) finals(now, "cancelled", "CANCEL");
        if (cmd == Cmd::Pause && control.pausePending()) {
            pauseId = r.id;
            return reply(r.id, "accepted", now);
        }
        if (cmd == Cmd::Load || cmd == Cmd::Find || cmd == Cmd::Startup || cmd == Cmd::Drill ||
            cmd == Cmd::Move || cmd == Cmd::Eject) {
            activeId = r.id;
            return reply(r.id, "accepted", now);
        }
        reply(r.id, "complete", now, nullptr, cmd);
        if (cmd == Cmd::PneumaticTest && (r.channel || !r.outputOn || previousAir != control.airMask()))
            status(now);
    }

public:
    explicit MachineSession(ClearCoreRuntime &runtime, CalibrationReview review = nullptr, TouchReview step = nullptr)
        : control(runtime, review, step), m(runtime) {}
    void begin(uint32_t now) {
        online = true;
        failed = false;
        used = head = end = 0;
        lastId = activeId = pauseId = cancelId = 0;
        lastStatus = now;
        status(now);
    }
    void disconnect() {
        if (online) control.disconnect();
        online = false;
        activeId = pauseId = cancelId = 0;
        used = head = end = 0;
    }
    // Run once after the runtime tick, even without a connected client.
    void tick(uint32_t now) {
        const Cmd op = control.operation();
        const bool waiting = control.awaitingRetry();
        const auto airBefore = control.airMask();
        control.tick(now);
        if (!online) return;
        if (m.supervisorFault())
            finals(now, "failed", faultName(m.currentFault()));
        else if (op != Cmd::None && control.operation() == Cmd::None) {
            if ((op == Cmd::Drill || op == Cmd::Find) && control.reviewErrorUm()) {
                finals(now, "failed", "TRAILING_MISMATCH");
                status(now);
                lastStatus = now;
                return;
            }
            finals(now, "complete", nullptr, op);
        }
        if (!waiting && control.awaitingRetry()) {
            if (pauseId) reply(pauseId, "complete", now);
            pauseId = 0;
            status(now);
            lastStatus = now;
        } else if (now - lastStatus >= 1000) {
            lastStatus += ((now - lastStatus) / 1000) * 1000;
            status(now);
        } else if (airBefore != control.airMask() || reported != m.currentFault())
            status(now);
        else if (!pending() && changesDue(now - lastIoAt))
            status(now);
    }
    bool receive(char c, uint32_t now) {
        if (!online || failed || pending()) return false;
        if (c == '\n') {
            request(now);
            used = 0;
        } else if (used == sizeof(input) - 1)
            failed = true;
        else
            input[used++] = c;
        return !failed;
    }
    bool stalled(uint32_t now) const { return failed || (pending() && now - queued >= 2000); }
    size_t pending() const { return end - head; }
    const uint8_t *bytes() const { return reinterpret_cast<const uint8_t *>(output + head); }
    void consume(size_t count) {
        if (count > pending()) {
            failed = true;
            return;
        }
        head += count;
        if (head == end) end = head = 0;
    }
};
