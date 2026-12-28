# ClearCore controller

The default machine build uses tick-driven startup, lineal end-finding, drilling,
ejection, and fault supervision. It starts idle and rejects motion until a
complete, verified configuration is supplied. This firmware has **not** been
validated on the machine and must not be uploaded or operated yet.

## Isolated commissioning

Use [LPM_Commissioning](LPM_Commissioning/LPM_Commissioning.ino) for the
[staged electrical checks](../docs/commissioning-usb.md). The default bank
is read only. Other banks are fixed at build time. Use the
[worksheet](../docs/commissioning-results.csv) to record observations.
Keep the six shared headers synchronized with LPM_Passive.

## USB bench console

**Select the bench build explicitly.** The default machine sketch turns on
the three laser outputs during initialization. The passive bench image
excludes the machine runtime and sends no actuator or laser commands.
No firmware image has been verified on the connected machine. Use isolated
bench equipment and verify wiring and power-up output states independently.

For a standalone Arduino IDE build, open
[LPM_Passive.ino](LPM_Passive/LPM_Passive.ino) directly. This folder contains
a self-contained snapshot for Windows with no symlinks. Maintain its six
headers by copying the corresponding files from LPM when updating diagnostics.
Check them from the repository root before releasing a new snapshot.

```sh
for header in controller/LPM_Passive/*.h; do
  cmp "$header" "controller/LPM/$(basename "$header")" || exit 1
done
```

Alternatively, open [LPM.ino](LPM/LPM.ino) and uncomment the line
`// #define LPM_DIAGNOSTICS` at the top. For a CLI build from an unchanged
checkout use this command from the repository root.

```sh
arduino-cli compile --fqbn ClearCore:sam:clearcore --build-property build.extra_flags=-DLPM_DIAGNOSTICS controller/LPM
```

The CLI command only compiles. Keep the same build selection for any
subsequent build. In Serial Monitor use **115200 baud** with newline, CR or
both. Send `help` and expect `LPM bench v1`. There is no unsolicited startup
message. Send one lowercase command at a time and wait for the reply.
The parser rejects malformed lines and lines over 31 bytes, and discards
partial lines after two seconds without input until the next terminator.
Each loop consumes at most 24 bytes and sends at most 32 when space permits.

| Command | Reading |
| --- | --- |
| `status` | Uptime, discovered CCIO count, link, IO3 and A12 |
| `inputs` | Raw logical IO3, DI6–8, A9, A11, three receivers and analog mV |
| `beams` | C7, C6, C5 in beam order. A dark detector can also indicate an unpowered emitter. |
| `pressure` | Live A12 mV, estimated µA through 499 Ω, and most recent sample summary |
| `pressure-sample` | Begin 50 readings at least 10 ms apart. Query `pressure` after ≥500 ms for min, mean, max and completion uptime. |
| `rpm` | A9/A11 logical low, high and falling-edge period in µs, plus A10 mV and estimated RPM |
| `faults` | Live E-stop input, link, spindle alarm levels and pulse interrupt registration |
| `outputs` | Command capability only. Physical output feedback is unavailable. |
| `position`, `torque` | Explicitly unavailable because the bench build leaves motor drivers unconfigured |

Pulse channels require a complete cycle and expire after 500 ms. Compare
the provisional LOW-width RPM with an independent reference. Input logic
may be inverted relative to terminal voltage. S2 uses 0–10 V for 0–24,000 RPM.
The bench image does not spin a tool, latch machine faults or acknowledge them.
CCIO receivers require at least three boards. A missing link reports N/A.
Initial discovery is synchronous and rediscovery requires a restart.

### Optional emitter test

