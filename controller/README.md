# ClearCore controller

The default machine build uses tick-driven startup, lineal end-finding, drilling,
ejection, and fault supervision. It starts idle and rejects motion until a
complete, verified configuration is supplied. This firmware has **not** been
validated on the machine and must not be uploaded or operated yet.

## Installed machine settings

Use the [annotated machine draft](machine-config.jsonc) and
[verification checklist](../docs/machine-config.md) to collect real settings.
Missing values are null. The separate example file contains synthetic test data.

## Isolated commissioning

Use [LPM_Commissioning](LPM_Commissioning/LPM_Commissioning.ino) for the
[staged electrical checks](../docs/commissioning-usb.md). The default bank
is read only. Other banks are fixed at build time. Use the
[worksheet](../docs/commissioning-results.csv) to record observations.
Keep the six shared headers synchronized with LPM_Passive.

## Ethernet mast commissioning

Build from the repository root with the installed ClearCore 1.7.1 package.

```sh
arduino-cli compile --fqbn ClearCore:sam:clearcore --build-property build.extra_flags=-DLPM_ETHERNET_COMMISSIONING controller/LPM
```

Check the [isolation requirements](../docs/commissioning-usb.md#before-connecting)
and [output behavior](../docs/safety.md#ethernet-mast-commissioning) before
reset. Expect a `mast-only-` build and the
[dedicated capability](../docs/ethernet-api.md#ethernet-mast-commissioning).
One HMI connects to 192.168.50.20/24 TCP 5000 on the machine switch.
USB at 115200 accepts only `status` and `inputs` for parallel observation.
A red lamp request is expected during the E-stop fault. USB fault 1 is ESTOP.
Validate lamp color and buzzer sound locally. Reported levels are requests.

Host verification uses the same ArduinoJson include paths as machine_api.cpp
below with controller/tests/ethernet_commissioning.cpp as the source. It defines
the commissioning flag, replays the synthetic transfer, exercises mast and
fault behavior and prints v1 frames for lpm_api.diagnostics.validate_status.

## Ethernet pneumatic commissioning

The [Manual → Pneumatics panel](../hmi/README.md#pneumatic-output-testing)
requires a separate motion-disabled image. The main and mast-only images
leave this extension disabled. Compile from the repository root with

```sh
arduino-cli compile --fqbn ClearCore:sam:clearcore \
  --build-property 'build.extra_flags=-DLPM_ETHERNET_COMMISSIONING -DLPM_PNEUMATIC_TEST' controller/LPM
```

Expect a `pneumatic-test-` build, `commissioned:false` and
`features.pneumaticTest:true` from configStatus. No homing or config transfer
is needed. The same Ethernet and read-only USB endpoints remain available.
The controller supports B0–B7 and I/O-1 independently. It has no control of
the supply valve. A dash means unavailable. A boolean represents a command,
with no cylinder position feedback. See [interlocks and recovery](../docs/safety.md#ethernet-pneumatic-commissioning)
before any electrical or pneumatic test.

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

Each pass of `LPM.ino` samples uptime once, calls `lpmRuntime.tick(now)`
to check sensors, interlocks and the active task, then calls `hmi.service(now)`.
The Ethernet service advances command and timeout handling even while offline.
The following methods belong to the internal hardware adapter.

The [annotated configuration example](machine-config.example.jsonc) explains
each parameter beside its first example value. All values are synthetic.
The HMI sends plain JSON records as described in the
[configuration contract](../docs/ethernet-api.md#machine-configuration-transfer).

- `initialRuntimeConfig()` supplies the nominal drive signal and spindle ranges,
  [provisional geometry](../docs/hardware.md#provisional-geometry-for-cad-review),
  100 ms estimated valve time and a 1,500 mm/s X speed ceiling. Verification
  flags remain unset. Review and complete the configuration before `configure()`.
- `requestStartup(nowMs)` checks each laser and confirms all beams clear
  before hub reset, Z/Y homing and X enable. The check adds about 0.8 s.
  Emitters stay on between jobs. See [fault recovery](../docs/safety.md#startup-laser-check).
- `requestHome(HomeEnd::Forward, nowMs)` and `requestHome(HomeEnd::Reverse,
  nowMs)` reset the X reference using beam 3 and beam 2 respectively.
  Both share a negative backoff distance, rate limit and fine approach
  speed. The Ethernet load deadline begins on command acceptance and
  allows up to 60 seconds for beam 1. An early downstream beam during
  feed trips `BEAM_ORDER`. An empty seek timeout stops X and waits for
  [operator retry](../docs/ethernet-api.md#empty-loading-timeout).
  X speed limits and interlocks remain active.
- `requestDrill(request, nowMs)` starts a single tool operation. A
  `DrillRequest` contains tool number, part X measured back from the entering
  end, machine Y and Z start/stop in micrometers, spindle speed in RPM, and
  Z feed in micrometers per second. It
  requires a successful end-finding operation since startup or ejection.
  Completion follows retract to the requested start Z. Direct calls stop
  the spindle by default. The Ethernet controller manages retained operation.
- `requestEject(nowMs)` requires an end reference and continuing permission
  from the clamp manager. [Tracked ejection](../docs/ethernet-api.md#tracked-ejection)
  uses measured length to reduce speed before estimated grip loss.
  B2 independently checks clearance. Legacy records keep the B2 stop. Only the clamp manager operates the valves.
  Completion requires all beams clear, the estimated trailing end at or
  past the exit and all four raise timers complete.
- Status methods expose task results, the latched fault, commanded axis position,
  active spindle RPM when fresh, and measured torque when valid.
  `acknowledge()` is an explicit recovery request; it does not resume a job.

Only one motion operation is accepted at a time. The fixed legacy hole patterns
and automatic end-to-end drilling/ejection loop are not part of the active
runtime. The original blocking routines are retained under `reference/`.

## Linear units and conversion checks

The C++ runtime is internal. External jobs, configuration and status use
[mm, mm/s and mm/s²](../docs/requirements.md#linear-units). The Ethernet
adapter converts at the boundary. `LPM/linear_units.h` provides checked
conversion helpers. Multiply mm by 1000 and round to the nearest integer µm.
Convert back by dividing by 1000. Halfway positions round away from zero.

- Drilling resolves part X through the latest homing anchor. The X offset is
  the tool's signed machine X from spindle 2. A part X outside the supplied
  length is rejected. Y/Z use their calibrated offsets. Convert the target to the
  nearest count using `targetUm × countsPerMm / 1000`. Both the requested
  and rounded Y/Z positions must fit the configured limits. Z start and stop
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
- Beam offsets use commanded X travel since a marker.
  The driver subtracts the marker before converting the difference to µm.
  Conversion failure during travel faults the operation. The final ejection
  target rounds toward the exit within the driver count range.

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

The controller selects one committed clamp layout per load. Reconfiguration is rejected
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
- Supply the fixed wheel positions, optional extra contact half-widths, margins
  and the worst time in ms from output command to completed travel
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
  frame, 450 mm sash and 500 mm door sash floors. Mullion requires an explicit
  positive minimum (350 mm in the square mullion layout). See [HMI validation](../hmi/README.md).
- Use `clampSpeedLimitUmPerSecond()` while tracking to inspect the cap for
  handoffs and unknown-length search. The absolute ceiling is 1,500 mm/s.

For measure-first loading, defer the infeed wheel until B1 measures the
trailing end and X stops. Resume normal eligibility checks at that point.
The first seating pause normally uses clamp 2 on rightward entry.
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
homed axes and waits for [all axes to settle](../docs/safety.md#e-stop-and-recovery-intent).
During this wait the machine sends `recovering:true` and refuses motion. It does
not restart the interrupted job. Other motor alerts are not automatically
cleared. This recovery sequence needs machine-specific verification.

The application state machines have bounded waits, but initial CCIO port
opening invokes Teknic's synchronous discovery routine before the loop.
Automatic rediscovery is disabled; a broken link latches a fault and currently
requires controller restart to rediscover.

## Machine Ethernet

The default `LPM` build uses ClearCore 1.7.1 and ArduinoJson 7.4.2. See
[API v1](../docs/ethernet-api.md) for request fields and reply ordering.
Its provisional static address is **192.168.50.20/24, TCP 5000** with no
gateway, DNS or authentication. Use an isolated machine switch and confirm
address availability. The separate passive TCP sketch uses the same address.

**Configuration transfer.** The NUC owns persistent settings. Use the
[API v1 schema and handoff](../docs/ethernet-api.md#machine-configuration-transfer)
to send a full image after reboot. `configStatus` reports the overall and
physical revisions and commissioning state. The older `configure` still
updates operator settings only. [ConfigTransfer](LPM/config_transfer.h)
stages one ordered transaction in RAM. Validate all axes, drive calibrations
and layouts before atomically activating an approved revision.

**Motion remains locked in this build.** No local `CalibrationReview`
function is installed. A valid first image can be stored with
`commissioned:false`. Startup still returns `NOT_CONFIGURED`.
The local review must check the exact proposed calibration, allowed outputs,
timing and engineering bounds against independent commissioning evidence.
Only host tests supply synthetic approval. Never use that approval or
the test fixture on the machine.

- Transfer up to eight material/cut layouts with corrected tip positions
  and per-wheel insets. Loading selects by profile and both signed cuts.
  Independent measurement remains mandatory. The HMI must discard cached
  load IDs and pending requests across a reboot.
- Supply separate spindle XYZ offsets and signed tool Z corrections.
  Ordinary axis torque limits apply until cutting feed is actually issued.
  Each axis uses its independent drilling band and delay through that move,
  then switches back for retraction.
- Set verified axis limits, park and clearance, motion and seek deadlines,
  load speed, braking margins, tool data, pressure, clamp rules and feedback.
  `motionTimeoutMs` bounds each startup, stock measurement, end search,
  move, jog, drilling cycle through retract and ejection. Waiting for
  beam 1 uses `loadingTimeoutMs` and restarts the operation budget.
  Recovery and individual motor moves also use the motion timeout.
  X feed has no absolute position limits. Verify stock length, clamp
  support, exit clearance and beam order independently.
- `maxJogUmPerSecond` defaults to zero. Jog uses a finite axis target and a
  500 ms lease. Refresh well before expiry. Manual motion and test spindle
  operation require an unloaded machine with clear beams. The explicit
  [test jog](../docs/ethernet-api.md#standalone-spindle-test-jog) permits
  a hold with an already running standalone spindle. It cannot start one.
- A positive verified per-tool `coastTimeMs` below the operation timeout is required
  for spindle commands and drilling. It bounds the wait after disabling a
  drive before repositioning or switching tools. Verify the worst case on
  each tool. Set `spindleTestVerified`, `reverseSpindleVerified` and
  `indicatorsVerified` only after checking the respective outputs.
- `getPosition` reports the current step reference. A12 still gates motion
  using millivolts. An approved pressure curve adds a second threshold.
  Display filtering averages up to five samples. The interlock checks each raw reading
  and requires sustained recovery as described in [safety](../docs/safety.md).
  `pressurePsi` stays null outside the curve or without calibration. Status
  indicators sample CCIO commanded outputs. The [mast API](../docs/ethernet-api.md#mast-pulse-patterns)
  delegates independent patterns and timed beeps to CCIO. Stop or replace
  only the named channel. Faults cancel red pulses and force steady red.
  Patterns survive TCP disconnects. Stop active patterns and turn steady
  lamps off before changing configuration.
- [Cancel during drilling](../docs/ethernet-api.md#cancel-and-loaded-stock)
  completes the accepted hole under supervision, disables the spindle and
  holds the load for explicit Eject. Pause remains resumable.
- [Motion preview](../docs/ethernet-api.md#optional-motion-preview) and
  clamp and beam status use the existing nonblocking session. Clamp values
  report valve commands. X/Z preview describes commanded movement only.
- See [network interruptions](../docs/safety.md#ethernet-interruptions)
  before testing disconnects, acknowledgment or spindle retention.

## Read-only Ethernet bench

Build `LPM_Ethernet` separately with ClearCore 1.7.1 and ArduinoJson 7.4.2.
See the [bench endpoint](../docs/ethernet-api.md#read-only-clearcore-bench-endpoint)
for IP settings, limitations and outstanding hardware checks. The host test
exercises the same session code without networking or hardware. Adjust the
ArduinoJson include path for your installation. On macOS the SDK include
path below selects the installed C++ headers.

```sh
arduino-cli compile --fqbn ClearCore:sam:clearcore controller/LPM_Ethernet
c++ -std=c++11 -nostdinc++ -isystem "$(xcrun --show-sdk-path)/usr/include/c++/v1" \
  -I"$HOME/Documents/Arduino/libraries/ArduinoJson/src" \
  controller/tests/ethernet_session.cpp -o /tmp/lpm-session
/tmp/lpm-session
```

## Tests and build

Run host tests from the repository root:

```sh
for test in controller/tests/*_test.cpp; do
  if [ "$test" = controller/tests/pneumatic_test.cpp ]; then continue; fi  # ArduinoJson suite below
  name=$(basename "$test" .cpp)
  c++ -std=c++11 -Wall -Wextra -pedantic -Icontroller/tests/fakes "$test" -o "/tmp/$name"
  "/tmp/$name"
done
```

Build the machine session and fake TCP integration suite with ArduinoJson.
This example uses the macOS SDK. On other platforms use the standard C++
include path and adjust the ArduinoJson source path.

```sh
c++ -std=c++11 -Wall -Wextra -Werror -pedantic -nostdinc++ \
  -isystem "$(xcrun --show-sdk-path)/usr/include/c++/v1" \
  -I"$HOME/Documents/Arduino/libraries/ArduinoJson/src" -Icontroller/tests/fakes \
  controller/tests/pneumatic_test.cpp -o /tmp/lpm-pneumatic
/tmp/lpm-pneumatic
c++ -std=c++11 -Wall -Wextra -Werror -pedantic -nostdinc++ \
  -isystem "$(xcrun --show-sdk-path)/usr/include/c++/v1" \
  -I"$HOME/Documents/Arduino/libraries/ArduinoJson/src" -Icontroller/tests/fakes \
  controller/tests/machine_api.cpp -o /tmp/lpm-machine-api
/tmp/lpm-machine-api > /tmp/lpm-machine-api.ndjson
PYTHONPATH=. python3 controller/tests/check_v1.py < /tmp/lpm-machine-api.ndjson
python3 -m unittest discover -s simulator/tests -t .
```

`machine_api.cpp` exercises v1 requests against the runtime, including
position polling, two-stage replies, lineal measurement, both references,
drilling, spindle retention, idle expiry, pause, recovery, ejection and
transport backpressure. Run from the repository root so the test can
read [synthetic-config.ndjson](tests/synthetic-config.ndjson). It tests
ordered transfer, failed replacement, locked startup and separate feed
torque limits. The fake TCP layer cannot verify the vendor stack.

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

### Startup references and calibration

The machine draft allows 15 s per motor startup phase. Drive roller edge
is Y zero and support roller tops are Z zero. Startup assigns Z at motor
home and moves directly to the [shared park](../docs/ethernet-api.md#meaning-and-validation).
Loading, end finding, pre-hole positioning and ejection use this same park.
All three spindle and cutter corrections count. Hole completion remains
the selected cutter's return to its requested start height.

The [offline touch-off wizard](../docs/tool-touch-off.md) rehearses measured
square stock, bounded increments and radius compensation. The stock build
has no installed-machine TouchReview. Loaded motion for calibration remains
disabled. No automatic torque contact sensing or live offset writes.

### Forward geometry and reference lineal

The draft selects [automatic forward planning](../docs/ethernet-api.md#forward-geometry)
with `forwardBeamOffsetMm` zero. Both fine passes set motor X to the
[leading tip](../docs/ethernet-api.md#leading-tip-x-reference). Review
[continuous feed](../docs/machine-config.md#continuous-x-feed) before commissioning. A square load can capture beam spacing and X travel
without additional moves. Follow the [reference procedure](../docs/machine-config.md#reference-lineal-procedure)
to calculate a proposal offline. Do not use the corrected production
length in place of the independent B1 travel reading.

[Profile heights](../docs/ethernet-api.md#profile-heights) are part of the
layout records. Read both dimensions from configStatus or configCommit and
submit edits as a new complete configuration. The current draft uses projected
beam events. Check the [nominal tip coordinates](../docs/machine-config.md#forward-homing-and-square-reference-passes)
against the actual profiles before commissioning.
