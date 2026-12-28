"""Cooperative simulation. Every transition uses the caller's monotonic clock."""
import json
from collections import deque
from dataclasses import dataclass
from decimal import Decimal
from pathlib import Path

from lpm_api import (AXES, VERSION, Rejected, number, rejection, reply,
                     require, validate)

from .config import Transfer, layout_key

JOG_LEASE = 0.5


def fixture():
    return json.loads(Path(__file__).with_name("fixture.json").read_text())


@dataclass
class Phase:
    name: str
    seconds: float
    axis: str = ""
    target: float = 0
    speed: float = 0
    spindle: tuple = ()  # tool, rpm, direction at phase entry


@dataclass
class Pulse:
    start: float
    on_ms: int
    off_ms: int
    count: int

    def active(self, now):
        # Compute the instantaneous level even when ticks skip whole cycles.
        elapsed_ms = round((now - self.start) * 1000, 6)
        cycle, phase = divmod(elapsed_ms, self.on_ms + self.off_ms)
        return (self.count == 0 or cycle < self.count) and phase < self.on_ms


class Machine:
    def __init__(self, settings=None, now=0.0):
        self.cfg = settings or fixture()
        self.boot = self.now = now
        self.revision = self.physical_revision = self.transfer = None
        self.approve_config = True  # local simulator switch only
        self.commissioned = False
        self.stock_available = True
        self.beam_blocked = False
        self.test_outputs = [False]*9
        self.preview_io = None
        self.bench = self.diagnostics = False
        self.diag_inputs = dict(pressureMv=4500, ccioCount=2, ccioLink=True,
                                spindleAlarmInput=[False]*3)
        self.tolerance = 1
        self.idle_ms = 10000
        self.pos = dict.fromkeys(AXES, 0.0)
        self.homed = self.paused = self.pause_pending = False
        self.fault = None
        self.estop = False
        self.pressure = self.cfg["pressurePsi"]
        self.lamps = dict(red=False, yellow=False, green=False)
        self.pulses = {}
        self.tool = self.direction = self.spindle_deadline = None
        self.rpm = 0
        self.jog = None
        self.stock_mm = self.cfg["stockLengthMm"]
        self.next_load = 1
        self._clear_stock()
        self._clear_operation()
        self.out = []

    def _clear_stock(self):
        self.length = self.load_id = self.job_length = None
        self.rejected = self.cancelled = self.calibrating = self.lost_job = False
        self.square = False
        self.tracking = False

    def _clear_operation(self):
        if self.jog and self.tool:
            self._spindle()
        self.cmd = self.rid = self.phase = None
        self.queue = deque()
        self.pause_pending = False
        self.pause_id = self.cancel_id = None
        self.cancel_pending = False
        self.jog = None

    def _spindle(self, tool=None, rpm=0, direction=None):
        self.tool, self.rpm, self.direction = tool, rpm, direction
        self.spindle_deadline = None

    def _idle_timer(self, start):
        if self.tool is not None:
            self.spindle_deadline = start + self.idle_ms / 1000

    def _send(self, rid, result="complete", **fields):
        # Commands accepted on a dead session must never reply on a new one.
        if rid is not None:
            self.out.append(reply(rid, result, **fields))

    def take_events(self):
        events, self.out = self.out, []
        return events

    def _position(self):
        lineal = {"leadingXmm": self.pos["x"] if self.tracking else None,
                  "trailingXmm": None, "measuredLengthMm": self.length}
        if self.length is not None:
            lineal["trailingXmm"] = self.pos["x"] - self.length
        return dict(sampleTimeMs=int((self.now - self.boot) * 1000),
                    commandedMm=self.pos.copy() if self.homed else dict.fromkeys(AXES),
                    lineal=lineal)

    def lineal_motion(self):
        """Optional display hints for a tracked constant-speed X segment."""
        if not (self.tracking and self.phase and self.phase.axis == "x"
                and self.phase.seconds > 0 and not self.paused and not self.fault):
            return None
        target = self.phase.target
        speed = self.phase.speed if target > self.origin else -self.phase.speed
        return dict(velocityMmPerSec=speed,
                    targetLeadingXmm=target if self.length is not None else None)

    def z_motion(self):
        """Display-only hint for the current drill or park segment."""
        if not (self.cmd in ("drill", "eject") and self.phase and self.phase.axis == "z"
                and self.phase.seconds > 0 and not self.paused and not self.fault):
            return None
        speed = self.phase.speed if self.phase.target > self.origin else -self.phase.speed
        return dict(velocityMmPerSec=speed, targetZmm=self.phase.target)

    def status(self):
        snapshot = self._position()
        snapshot.update(firmwareVersion=None, firmwareBuild=None,
                        configSchemaVersion=None if self.bench else 2)
        if self.bench:
            snapshot["readOnly"] = True
        if self.bench or self.diagnostics:
            ready = self.homed and not self.fault
            snapshot["diagnostics"] = dict(
                self.diag_inputs, v=1, estopInput=not self.estop,
                motorEnabled=[bool(ready)]*3, motorAlert=[None]*3,
                hlfbAsserted=[True if ready and not self.cmd else None]*3)
        if self.preview_io:
            clamps, beams = self.preview_io
            unknown = self.fault or self.estop
            snapshot["clampCommandedDown"] = [None]*4 if unknown else clamps
            snapshot["beamBlocked"] = [None]*3 if unknown or self.cmd == "startup" else beams
        if not self.bench:
            snapshot["pneumaticTest"] = self.test_outputs.copy()
            if any(self.test_outputs):
                snapshot["clampCommandedDown"] = snapshot["pneumaticTest"][:4]
        motion = self.lineal_motion()
        if motion:
            snapshot["linealMotion"] = motion
        vertical = self.z_motion()
        if vertical:
            snapshot["zMotion"] = vertical
        if self.physical_revision and not self.cfg["minimumPressurePsi"]:
            snapshot["pressurePsi"] = None
        snapshot.update(cancelPending=self.cancel_pending, ejectRequired=self.cancelled, recovering=False)
        state = "paused" if self.paused else self.cmd or "idle"
        if self.fault:
            state = "fault"
        elif not self.cmd and not self.homed:
            state = "needsStartup" if self.revision else "unconfigured"
        axes = {}
        for axis, value in snapshot["commandedMm"].items():
            moving = not self.paused and self.phase and self.phase.axis == axis
            if self.fault:
                mode = "fault"
            elif not self.homed:
                mode = "disabled"
            else:
                mode = "moving" if moving else "holding"
            torque = None
            if mode == "holding":
                torque = 0
            elif mode == "moving":
                torque = 12 if self.phase.target >= self.origin else -12
            axes[axis] = dict(positionMm=value, torquePct=torque, state=mode)
        return dict(v=VERSION, type="status", source="simulator", state=state,
                    phase=self.phase.name if self.phase else None, activeId=self.rid,
                    configuredRevision=self.revision, homed=self.homed,
                    estop=self.estop, fault=self.fault, recoveryRequired=bool(self.fault),
                    pressurePsi=snapshot.pop("pressurePsi", self.pressure), loadId=self.load_id,
                    lengthRejected=self.rejected, pausePending=self.pause_pending,
                    spindleRpm=[self.rpm if self.tool == i else None for i in (1, 2, 3)],
                    activeTool=self.tool, direction=self.direction, axes=axes,
                    indicator=self._indicators(), **snapshot)

    def _indicators(self):
        levels = dict(self.lamps, buzzer=False)
        for output, pulse in self.pulses.items():
            levels[output] = pulse.active(self.now)
        if self.fault:
            levels["red"] = True
        return levels

    def _indicate(self, params):
        if "pulse" in params:
            output = params["pulse"]
            require(output != "red" or not self.fault, "FAULT")
            self.pulses[output] = Pulse(self.now, params["onMs"], params["offMs"], params["count"])
            if output in self.lamps:
                self.lamps[output] = False
        elif "stopPulse" in params:
            output = params["stopPulse"]
            self.pulses.pop(output, None)
            if output in self.lamps:
                self.lamps[output] = False
        else:
            for key, value in params.items():
                if key == "beepMs":
                    self.pulses["buzzer"] = Pulse(self.now, value, 0, 1)
                else:
                    self.pulses.pop(key, None)
                    self.lamps[key] = value

    def trip(self, reason):
        self.test_outputs = [False]*9
        self.transfer = None
        self.pulses.pop("red", None)
        self.fault = self.fault or reason
        self._send(self.rid, "failed", reason=self.fault)
        self._send(self.pause_id, "failed", reason=self.fault)
        self._send(self.cancel_id, "failed", reason=self.fault)
        self._clear_operation()
        self._clear_stock()
        self._spindle()
        self.paused = False
        self.out.append(self.status())

    def set_inputs(self, *, estop=None, pressure=None):
        if estop is not None:
            self.estop = estop
        if pressure is not None:
            self.pressure = number(pressure, 0, 300)
        if self.estop:
            self.trip("ESTOP")
        elif self.pressure <= self.cfg["minPressurePsi"]:
            self.trip("LOW_PRESSURE")
        else:
            self.out.append(self.status())

    def disconnect(self):
        self.test_outputs = [False]*9
        self.transfer = None
        self.lost_job = self.load_id is not None
        self.rid = self.pause_id = self.cancel_id = None
        if self.retry_hold:
            self._clear_operation()
        elif self.cmd == "drill":
            self.pause_pending = True
        elif self.cmd and not self.jog:
            self.trip("LINK_LOST")
        else:
            self._clear_operation()
            self._spindle()
            self.paused = self.paused or self.load_id is not None
        self.out.clear()

    @property
    def retry_hold(self):
        return self.paused and self.cmd == "loadAndMeasure"

    def _travel(self, name, axis, target, speed=None):
        bounds = self.cfg["axes"][axis]
        number(target, bounds["minMm"], bounds["maxMm"])
        maximum = bounds["speedMmPerSec"]
        speed = maximum if speed is None else number(speed, 0.001, maximum)
        return Phase(name, 0, axis, target, speed=speed)

    def _begin(self, cmd, rid, phases):
        self.cmd, self.rid = cmd, rid
        self.timeout = self.now + self.cfg["motionTimeoutMs"] / 1000
        self.queue = deque(phases)
        self._send(rid, "accepted")
        self._enter(self.now)

    def _enter(self, start):
        self.phase = phase = self.queue.popleft()
        self.started = start
        if phase.spindle:
            self._spindle(*phase.spindle)
        if phase.axis:
            self.origin = self.pos[phase.axis]
            phase.seconds = abs(phase.target - self.origin) / phase.speed

    def tick(self, now):
        self.now = now
        if any(self.test_outputs):
            clear = self.beam_blocked or self.estop or self.fault or self.pressure <= self.cfg["minPressurePsi"]
            if clear or now >= self.test_deadline:
                self.test_outputs = [False]*9
                self.out.append(self.status())
        if self.transfer and (now >= self.transfer.deadline or self.beam_blocked):
            self.transfer = None
        if self.paused:
            return
        if self.jog:
            axis, velocity, expires = self.jog
            if self.tool:
                expires = min(expires, self.spindle_deadline)
            bound = self.phase.target
            current = self.origin + velocity * (min(now, expires) - self.started)
            reached = current >= bound if velocity > 0 else current <= bound
            self.pos[axis] = bound if reached else current
            if reached or now >= expires:
                self._clear_operation()
            return
        # Each queue is a fixed, finite sequence for just one operation.
        while self.phase:
            phase = self.phase
            if phase.name == "awaitStock":
                if self.beam_blocked:
                    self.trip("BEAM_ORDER")
                    return
                if not self.stock_available or self.started + phase.seconds > self.load_deadline:
                    self.waiting_empty = True
                    if now >= self.load_deadline:
                        self.paused = True
                        self._send(self.pause_id)
                        self.pause_id = None
                        self.pause_pending = False
                        self.out.append(self.status())
                    return
                if now < self.started + phase.seconds:
                    return
                if self.waiting_empty:
                    self.started = now - phase.seconds
                    self.waiting_empty = False
                self.timeout = self.started + phase.seconds + self.cfg["motionTimeoutMs"] / 1000
            end = self.started + phase.seconds
            if end > self.timeout and now >= self.timeout:
                self.trip("TIMEOUT")
                return
            if now < end:
                if phase.axis:
                    fraction = (now - self.started) / phase.seconds
                    self.pos[phase.axis] = self.origin + (phase.target - self.origin) * fraction
                return
            if phase.axis:
                self.pos[phase.axis] = phase.target
            if phase.name == "entry":
                self.tracking = True
            if self.queue:
                self._enter(end)
            else:
                self._finish(end)
        if self.spindle_deadline is not None and now >= self.spindle_deadline:
            self._spindle()

    def _finish(self, end):
        fields = {}
        if self.cmd == "startup":
            self.homed = True
            self.pos = dict.fromkeys(AXES, 0.0)
            self.pos["z"] = self.cfg["clearanceMm"]
        elif self.cmd == "loadAndMeasure":
            if self.loading_length < self.minimum:
                self.trip("STOCK_LIMIT")
                return
            self.length = self.loading_length
            self.load_id = self.next_load
            self.next_load += 1
        elif self.cmd == "eject":
            self._clear_stock()
            self.paused = False
        if self.cancel_pending:
            self.cancelled = True
        if self.pause_pending or self.cancelled:
            self.paused = True
            self._spindle()
        elif self.cmd == "drill":
            self._idle_timer(end)
        if self.cmd in ("loadAndMeasure", "findEnd"):
            fields = dict(loadId=self.load_id, measuredLengthMm=self.length)
        self._send(self.rid, **fields)
        self._send(self.pause_id)
        self._send(self.cancel_id)
        self._clear_operation()

    def request(self, msg, now):
        self.tick(now)
        try:
            cmd, params = validate(msg)
            require(not self.bench or cmd == "getPosition", "READ_ONLY")
            self._dispatch(cmd, msg["id"], params)
        except Rejected as exc:
            self.out.append(rejection(msg.get("id"), str(exc)))

    def _configuration(self, cmd, rid, p):
        if cmd == "configStatus":
            self._send(rid, revision=self.revision, physicalRevision=self.physical_revision,
                       commissioned=self.commissioned,
                       features=dict(continuousX=True, spindleTestJog=True, mastPulse=True, pneumaticTest=True, touchOff=True))
            return
        revision = p["revision"]
        if cmd != "configAbort":
            require(not self.fault, "FAULT")
            require(not self.beam_blocked, "LOADED")
            active = any(not pulse.count or self.now < pulse.start +
                         ((pulse.count-1)*(pulse.on_ms+pulse.off_ms)+pulse.on_ms)/1000
                         for pulse in self.pulses.values())
            require(not (self.cmd or self.tracking or self.tool or any(self.lamps.values()) or active),
                    "BUSY")
        if cmd == "configBegin":
            require(not self.transfer, "BUSY")
            require(revision > (self.revision or 0), "STALE_REVISION")
            self.transfer = Transfer(p, self.now)
        else:
            require(self.transfer and self.transfer.revision == revision, "NO_TRANSFER")
            if cmd == "configSet":
                self.transfer.add(p, self.now)
            elif cmd == "configAbort":
                self.transfer = None
            else:
                tx = self.transfer
                require(len(tx.plan) == len(tx.records), "CONFIG_INCOMPLETE")
                self.transfer = None
                image = tx.image(self.cfg)
                require(self.approve_config or not self.commissioned, "NOT_COMMISSIONED")
                self.cfg = image
                self.commissioned = self.approve_config
                self.physical_revision = self.revision = revision
                self.homed = False
                self.tolerance = image["lengthToleranceMm"]
                self.idle_ms = image["spindleIdleMs"]
                return self._configuration("configStatus", rid, {})
        self._send(rid)

    def _dispatch(self, cmd, rid, p):
        if cmd == "getPosition":
            self._send(rid, **self._position())
            return
        if cmd == "pneumaticTest":
            output = p["output"]
            if p["on"]:
                require(not self.estop and not self.fault, "NOT_READY")
                require(not (self.cmd or self.paused or self.tool or self.transfer), "BUSY")
                require(not (self.tracking or self.load_id or self.beam_blocked), "LOADED")
                require(self.pressure > self.cfg["minPressurePsi"], "LOW_PRESSURE")
                self.test_deadline = self.now + 3
            if output:
                self.test_outputs[output-1] = p["on"]
            elif not p["on"]:
                self.test_outputs = [False]*9
            self._send(rid)
            if output or not p["on"]:
                self.out.append(self.status())
            return
        if any(self.test_outputs) and cmd != "configStatus":
            require(cmd in ("pause", "cancel"), "BUSY")
            self.test_outputs = [False]*9
            self.out.append(self.status())
        if cmd.startswith("config") and cmd != "configure":
            return self._configuration(cmd, rid, p)
        require(not self.transfer, "BUSY")
        if cmd == "indicator":
            require(not self.physical_revision or
                    self.commissioned and self.cfg["enableIndicators"], "NOT_CONFIGURED")
            self._indicate(p)
            self._send(rid)
            return
        if cmd == "acknowledge":
            require(self.fault, "NO_FAULT")
            require(not self.estop and self.pressure > self.cfg["minPressurePsi"],
                    "CAUSE_ACTIVE")
            self.fault = None
            self._send(rid)
            return
        require(not self.fault, "FAULT")
        if self.retry_hold:
            if cmd == "resume":
                require(not self.beam_blocked and self.pressure > self.cfg["minPressurePsi"], "CAUSE_ACTIVE")
                self.paused = False
                self._start_wait()
            elif cmd == "cancel":
                self._send(self.rid, "cancelled", reason="CANCEL")
                self._clear_operation()
                self.paused = False
            else:
                require(cmd == "pause", "PAUSED")
            self._send(rid)
            return
        require(not self.cancel_pending, "BUSY")
        if self.cancelled and not self.cmd and cmd != "eject":
            raise Rejected("EJECT_REQUIRED")
        if cmd == "cancel":
            if self.cmd == "drill":
                self.cancel_pending, self.cancel_id = True, rid
                self._send(rid, "accepted")
                return
            require(self.cmd or not self.lost_job, "PAUSED")
            require(self.cmd or self.paused or self.load_id or self.tool, "NOT_ACTIVE")
            self._send(self.rid, "cancelled", reason="CANCEL")
            self._send(self.pause_id, "cancelled", reason="CANCEL")
            interrupted = self.cmd
            self._clear_operation()
            self._spindle()
            self.paused = False
            if self.load_id and not interrupted:
                self.cancelled = self.paused = True
            if interrupted in ("eject", "loadAndMeasure", "findEnd") or (
                    interrupted == "move" and self.calibrating):
                self.trip("INTERRUPTED")
            self._send(rid)
            return
        if cmd == "pause":
            require(not self.pause_pending, "BUSY")
            if self.cmd and not self.jog:
                self.pause_pending, self.pause_id = True, rid
                self._send(rid, "accepted")
                return
            require(self.homed, "NOT_HOMED")
            if self.jog:
                self._clear_operation()
            self.paused = True
            self._spindle()
            self._send(rid)
            return
        if cmd == "jogStop":
            require(not self.cmd or self.jog, "BUSY")
            self._clear_operation()
            self._send(rid)
            return
        if self.jog and self.tool and cmd == "spindle" and not p["rpm"] and p["tool"] == self.tool:
            self._clear_operation()
            self._send(rid)
            return
        if cmd == "jogStart" and self.jog:
            self._jog(rid, p)
            return
        require(not self.cmd, "BUSY")
        if self.paused and cmd not in ("resume", "eject"):
            raise Rejected("PAUSED")
        if cmd == "configure":
            require(not self.tracking and not self.tool, "BUSY")
            require(p["revision"] > (self.revision or 0), "STALE_REVISION")
            self.revision = p["revision"]
            self.tolerance = p.get("lengthToleranceMm", 1)
            self.idle_ms = p.get("spindleIdleMs", 10000)
            self.homed = False
            self._send(rid, revision=self.revision)
            return
        require(self.revision and (self.commissioned or (not self.physical_revision and self.approve_config)), "NOT_CONFIGURED")
        if cmd == "startup":
            require(not self.beam_blocked, "LOADED")
            require(self.pressure > self.cfg["minPressurePsi"], "LOW_PRESSURE")
            require(not self.tracking and not self.tool, "BUSY")
            self.homed = False
            self._begin(cmd, rid, [Phase("homing", .4)])
            return
        require(self.homed, "NOT_HOMED")
        if cmd == "resume":
            require(self.paused, "NOT_PAUSED")
            require(not self.rejected, "LENGTH_MISMATCH")
            self.paused = self.lost_job = False
            self._send(rid)
            return
        if cmd == "eject":
            self._check_load(p)
            phases = [self._travel("park", "z", self.cfg["clearanceMm"]),
                      self._travel("eject", "x", self.length + self.cfg["exitMarginMm"],
                                   self.cfg.get("ejectSpeed"))]
            self._spindle()
            self.paused = False
            self._begin(cmd, rid, phases)
            return
        if self.calibrating and cmd in ("drill", "findEnd"):
            raise Rejected("JOB_CHANGED")
        if cmd == "jogStart":
            return self._jog(rid, p)
        if cmd == "drill":
            self._drill(rid, p)
        elif cmd == "spindle":
            self._test_spindle(rid, p)
        else:
            require(not self.tool, "SPINDLE_ACTIVE")
            if cmd == "loadAndMeasure":
                self._load(rid, p)
            elif cmd == "findEnd":
                require(self.tracking, "NO_LOAD")
                target = 0 if p["end"] == "leading" else self.length
                self._begin(cmd, rid, [self._travel("reference", "x", target)])
            elif cmd == "move":
                touch = "loadId" in p
                if touch:
                    self._check_load(p)
                    require(not self.job_length and not self.rejected, "JOB_CHANGED")
                    require(self.square, "UNSUPPORTED_CUT")
                    limit = self.cfg["axes"][p["axis"]].get("jog", self.cfg["maxJogMmPerSec"])
                    require(limit, "NOT_CONFIGURED")
                    require(0 < abs(number(p["deltaMm"], -1e6, 1e6)) <= self.cfg["touchStepMm"],
                            "OUT_OF_RANGE")
                    number(p["speedMmPerSec"], .001, min(limit, self.cfg["touchSpeedMmPerSec"]))
                else:
                    require(not self.tracking, "LOADED")
                axis = p["axis"]
                if "deltaMm" in p:
                    target = self.pos[axis] + number(p["deltaMm"], -1e6, 1e6)
                else:
                    target = p["positionMm"]
                speed = p.get("speedMmPerSec", self.cfg["axes"][axis]["speedMmPerSec"])
                number(speed, .001, self.cfg["axes"][axis]["speedMmPerSec"])
                phase = self._travel("move", axis, target, speed)
                self.calibrating = touch
                self._begin(cmd, rid, [phase])
            else:
                raise Rejected("UNKNOWN_COMMAND")

    def _jog(self, rid, p):
        require(not self.tracking, "LOADED")
        axis = p["axis"]
        if p.get("spindleTest"):
            require(self.cfg.get("enableSpindleTest", True), "NOT_CONFIGURED")
            require(self.tool and self.now >= self.ready_at, "BUSY")
        else:
            require(not self.tool, "SPINDLE_ACTIVE")
        limit = self.cfg["axes"][axis].get("jog", self.cfg["maxJogMmPerSec"])
        speed = number(p["velocityMmPerSec"], -limit, limit)
        require(abs(speed) >= .001, "OUT_OF_RANGE")
        require(not self.jog or self.jog[:2] == (axis, speed), "BUSY")
        bound = self.cfg["axes"][axis]["maxMm" if speed > 0 else "minMm"]
        require(self.pos[axis] != bound, "OUT_OF_RANGE")
        self.jog = (axis, speed, self.now + JOG_LEASE)
        self.cmd = "jogStart"
        self.origin, self.started = self.pos[axis], self.now
        self.phase = Phase("jog", JOG_LEASE, axis, bound)
        self._send(rid)

    def _test_spindle(self, rid, p):
        require(not self.tracking, "LOADED")
        tool = p["tool"]
        rpm = number(p["rpm"], 0, self.cfg["maxRpm"][tool - 1], integer=True)
        if rpm:
            require(not self.tool or (tool == self.tool and p["direction"] == self.direction),
                    "SPINDLE_ACTIVE")
            require(self.cfg.get("enableSpindleTest", True), "NOT_CONFIGURED")
            if "tools" in self.cfg:
                t = self.cfg["tools"][tool-1]
                require(rpm >= t["minRpm"], "OUT_OF_RANGE")
                require(p["direction"] == "cw" or t["reverseAllowed"], "NOT_CONFIGURED")
            self.ready_at = self.now + self.cfg["spinUpMs"]/1000
            self._spindle(tool, rpm, p["direction"])
            self._idle_timer(self.now)
        else:
            require(self.tool in (None, tool), "SPINDLE_ACTIVE")
            self._spindle()
        self._send(rid)

    def _start_wait(self):
        self.started = self.now
        self.load_deadline = self.now + self.cfg["loadingTimeoutMs"]/1000
        self.waiting_empty = not self.stock_available
        self.phase.seconds = min(.25, self.cfg["loadingTimeoutMs"]/2000)

    def _load(self, rid, p):
        require(not self.tracking and not self.beam_blocked, "LOADED")
        if "layouts" in self.cfg:
            layout = self.cfg["layouts"].get(layout_key(p))
            require(layout, "UNSUPPORTED_CUT")
            minimum, maximum = layout["minLengthMm"], layout["maxLengthMm"]
        else:
            minimum = self.cfg["minimumMm"].get(p["profile"])
            require(minimum, "MISSING_MINIMUM")
            maximum = self.cfg["maxLengthMm"]
            for key in ("leadingAngleDeg", "trailingAngleDeg"):
                require(p[key] in self.cfg["allowedCutsDeg"], "UNSUPPORTED_CUT")
        self.square = p["leadingAngleDeg"] == p["trailingAngleDeg"] == 0
        self.maximum = maximum
        # Simulate a stock arrival and beam traversal. The target comes only
        # from the virtual stock, never the job request.
        self.loading_length = self.stock_mm
        self.minimum = minimum
        if not 0 < self.loading_length <= maximum:
            self.trip("STOCK_LIMIT")
            raise Rejected("STOCK_LIMIT")
        # Virtual entry starts just before the reference, independent of
        # the previous stick's exit coordinate.
        entry = self._travel("entry", "x", 0, self.cfg["loadingMmPerSec"])
        phases = [Phase("awaitStock", .25), entry,
                  self._travel("measure", "x", self.loading_length)]
        self.pos["x"] = -self.cfg["loadingMmPerSec"] * .25
        self._begin("loadAndMeasure", rid, phases)
        self._start_wait()

    def _check_load(self, p):
        require(self.load_id is not None, "NO_LOAD")
        require(p["loadId"] == self.load_id, "WRONG_LOAD")

    def _drill(self, rid, p):
        self._check_load(p)
        require(not self.rejected, "LENGTH_MISMATCH")
        expected = number(p["expectedLengthMm"], self.minimum, self.maximum)
        require(self.job_length in (None, expected), "JOB_CHANGED")
        tool = p["tool"]
        rpm = number(p["spindleRpm"], 1, self.cfg["maxRpm"][tool - 1], integer=True)
        x = number(p["xMm"], 0, self.cfg["maxLengthMm"])
        feed = number(p["feedMmPerSec"], .001, self.cfg["maxFeedMmPerSec"])
        if "tools" in self.cfg:
            t = self.cfg["tools"][tool-1]
            require(rpm >= t["minRpm"] and feed <= t["maxFeedMmPerSec"], "OUT_OF_RANGE")
        offsets = self.cfg["tools"][tool-1] if "tools" in self.cfg else {}
        dz = offsets.get("offsetZmm", 0) + offsets.get("toolLengthOffsetMm", 0)
        start, stop = p["zStartMm"] + dz, p["zStopMm"] + dz
        require(start != stop, "OUT_OF_RANGE")
        phases = [self._travel("clear", "z", self.cfg["clearanceMm"]),
                  self._travel("positionY", "y", p["yMm"] + offsets.get("offsetYmm", 0)),
                  self._travel("positionX", "x", x + offsets.get("offsetXmm", 0))]
        if (self.tool, self.rpm) != (tool, rpm):
            phases.append(Phase("spinUp", self.cfg["spinUpMs"] / 1000,
                                spindle=(tool, rpm, "cw")))
        phases.extend([self._travel("approach", "z", start),
                       self._travel("feed", "z", stop, feed),
                       self._travel("retract", "z", start)])
        # Decimal comparison avoids rejecting values exactly on a tolerance edge.
        difference = abs(Decimal(str(self.length)) - Decimal(str(expected)))
        if difference > Decimal(str(self.tolerance)):
            self._spindle()
            self.rejected = True
            raise Rejected("LENGTH_MISMATCH")
        require(x <= self.length, "OUT_OF_RANGE")
        self.job_length = expected
        self.spindle_deadline = None
        if self.tool != tool:
            self._spindle()
        self._begin("drill", rid, phases)