The passive image rejects `check-empty`. The separately gated bench variant
requires **both** `LPM_DIAGNOSTICS` and `LPM_BENCH_LASERS` defined at compile
time. Only consider this variant after verifying channel mapping, polarities,
emitter precautions and [test conditions](../docs/safety.md#bench-laser-check).
It initializes C0–C2 LOW. The operator must establish an empty beam path.
A single `check-empty` command requests a roughly 2.1 second check. Query
`beams` for progress or the last result and channel. A pass applies only
to that test. There is no periodic flicker or connection to motion permission.

## Runtime interface

`LPM.ino` includes `runtime.h`. Its `loop()` calls `lpmRuntime.tick(millis())`
to poll sensors and monitors, service the fault supervisor, and advance the
active task. The machine interface is C++ only; there is no Ethernet command
transport, Qt HMI, serial command dispatcher, or configuration persistence yet.
The intended HMI will store configuration on the NUC and send it on startup.

- `initialRuntimeConfig()` supplies the nominal drive signal and spindle ranges,
  [provisional geometry](../docs/hardware.md#provisional-geometry-for-cad-review),
  100 ms estimated valve time and a 1,000 mm/s X speed ceiling. Verification
  flags remain unset. Review and complete the configuration before `configure()`.
- `requestStartup(nowMs)` starts hub reset and Z/Y homing, followed by X enable.
- `requestHome(HomeEnd::Forward, nowMs)` and `requestHome(HomeEnd::Reverse,
  nowMs)` find the respective end using the legacy beam sequence and reset
  the X commanded-position reference.
- `requestDrill(request, nowMs)` starts a single tool operation. A
  `DrillRequest` contains tool number, part X measured back from the entering
  end, machine Y and Z start/stop in micrometers, spindle speed in RPM, and
  Z feed in micrometers per second. It
  requires a successful end-finding operation since startup or ejection.
- `requestEject(nowMs)` requires an end reference and continuing permission
  from the clamp manager. It seeks past beam 2 if needed, then makes a
  configured incremental X move. Only the clamp manager operates the valves.
  Completion requires the estimated trailing end beyond the configured exit
  and all four raise timers complete.
- Status methods expose task results, the latched fault, commanded axis position,
  active spindle RPM when fresh, and measured torque when valid.
  `acknowledge()` is an explicit recovery request; it does not resume a job.

Only one motion operation is accepted at a time. The fixed legacy hole patterns
and automatic end-to-end drilling/ejection loop are not part of the active
runtime. The original blocking routines are retained under `reference/`.

## Linear units and conversion checks

The C++ runtime is internal. External jobs, configuration and status use
[mm, mm/s and mm/s²](../docs/requirements.md#linear-units). The future transport
adapter must convert at the boundary. `LPM/linear_units.h` provides checked
conversion helpers. Multiply mm by 1000 and round to the nearest integer µm.
Convert back by dividing by 1000. Halfway positions round away from zero.

- Drilling resolves part X through the latest homing anchor. The X offset is
  the tool's signed machine X from spindle 2. A part X outside the supplied
  length is rejected. Y/Z use their calibrated offsets. Convert the target to the
  nearest count using `targetUm × countsPerMm / 1000`. Both the requested
  and rounded positions must fit the configured limits. Z start and stop
  must resolve to different counts.
- Z feed uses `feedUmPerSecond × countsPerMm / 1000`. Reject rates below one
  count/s or above the axis limit before starting. Round accepted rates down.
- `positionUm(axis, value)` converts the commanded step reference using
  `counts × 1000 / countsPerMm`. It does not measure actual workpiece travel.
- Startup offsets and park position, both end-finding sequences, ejection
  distances and X references use signed integer µm. Rates use µm/s and
  acceleration and E-stop deceleration limits use µm/s². Timeouts remain in ms.
  The old positional C++ initializers must be converted, even if they compile.
  For example, at 160 counts/mm the former park value of −800 counts is
  `zParkUm = -5000` (−5.0 mm). See [legacy examples](../docs/legacy-review.md#converting-historical-dimensions).
- The driver uses `countsPerMm` for each axis. It rounds positions to the
  nearest step and truncates rate magnitudes toward zero. It rejects nonzero
  startup, homing and ejection commands that would become zero, invalid limits
  and out-of-range conversions. Verify actual rates after quantization.
- Beam offsets and the eject seek limit use commanded X travel since a marker.
  The driver subtracts the marker before converting the difference to µm.
  Conversion failure during travel faults the operation.

Changing an axis scale, axis rate limit or Y/Z home offset invalidates startup
and the workpiece reference. Request startup and then find an end again.
Every accepted configuration requires fresh end-finding before drilling.
Configuration changes never launch motion.

## Configuration and limits

`configure()` requires verified flags, per-axis scaling, motion limits, torque thresholds and a Z clearance,
per-tool offsets, feedback confirmation and alarm level, pressure threshold, motion timeout,
RPM tolerance and timeouts, and a calibrated full-scale current. End-finding
and ejection also need valid per-operation configuration. The user confirmed a
500 Ω shunt: nominally 20 mA at I/O-0 produces 10 V at the drives. The
initial spindle curves are linear approximations pending HMI calibration.

Machine motion requires A12 strictly above `minimumPressureMv` and within
the input range. The provisional default is 4,500 mV (historical 30 psi).
Confirm this value before marking the configuration verified. Bench sampling
remains available across the pressure range.

Each tool requires a verified `alarmLevel`. For DI-6/7/8 a terminal pulled
to ground reads HIGH. Use `AlarmLevel::FaultHigh` if the drive grounds it
on fault, or `AlarmLevel::FaultLow` if the drive releases it on fault and
the input reads LOW. `Unverified` blocks configuration. The bench console
reports raw logical values. See [pressure calibration](../docs/hardware.md#manifold-pressure-feedback).

Spindle 2 feedback uses 0–10 V for 0–24,000 RPM. Spindles 1 and 3 use edge
interrupts and a provisional LOW pulse-width interpretation of
RPM = 60 / (4 × P). Verify pulse polarity and width with instrumentation before
marking feedback verified. The bank holds a monitor per spindle and permits one
active spindle; the current hardware adapter has three configured channels.

## Position-aware clamps (provisional)

Supply one owned `RuntimeConfig::clamps` per job. Reconfiguration is rejected
while tracking. The nominal coordinates are editable. `geometry` holds drive
and raw beam centers. The initial end coordinates copy the nominal beam X
values for square stock. Supply corrected end coordinates separately when
calibration or cuts change. Nominal values never mark geometry verified.
`clampState()` reports the tracking phase. `commandedClamps()` returns the
last down-command mask, bit 0 for valve B0 through bit 3 for B3. These are
commands, not switch feedback.

- Set `linealDirection` to +1 or −1 for the change in machine X when motor X
  increases. Supply the profile, signed cuts and two
  verified end rules with per-wheel insets in µm. The rules must match exactly.
- Supply the fixed wheel positions, half footprints, margins, extra travel
  bounds and the worst time in ms from output command to completed travel
  in either direction, including CCIO delay and reversal. Supply a separate
  maximum loop interval in ms and position uncertainty in µm.
- Supply the corrected leading end coordinates at beams 1 and 3, trailing
  end at beams 1 and 2, and a trailing-end exit coordinate beyond all wheels.
  The X step reference set at homing is a separate coordinate.
- `requiredDrillMask` names the wheels required down for cutting. Verify that
  pattern at every allowed drilling position. Timed, energized-down valves
  require explicit verification.
- Set `lengthUm` to tip-to-tip length or zero for measure-first. Supply
  `maximumLengthUm`. The inclusive `minimumLengthUm` can raise the 400 mm
  frame and 330 mm sash floors. Mullion and door sash require an explicit
  positive minimum. See [HMI validation](../hmi/README.md).
- Use `clampSpeedLimitUmPerSecond()` while tracking to inspect the cap for
  handoffs and unknown-length search. The absolute ceiling is 1,000 mm/s.

Forward homing must precede reverse homing. Beam 1 clearing supplies
`measuredLengthUm(out)`. A supplied length can support earlier positioning.
`linealEndsUm(leading, trailing)` requires tracking and a known length.
Reverse homing cross-checks the tracked trailing end.
`endSlope(end, result)` reads the most recent successful homing pass if both
transitions were resolved. See [angle convention](../docs/architecture.md#part-position-and-end-angle),
[tracking](../docs/architecture.md#clamp-tracking)
and [failure behavior](../docs/safety.md#clamp-faults-and-recovery).

## Fault handling

Each loop checks E-stop, motor alerts, torque, active spindle RPM/fault output,
pressure during operations and tracking, and the CCIO link. A detected fault
latches, stops axis commands, disables the three servo enables and spindle
enables, and cancels active tasks. The independent hardwired E-stop remains
the safety authority. Torque limits apply only while HLFB supplies a valid
measurement; a static asserted HLFB is not reported as zero torque.

After an explicit acknowledgement, removal of the underlying cause, and a
configured acceptable pressure reading, the runtime re-enables previously
homed axes and waits for HLFB to assert. It does
not restart the interrupted job. Other motor alerts are not automatically
cleared. This recovery sequence needs machine-specific verification.

The application state machines have bounded waits, but initial CCIO port
opening invokes Teknic's synchronous discovery routine before the loop.
Automatic rediscovery is disabled; a broken link latches a fault and currently
requires controller restart to rediscover. There is no configured Ethernet stack
or communications servicing yet.

## Tests and build

Run host tests from the repository root:

```sh
for test in controller/tests/*_test.cpp; do
  name=$(basename "$test" .cpp)
  c++ -std=c++11 -Wall -Wextra -pedantic -Icontroller/tests/fakes "$test" -o "/tmp/$name"
  "/tmp/$name"
done
```

`runtime_integration_test.cpp` uses fake ClearCore devices to exercise
startup, both end-finding operations, drilling with all three feedback paths,
ejection, and fault/recovery behavior. It does not simulate machine physics,
electrical timing, or validate real CCIO, spindle, servo, or safety behavior.

With the Teknic ClearCore Arduino board package installed:

```sh
arduino-cli compile --fqbn ClearCore:sam:clearcore controller/LPM
```

Review wiring, offsets, motion limits, pulse feedback, torque thresholds, clamp
behavior, and recovery on appropriate test equipment before physical use.
