# LPM Ethernet API v1

The Qt HMI runs the job. The controller runs one operation at a time, owns the
machine state and checks every request. The original commands are implemented by the
[local simulator](../simulator/README.md) and the
[main ClearCore sketch](../controller/README.md#machine-ethernet). Motion, timings, wiring and all recovery
rules are provisional until hardware review and machine tests.

## Connect and try it

Run `python3 -m simulator` from the repository root. Connect one TCP client
to `127.0.0.1:5000`. The server sends a status snapshot on connection and
once per second thereafter. The same connection carries commands and replies.
There is no subscription step. Use `python3 -m simulator.demo` in another
terminal to run the following example against the default 2,000 mm fixture.

Send these lines **one at a time**. Wait for each matching final result.
Use the actual load ID in place of 1. The example assumes a fresh simulator.

```json
{"v":1,"id":1,"cmd":"configure","revision":1,"lengthToleranceMm":1,"spindleIdleMs":10000}
{"v":1,"id":2,"cmd":"startup"}
{"v":1,"id":3,"cmd":"loadAndMeasure","profile":"frame","leadingAngleDeg":45,"trailingAngleDeg":-45}
{"v":1,"id":4,"cmd":"getPosition"}
{"v":1,"id":5,"cmd":"drill","loadId":1,"expectedLengthMm":2000,"tool":2,"xMm":250,"yMm":32.5,"zStartMm":5,"zStopMm":22,"spindleRpm":18000,"feedMmPerSec":12}
{"v":1,"id":6,"cmd":"eject","loadId":1}
```

For a 2,000 mm job, **skip line 5** if the measurement differs by more
than 1 mm. Show the operator the requested length, measurement, difference
and configured tolerance. Wait for the operator to press Eject before line 6.
An invalid measurement or lost tracking requires recovery, not ordinary ejection.

## ClearCore machine endpoint

The main build serves v1 on provisional `192.168.50.20:5000` on the isolated
machine switch. It identifies itself with `source` set to `clearcore`. Only
the separate bench endpoint sets `readOnly` to true. The machine build
initializes outputs, including laser emitters. Do not use it as a passive test.

Use [machine configuration transfer](#machine-configuration-transfer) for
physical settings. The original `configure` applies only operator settings.
The main build accepts transfer testing with motion locked. The read-only
bench sketch does not implement the extension.
The HMI must check the returned measurement before submitting a hole.

On hardware, unavailable pressure and stale feedback are null. Fault strings
may identify a local cause such as `MOTOR`, `TORQUE`, `CLAMP`, `CCIO_LINK`,
`CONFIGURATION`, `SPINDLE_DRIVE`, `SPINDLE_SPEED`, `SPINDLE_SPINUP` or
`SPINDLE_FEEDBACK`. Display the cause and respect `recoveryRequired`.
An interrupted stock operation can leave material on the machine with no
load ID. After connection loss a paused load needs operator Resume or Eject.
Cancel cannot authorize another hole. See [recovery](safety.md#ethernet-interruptions).

## Read-only ClearCore bench endpoint

The separate [Arduino sketch](../controller/LPM_Ethernet/LPM_Ethernet.ino)
implements a subset for testing the HMI connection. Its provisional static
endpoint is `192.168.50.20:5000` on an isolated /24 bench network. No gateway,
DNS or authentication. Confirm address availability before bench use.
The production LPM sketch remains separate.

- Expect `source: "clearcore"`, `readOnly: true`, `state: "unconfigured"`.
  Disable machine controls. The sketch only reads IO3 (provisional active-low
  E-stop). It publishes the input on connection, on change and every second
  from the last snapshot. It has no fault supervisor or recovery sequence.
  Disabled axes and false indicators describe the sketch's commands only.
  Pressure, RPM, torque, axis and stock positions are unavailable (null).
- Send line 4 above for a live poll. Expect complete with null positions
  and a fresh 32-bit uptime in ms, wrapping modulo 2^32. Other command
  names return READ_ONLY. Use flat JSON with literal ASCII strings and
  unescaped names for this subset. The bench parser is for diagnostics only.
- A disconnect, oversized request, serialization failure, failed write or
  stalled transmission discards the session. Reconnect for a fresh snapshot.
  The sketch never commands motion, spindle, CCIO or indicators. No action
  is resumed. The hardwired E-stop and safety relay remain independent.
- For isolated bench verification check IO3 polarity against verified wiring,
  first and periodic snapshots, fragmented polls, BUSY for a second client,
  reconnect after cable removal and rejection of startup. Verify no machine
  outputs are commanded. Hardware verification is outstanding. Measure loop
  latency under backpressure before integrating with motion. The installed
  ClearCore 1.7.1 Send implementation can wait up to 5 ms on its send queue.

## Firmware version reporting

Read the initial status on connection. Every following status repeats these
top-level fields, including faults and reconnects. Example development build:

    "v": 1, "source": "clearcore",
    "firmwareVersion": "0.0.0-dev",
    "firmwareBuild": "local-Dec 27 2026-10:15:00",
    "configSchemaVersion": 2

- `v` is the active Ethernet protocol version. No separate query or negotiation.
- `firmwareVersion` is the application version string. `firmwareBuild` is
  an opaque build identifier. The development fallback uses compiler-local
  date/time and is neither a unique source identifier nor a release.
- `configSchemaVersion` is the supported transfer schema, independent of
  the applied revision, configuration approval and homing. Read-only bench
  endpoints report null. Simulators report null for both firmware strings
  and identify themselves with source simulator.
- Older endpoints may omit all three fields. Display unknown and discard
  earlier identity on disconnect. Keep monitoring available. Do not infer
  update compatibility from missing values, a local build or version ordering.
  Match the release's declared API/schema requirements and check individual
  capabilities via configStatus. Never infer permission to move from a version.

## Commissioning diagnostics v1

Receive-only extension. Available in the simulator with `--bench` or
`--diagnostics`. The Ethernet mast commissioning build publishes this object. Qt rendering is pending. See
[commissioning checklist](commissioning.md). No new commands. Append this
optional member to the existing initial, periodic and event status frames.
The nested version identifies the sample layout independently of API v1.

    "diagnostics": {
      "v": 1,
      "estopInput": true,
      "pressureMv": 4500,
      "ccioCount": 2,
      "ccioLink": true,
      "spindleAlarmInput": [false, false, null],
      "motorEnabled": [false, false, false],
      "motorAlert": [null, null, null],
      "hlfbAsserted": [null, null, null]
    }

Use top-level sampleTimeMs for the snapshot. In v1 include all listed
members. Unavailable, invalid or stale samples use null individually.
Missing object or unsupported version means no extended display. Clear
cached readings on disconnect, stale link or loss of a field. Consumers
ignore unknown additional keys. Preserve the 4096-byte frame limit.

| Field | Interpretation |
| --- | --- |
| estopInput | Boolean IO3 digitalRead value before application inversion. Display beside interpreted top-level estop. Polarity provisional. |
| pressureMv | Nonnegative integer A12 millivolts before calibration. Use top-level pressurePsi only when available. |
| ccioCount | Nonnegative integer count at last discovery, zero if none discovered, null before discovery. |
| ccioLink | Boolean current link health. A historical count does not imply live communication. |
| spindleAlarmInput | Three logical digitalRead booleans, S1–S3. No assumption about drive alarm polarity. |
| motorEnabled | Three requested enable booleans, X/Y/Z. No implication of drive readiness. |
| motorAlert | Three drive alert booleans, X/Y/Z. |
| hlfbAsserted | Three bools in X/Y/Z order for asserted/deasserted HLFB. Unknown or PWM-only samples use null. |

Reuse top-level beamBlocked, clampCommandedDown, spindleRpm, axes,
indicator, fault and recoveryRequired. Keep all existing masking rules.
The publisher reads already available inputs and cached state. It must
never pulse outputs, enable drives, start emitters, reset alerts or initiate
discovery in response to a connection. The readOnly flag describes the
endpoint. It is independent of diagnostics availability. A monitor cannot
change the firmware's power-up behavior. No automatic fault acknowledgement.
Verify polarity, mapping, freshness and actual timing separately.

## Wire format

- One UTF-8 JSON object per line. Send LF. Accept CRLF. TCP reads can contain
  part of a line or several lines. Preserve partial data between reads.
  Limit requests to 512 bytes including the terminator, replies to 4,096.
  Send compact JSON. Do not send duplicate keys, non-finite numbers, extra
  fields, boolean numbers or numeric strings. Commands are case sensitive.
- Each request has integer `v: 1`, a positive integer `id` through 2147483647
  and a `cmd`. Use increasing IDs per connection, including for polls. Start
  over on a new connection. Rejected requests with valid envelopes consume
  their ID. IDs correlate replies. They do not grant permission to retry.
- Each reply echoes `v` and `id`. A short request returns `complete` directly.
  Longer work returns `accepted` immediately and then one final result while
  connected. Finals are `complete`, `rejected` (never started), `cancelled` or
  `failed`. Non-success finals carry a machine-readable `reason`. Never
  start the next hole on `accepted`. Status and replies can interleave.
- Status uses `type: "status"` with no request ID. For a fault, an immediate
  extra snapshot accompanies the failed operation. The 1 Hz schedule continues.
  No history replay. After reconnect, inspect current state and load ID.
- Malformed JSON or a bad envelope can return `id: null`. An overlong line
  or a stalled reader closes the connection. A second connection gets
  `BUSY` and closes. Never transfer control to a second concurrent client.
- Use [external units](requirements.md#linear-units) and send unrounded values.
  Durations and sample times are integer ms. Sample time is controller uptime
  at sampling, not wall clock or camera time. ClearCore timestamps wrap modulo 2^32.
  Use unsigned elapsed time. The controller converts geometry to integer
  µm at ingress. Never send raw motor counts.

Example replies for a successful measurement and an early drill request:

```json
{"v":1,"id":3,"result":"accepted"}
{"v":1,"id":3,"result":"complete","loadId":1,"measuredLengthMm":2000.0}
{"v":1,"id":5,"result":"rejected","reason":"NO_LOAD"}
```

### Operator pause

Send `{"v":1,"id":42,"cmd":"pause"}` on press. Stop submitting new
actions immediately. One action is one accepted motion request. A drill
includes positioning, feed and Z retraction to its start height. Loading
includes waiting for stock and measuring it, subject to existing timeouts.
Ejection runs to completion. Pause does not interrupt a finite action.

For a running action, the controller returns `accepted` for Pause and sets
`pausePending`. On success it completes the action with its normal fields,
then completes Pause. The resulting state is `paused`, with spindle enable
off. For example, when request 41 is a drill, the replies are

```json
{"v":1,"id":42,"result":"accepted"}
{"v":1,"id":41,"result":"complete"}
{"v":1,"id":42,"result":"complete"}
```

A jog or standalone spindle test has no programmed endpoint. Pause ends
it immediately and returns `complete`. Resume does not restart either.
A fault fails both outstanding requests. The independent physical E-stop
and local faults take precedence over any pending action.
See [safety notes](safety.md#ethernet-interruptions).

### Empty loading timeout

ClearCore holds an empty feed when the initial beam 1 wait expires.
It stops X and immediately reports `state="paused"`, `phase="awaitStock"`,
the original `activeId`, null `loadId` and no fault. Keep the original
`loadAndMeasure` pending. A pending operator Pause completes on this hold.
Display **Resume will restart feed wheels**. Do not issue an automatic retry.

On that same connection, operator `resume` returns `complete` and restarts
the empty-path checks and feed with the same profile and cuts and a fresh
loading window. Require all beams clear, axes ready, adequate pressure and
normal interlocks. A blocked path gives CAUSE_ACTIVE. Successful measurement
completes the original load ID with the usual fields. Repeated timeouts hold
again. Cancel closes the request as cancelled without a motion fault.
A disconnect while already held discards the retry and request ID. After
reconnect the machine remains paused with null phase and activeId. Resume
then only clears the hold and the operator must request a new load.

### Standalone spindle test jog

ClearCore accepts optional boolean `spindleTest` on `jogStart`. The default
is false. Only use true for an explicit unloaded test, on every lease
refresh. A separately requested standalone spindle must already be enabled
and reporting fresh in-band RPM. No spindle start, retune, tool switch,
fixed move or guided touch-off is allowed during this hold. Normal jog
limits and the 500 ms lease apply. Stopping either command ends both,
including on lease expiry, spindle idle expiry, Pause, cancel, disconnect
or fault. Resume never restores the test. The simulator models readiness after its synthetic spin-up interval.
Qt uses dedicated test controls and requires the advertised spindle test jog feature.

### Square-stick touch-off (ClearCore extension)

Use a dedicated `loadAndMeasure` with both signed angles zero and a reviewed
square layout. Confirm the actual test stick has square ends. For one
operator-requested increment, extend a relative `move` with both `loadId`
and `tool`. Require `axis`, nonzero `deltaMm` and positive `speedMmPerSec`.
The tool number identifies the cutter for clearance review only. Never issue
a spindle command. The controller responds `accepted`, then `complete`.
Wait for completion and request `getPosition` for each operator-confirmed
touch. Use the tracked tip for X and commanded Y/Z coordinates in mm.

Require an unused measured load, normal interlocks, stopped drives after
coast, seated supports and a locally reviewed incremental path. The stock
build has no approval callback and rejects these moves with NOT_CONFIGURED.
Neither ordinary manual moves nor test jogs acquire loaded motion privileges.
The first approved increment reserves the load for calibration until ejection
or tracking loss. Do not drill or re-reference it. Operator Pause holds after
one increment. Interrupting a step by Cancel, fault or disconnect invalidates
tracking. No automatic repeat, torque search or live offset write.
See [touch-off workflow](tool-touch-off.md). The simulator accepts synthetic steps up to 1 mm at 1 mm/s by default. Qt captures two operator-confirmed touches per axis for offline review.

### Cancel and loaded stock

Both endpoints treat Cancel during an accepted drill as **finish this hole and
end the job**. Immediately stop scheduling new holes in the HMI. Return
`accepted` for Cancel. While `cancelPending` is true, finish the accepted
cycle through retraction to its requested Z start, subject to all local
interlocks. Disable the spindle, retain the measured load and enter an
eject-only hold. Send `complete` for the drill, any previously accepted Pause,
then Cancel, in that order. Count the hole once. Do not queue another one.
Duplicate Cancel during this interval returns BUSY. Faults fail outstanding
requests and invalidate tracking. Link loss keeps a pending cancellation
in force. Reconnect using fresh status without replaying old requests.

Both endpoints support Cancel after an operator Pause with measured stock
at rest. Both also accept it between holes and disables a retained
spindle. Keep the load ID and report `ejectRequired:true` until ejection or
tracking loss. Reject production, Resume and manual motion with EJECT_REQUIRED.
Position, status, indicators and applicable fault handling remain available.
Eject requires an explicit request and retains normal Pause and fault handling.

After a disconnect hold without a prior Cancel, Cancel returns PAUSED.
Resume or Eject explicitly. During an empty retry use the rules above.
Cancel during active loading, end finding, ejection or a loaded touch-off
increment closes outstanding requests and latches INTERRUPTED, discarding
tracking. ClearCore also interrupts startup. Local faults take priority.

### Servo recovery on ClearCore and the simulator

An `acknowledge` completion means the controller accepted recovery. It may
re-enable servos and cause motion. During return to position, status has
`recovering:true`, `state:"paused"`, `homed:false`, null positions and no
active request. The axis state moving indicates possible recovery motion,
including the enabling interval. Issue no Resume, startup or positioning
commands. They return BUSY. Wait for a fresh status with recovery finished,
no fault and homed true. No job or stock reference is restored. A reboot
requires configuration and startup. See [recovery criteria](safety.md#e-stop-and-recovery-intent).

### Which responses to expect

| Command | Successful results |
| --- | --- |
| configure | complete with revision |
| configBegin, configSet, configAbort, configCommit, configStatus | complete, see [machine configuration transfer](#machine-configuration-transfer) |
| getPosition | complete with the position fields below |
| startup, move, eject, drill | accepted, then complete |
| loadAndMeasure, findEnd | accepted, then complete with loadId and measuredLengthMm |
| pause during a finite action | accepted, then complete after the action completes |
| cancel during drill | accepted, then complete after the drill and any Pause |
| pause at rest, during jog or spindle test, resume, other cancel, acknowledge, spindle, indicator, jogStart, jogStop | complete |

For an output request, complete means the controller applied the request.
A mast pattern, timed beep or leased jog can remain active. A jog refresh gets its own
reply. A rejected request has no later completion. Physical standstill requires
independent verification. An ordinary cancellation closes pending
requests with cancelled and reason CANCEL before completing the cancel request.

## Machine configuration transfer

**API v1 extension, configuration schema 2.** Implemented in the main
ClearCore sketch and loopback simulator. The simulator validates the
transaction and synthetic limits. It does not certify controller-specific
driver bounds, swept volumes, pressure calibration or clamp coverage. Existing commands and periodic status fields
remain unchanged. The NUC stores the persistent calibration, verification
evidence and revisions. ClearCore keeps only RAM copies. No machine
fingerprint, SD file or automatic restart.

### Optional controls

A successful `configStatus` or `configCommit` can include a `features`
object with boolean `spindleTestJog`, `mastPulse`, `touchOff`, `profileHeights`, `leadingTipX`, `continuousX`, `trackedEject` and `expectedLoadLength` keys.
Omitted flags disable the respective Qt controls. These flags identify
available protocols only. Commissioning, local path review, machine state,
configured limits and interlocks still apply. A ClearCore build without a
local touch review callback reports `touchOff:false`.

### HMI sequence and replies

1. On connect, read the initial status and issue `configStatus`. On
   `UNKNOWN_COMMAND` the peer lacks this extension. Keep machine controls
   unavailable. The original simulator demo can still use `configure`.
2. If both revisions match the HMI's saved state, inspect commissioning,
   homing, faults and any loaded job. Never start a transfer merely because
   a socket reconnected. After a controller reboot both revisions are null.
3. Start with an idle, unloaded machine, beams clear, lamps and buzzer off,
   spindle off and coast wait complete. Send the records below **one at a
   time**, waiting for the matching reply. Keep processing asynchronous
   status. Every line including LF must fit 512 UTF-8 bytes. Use compact
   JSON and a fresh increasing request ID even on retries.
4. Require `configCommit` success, the expected revisions and
   `commissioned:true` before offering a separate operator startup.
   A new commit clears homing readiness. Configuration never starts motion.
   The checked-in machine build has no local calibration approval policy.
   It can validate and retain a complete image with `commissioned:false`
   for integration tests. It rejects startup with `NOT_CONFIGURED`.
   A network field cannot grant commissioning approval.
5. On a lost commit reply, reconnect and query `configStatus`. If the
   physical revision did not change, start again from the beginning.
   Never reuse a revision for different saved data. Restore an older backup
   by sending it as a new revision. Revisions identify changes, not content
   integrity or machine identity.

| Command | Required fields beyond v, id, cmd | Success |
| --- | --- | --- |
| configStatus | none | complete with revision, physicalRevision and commissioned |
| configBegin | revision, schemaVersion, layoutCount, pressurePointCount | complete |
| configSet | revision, seq, section and exact section fields below | complete for this staged record |
| configCommit | revision | complete with revision, physicalRevision and commissioned |
| configAbort | revision | complete, discard staged records |

All commands are synchronous with one `complete` or `rejected` reply.
`revision` on begin is an integer 1–2147483647 greater than the latest
applied revision. Use it on every record, commit and abort. `schemaVersion`
is integer 2. `layoutCount` is 1–8. Point counts are 0 or 2–8.
`seq` starts at 1 for the first set and increments by one per successful set
across all sections. It is independent of the TCP request ID.
`revision` in replies equals periodic `configuredRevision`.
`physicalRevision` names the last committed machine image. Each is null
until applied. The original `configure` updates only operator settings and
the overall revision, leaving the physical revision and approval unchanged.

Example opening on a fresh controller, followed by the first section:

```json
{"v":1,"id":1,"cmd":"configStatus"}
{"v":1,"id":1,"result":"complete","revision":null,"physicalRevision":null,"commissioned":false}
{"v":1,"id":2,"cmd":"configBegin","revision":2,"schemaVersion":2,"layoutCount":2,"pressurePointCount":3}
{"v":1,"id":2,"result":"complete"}
{"v":1,"id":3,"cmd":"configSet","revision":2,"seq":1,"section":"general","lengthToleranceMm":1,"spindleIdleMs":10000,"motionTimeoutMs":30000,"maxFeedMmPerSec":10,"fullScaleCurrentMa":20,"minimumPressureMv":4500,"minimumPressurePsi":30,"enableIndicators":true,"enableSpindleTest":true}
{"v":1,"id":3,"result":"complete"}
```

The [annotated JSONC example](../controller/machine-config.example.jsonc)
explains each field at its first occurrence in a section. Use the notes for
HMI help text. Send individual JSON records without comments or array brackets.
The [complete synthetic request sequence](../controller/tests/synthetic-config.ndjson)
covers two layouts and both calibration tables. **Host tests only.** Its
coordinates, timings, limits and alarm polarities belong to fake devices.

### Required configSet records in transmission order

Fields are required except for the [layout alternatives](#profile-heights) below. Omit no records except tables with count zero.
Reject unknown fields, nulls, numeric strings, duplicate keys and non-finite
numbers. Durations, IDs, indexes, counts of records, RPM, mV, direction sign,
mask and RPM tolerance are integers. Enable flags, alarm polarity and reverse
permission are JSON booleans. Other quantities are numbers. Use mm, mm/s,
mm/s², signed degrees from square, milliseconds, mA, mV, psi and percent.
The controller rounds linear quantities to integer µm, angles to millidegrees,
current to µA and pressure to thousandths of a psi. Halfway values round
away from zero. Keep the calibrated counts per mm as a positive scale.
Never transfer motor step positions.

| Order | section | Fields after revision, seq, section |
| --- | --- | --- |
| 1 | general | lengthToleranceMm, spindleIdleMs, motionTimeoutMs, maxFeedMmPerSec, fullScaleCurrentMa, minimumPressureMv, minimumPressurePsi, enableIndicators, enableSpindleTest |
| 2 | startup | yHomeOffsetMm, zHomeOffsetMm, zParkMm, zClearanceMm, startupTimeoutMs |
| 3 | forward | loadingVelocityMmPerSec, forwardSlowVelocityMmPerSec, fineVelocityMmPerSec, backoffMm, backoffVelocityMmPerSec, forwardBeamOffsetMm, loadingTimeoutMs |
| 4 | reverse | reverseStartMm, reverseFastVelocityMmPerSec, reverseSlowVelocityMmPerSec, reverseBeamOffsetMm, homingTimeoutMs |
| 5 | eject | ejectVelocityMmPerSec, ejectReleaseVelocityMmPerSec, ejectReleaseMarginMm, ejectTimeoutMs (see [tracked ejection](#tracked-ejection) for legacy form) |
| 6 | geometry | drive1Xmm, drive2Xmm, drive3Xmm, drive4Xmm, beam1Xmm, beam1Zmm, beam2Xmm, beam2Zmm, beam3Xmm, beam3Zmm |
| 7 | clamps | linealDirection, exitXmm, uncertaintyMm, maxTickMs |
| 8–10 | axis | axis, countsPerMm, minPositionMm (Y/Z), maxPositionMm (Y/Z), maxVelocityMmPerSec, maxAccelerationMmPerSec2, estopDecelerationMmPerSec2, maxJogVelocityMmPerSec, minTorquePct, maxTorquePct, torqueFaultDelayMs, drillMinTorquePct, drillMaxTorquePct, drillTorqueFaultDelayMs |
| 11–14 | wheel | wheel, xMm, raiseTimeMs, lowerTimeMs, [halfFootprintMm], safetyMarginMm |
| Next, per tool | tool | tool, offsetXmm, offsetYmm, offsetZmm, toolLengthOffsetMm, minRpm, maxRpm, maxFeedMmPerSec, rpmTolerancePct, spinupTimeoutMs, rpmFaultDelayMs, feedbackTimeoutMs, coastTimeMs, alarmActiveHigh, reverseAllowed, speedPointCount |
| Immediately after its tool | speedPoint | tool, rpm, outputMa |
| After all three tools | pressurePoint | inputMv, pressurePsi |
| Last | layout | profile, heightMm, [overallHeightMm], minLengthMm, maxLengthMm, requiredDrillMask, leadingAngleDeg, trailingAngleDeg, lead1Mm, lead2Mm, lead3Mm, lead4Mm, tail1Mm, tail2Mm, tail3Mm, tail4Mm, [leadingAtBeam1Mm, trailingAtBeam1Mm, leadingAtBeam3Mm, trailingAtBeam2Mm] |

Send axes in lowercase x, y, z order, wheels 1 through 4, tools 1 through
3, each followed by its own declared points. Then send the declared pressure
points followed by all declared layouts. Total sets = 17 + sum of speed
point counts + pressurePointCount + layoutCount. The sample has 25 sets.
For the sample file's ID sequence, the final exchange on the stock build is:

```json
{"v":1,"id":27,"cmd":"configCommit","revision":2}
{"v":1,"id":27,"result":"complete","commissioned":false,"physicalRevision":2,"revision":2}
```

### Meaning and validation

All machine values are provisional until independently verified. Positive
durations are at most 2147483647 ms. Distances have an encoding bound of
±1,000,000 mm and must also fit calibrated motor and travel bounds where
used. Positive speeds and accelerations start at 0.001 and must yield a
representable driver command. Zero jog limit disables jogging on that axis.

- **General.** Tolerance 0–100 mm, spindle idle 1–600000 ms. Send 1 mm and
  10000 ms for the original defaults. Motion timeout bounds the operation except while awaiting beam 1.
  It restarts on acquisition. Feed ceiling cannot exceed Z maximum speed. Full-scale current
  is 0.001–20 mA. A12 must exceed the raw cutoff (1–9900 mV) even with a
  calibrated curve. With zero pressure points send minimumPressurePsi = 0
  and report null psi. Otherwise send positive minimum psi and increasing
  pairs of 0–10000 mV and nonnegative psi. The threshold must be in the
  calibrated interval below its upper endpoint. Require both cutoffs and
  reject samples outside the curve. No pressure fault delay.
  Allow 100 mV and 1 psi of headroom to the curve maximum for initial
  readiness and recovery. Both margins must hold for 100 ms (raw only
  without a curve). Sampling gaps over 25 ms restart qualification.
- **Startup and end finding.** Travel by yHomeOffsetMm from motor home
  to Y zero at the drive roller edge. Roller tops define Z zero. At motor
  home set Z to the negative of zHomeOffsetMm and move directly to park.
  Keep both schema 2 fields for one shared park. Take the minimum of
  negative zParkMm and every installed tool’s zClearanceMm + offsetZmm +
  toolLengthOffsetMm. Require zClearanceMm ≤ −5. Round toward retraction
  and check the resulting step against Z limits. The machine draft uses −5
  for both settings. Startup phase timeout exceeds 2000 ms (draft 15000 ms). Homing phase timeout exceeds
  500 ms and applies to both ends. Send `loadingTimeoutMs` in 1–60000 ms, normally
  60000. Start at acceptance of `loadAndMeasure` and stop timing when
  beam 1 acquires stock. Parking, feed speed limits and interlocks still apply.
  While seeking stock, beam 2 or 3 blocked before or in the same sample
  as beam 1 faults with `BEAM_ORDER`. Empty seek expiry enters the [retry hold](#empty-loading-timeout). Other motion timeouts remain faults.
  Both ends share the three settings in `forward`. Move by negative
  `backoffMm` at positive `backoffVelocityMmPerSec`, then creep forward at
  positive `fineVelocityMmPerSec`. Slow speeds must not exceed seek/fast
  speeds. Beam travel offsets are nonnegative. References and reverse
  start are signed X step-reference coordinates expressed in mm.
- **Ejection.** Require measured length and a valid reference. Place
  `exitXmm` beyond the last drive and corrected beam 2 checkpoint plus
  uncertainty in feed direction. See [tracked ejection](#tracked-ejection).
- **Axes.** Y/Z minimum below maximum. X speed ≤1500 mm/s. Jog speed ≤axis
  maximum. Both torque bands are inclusive signed percentages in
  [−100,100] with minimum ≤maximum and independent positive delays.
  Use the drilling band on **each axis only during the issued cutting
  feed**. Use the ordinary band for approach, retract, positioning,
  homing, ejection and manual motion. Restart the excursion timer on
  band changes or missing measurements. Static HLFB gives null torque.
  These software thresholds do not change drive settings.
- **Tools.** Keep spindle mounting offsets and signed tool-length
  compensation separate. Machine Z target = requested tip Z + offsetZmm
  + toolLengthOffsetMm, once for start, stop and retract. Apply the shared rule above for parking.
  Zero length correction means the reference tool. Do not send an
  unsigned protrusion without converting to the calibrated Z sign.
  Use positive minRpm ≤maxRpm. Current ceilings are 12000, 24000 and
  12000 RPM for tools 1–3. Tool feed ≤general feed. RPM tolerance 1–99%.
  Spin-up and feedback timeouts exceed 100 ms. Coast time is positive
  and below motion timeout. Alarm polarity is the logical ClearCore
  readout. Reverse is limited to approved standalone testing.
- **Speed calibration.** Zero points selects linear scaling from zero to
  full-scale current at maxRpm. Otherwise require strictly increasing RPM
  and current from (0,0) to maxRpm, never above full-scale current.
  Interpolate adjacent points linearly, truncating to whole µA. Pressure
  uses the same interpolation in thousandths of a psi. No extrapolation.
- **Geometry and clamps.** Drive positions increase left to right and
  beam 2 is higher than beam 3. Direction ±1 relates motor X to machine
  X. Use positive uncertainty and measured valve times. On ClearCore,
  omit `halfFootprintMm` when the positive safety margin includes hard
  wheel contact. If supplied, the positive half-width adds to the
  nonnegative margin. Older peers may still require the separate field. Each wheel uses the larger measured raise/lower time.
  That time plus the positive maximum loop interval must fit 60000 ms.
  Check wheel spacing, downstream exit, beam clearance and continuous
  handoff at the shortest supported length.
- **Layouts.** One record per distinct profile and signed cut pair. Use
  frame, sash, mullion or doorSash. Both angles lie in [−89.999,89.999]°.
  Require positive height and minimum length, maximum ≥minimum, frame
  minimum ≥400 mm, sash ≥450 mm and doorSash ≥500 mm. Mask 1–15 selects required seated
  wheels, bit 0 = wheel 1. Each lead/tail inset is the unsupported
  distance from that tip at the numbered wheel, ≥0 and below the minimum
  length. Beam fields give the **absolute machine X of the outer tip**
  at the named edge, including cut correction. heightMm is the clamp
  contact Z above the support rollers. A beam above this track can still
  intersect the profile. Match
  `loadAndMeasure` exactly to a supplied layout. Never substitute a
  nearby angle, interpolate unverified profiles or skip measurement.

### Profile heights

When `features.profileHeights` is true, read the top-level `profileHeights`
object in `configStatus` or a successful `configCommit`. It describes the
last committed physical revision, including a locked image. Before the first
commit it is empty. Only configured profiles appear. Example fragment

```json
{
  "profileHeights": {
    "frame": {"heightMm": 61, "overallHeightMm": 68.5},
    "mullion": {"heightMm": 52, "overallHeightMm": 77.7},
    "sash": {"heightMm": 52, "overallHeightMm": 79},
    "doorSash": {"heightMm": 69, "overallHeightMm": 94.4}
  }
}
```

Label `heightMm` **Clamp contact height** and `overallHeightMm` **Overall
height**. Both are measured from roller zero. Send edits through the normal
full schema 2 transfer with a new revision. Use identical heights in every
layout for a given profile. Require 0 < clamp height ≤ overall height and
all beam Z coordinates within [0, overall height] when the latter is supplied.
The NUC retains the settings across power cycles. Read back after commit.
Staging or rejecting an update does not change the previous readback.

- With both heights, omit all four beam event coordinates for straight cuts
  or send all four surveyed values. A partial set is invalid. The explicit
  set takes precedence and must be reviewed after geometry changes.
- For automatic projection use Xtip = Xbeam + (Ztip − Zbeam) tan θ.
  Positive slope puts the rightmost tip at overall height and the leftmost
  at roller zero. Negative slope reverses those heights. Lineal direction
  selects which tip enters first. Square cuts need no correction.
- Without overallHeightMm, send all four event coordinates as before.
  Readback reports the missing overall height as null. Never send null
  in configSet. For a peer without the feature, retain the legacy shape
  with explicit, verified events. Do not silently drop a height edit.

Clamp insets, timing and required support remain separate reviewed fields.
An outline cannot establish which part of a hollow profile breaks a beam.

### Tracked ejection

When `features.trackedEject` is true, send schema 2 section 5 as follows.
The existing `eject` request, load ID, phase and final reply are unchanged.

```json
{"v":1,"id":6,"cmd":"configSet","revision":1,"seq":5,"section":"eject","ejectVelocityMmPerSec":1200,"ejectReleaseVelocityMmPerSec":500,"ejectReleaseMarginMm":30,"ejectTimeoutMs":15000}
```

- Both velocities are ceilings. Require 0 < release ≤ fast ≤ X maximum.
  The clamp manager may lower either speed. The positive margin in mm
  is the minimum planned distance from release-speed attainment to
  estimated grip loss. The positive timeout in ms covers the whole eject
  task including clamp waits. The general operation timeout also applies.
- ClearCore uses measured length and tracked position to schedule the
  transition. It allows for the trailing cut, tracking uncertainty,
  count rounding, acceleration and loop timing. Start at release speed
  if there is insufficient room for fast feed or a miter lacks overall
  height. See [tuning](machine-config.md#ejection-tuning-goal).
- Beam 2 must be clear once the tracked tail passes its corrected
  crossing by the uncertainty allowance. No planned stop at this beam.
  A blocked checkpoint faults the operation. Require final commanded
  travel to `exitXmm` (draft +450 mm, clamps section), all beams clear
  and all clamp raise timers elapsed. Completion cannot confirm actual
  outfeed distance after the wheels lose grip.

Earlier schema 2 records with `ejectAdvanceVelocityMmPerSec` instead of
the two release fields keep the stop and clearance check at beam 2.
Do not mix forms. If the flag is absent, keep existing legacy settings
or report tracked ejection unavailable. Never silently discard the margin.

### Leading tip X reference

With `features.leadingTipX` true, omit `forwardReferenceMm` and
`reverseReferenceMm` in schema 2. ClearCore accepts and range-checks
these retired numeric keys from older senders but ignores their values.
A peer without
this flag may still require both fields and use a different coordinate
system. Do not assume it supports the revised draft.

On each accepted fine edge ClearCore sets commanded X to the leading tip
in machine coordinates, rounded to the nearest X step. Forward uses
`leadingAtBeam3Mm`. Reverse uses `trailingAtBeam2Mm + linealDirection ×
trackedLengthMm`, using the tracked length for this load. Both events
include the profile and cut correction. For a square 1000 mm stick fed
rightward with both beams at +37 mm the respective readings are +37 and
+1037 mm. A reference reset adds no travel. Hole X remains a distance
from the leading tip. Before the first reference, raw motor X alone
cannot locate a stick.

### Continuous X feed

With `features.continuousX` true, omit `minPositionMm` and `maxPositionMm`
on X. Earlier schema 2 senders may supply numeric values. ClearCore
validates their numeric format and ignores them. Older peers may require
those keys. Both keys remain mandatory and enforced on Y and Z.

The feed wheels have no absolute position stops. Commit checks that
the beam and exit coordinates for approved lengths fit the numerical
range of motor counts and integer µm. Out-of-range arithmetic remains
an error. The controller still checks stock length, hole coordinates,
clamp support, speed, torque, beam sequence, interlocks and timeouts.

X jogs use a finite target relative to the current count, bounded by
the commanded count rate times `motionTimeoutMs` in seconds. Renewing
the lease does not extend that endpoint. Y/Z jogs target the respective
travel limit rounded inward. All axes retain the 500 ms lease.
See [commissioning](machine-config.md#continuous-x-feed).

### Forward geometry

Use `forwardBeamOffsetMm: 0` for automatic forward planning in schema 2.
An explicit distance only selects the slowdown point. Match the exact signed cut and profile. For beam i,
compute motor travel from B1 as linealDirection × ((Xi − X1) −
(Zi − Z1) tan(leadingAngleDeg)). Before the earlier of B2 and B3, reserve
a full normal braking distance from loading speed, one maxTickMs interval,
uncertaintyMm and one X count. Reject insufficient distance. The reserve is
a provisional model requiring measured confirmation. Use the layout’s
cut-corrected leadingAtBeam3Mm for the forward reference and check its
difference from leadingAtBeam1Mm against the predicted travel within
uncertaintyMm. Reuse this reference for loaded leading-end searches.

A successful square `loadAndMeasure` completion may include an additional
`referenceTravelMm` object. The fields `beam1Span`, `beam1To2` and
`beam1To3` are net commanded feed from the leading B1 break to the trailing
B1 clear, first B2 break and fine B3 break respectively. The controller
accounts for the X reference reset. Omit the object for missing observations.
Use it only for [calibration review](machine-config.md#reference-lineal-procedure).
Job checks still use measuredLengthMm. No new motion command is required.

### Transaction errors and simulator behavior

- Use the existing rejection envelope and reason codes. Bad types, missing
  or extra fields use INVALID_FIELDS. Range failures use OUT_OF_RANGE.
  Unsupported schema gives UNSUPPORTED_SCHEMA. A stale revision gives
  STALE_REVISION. A second begin or another operation while staging gives
  BUSY. Polls and configStatus remain available.
- Wrong revision or missing transaction gives NO_TRANSFER. A wrong
  sequence, section or index gives CONFIG_ORDER. Repeated profile/cut
  combinations give DUPLICATE_LAYOUT. Retry the same seq with corrected
  data and a fresh request ID. An early commit gives CONFIG_INCOMPLETE
  and preserves staging.
- A complete commit checks the whole candidate, including all layouts,
  travel, speed and feedback constraints. INVALID_CONFIG ends the transfer
  without changing active settings. NOT_COMMISSIONED prevents replacing an
  approved image with an unapproved one. Begin again after correcting it.
- Abort, disconnect, blocked beams, local fault or 30000 ms without a
  successful begin/set discard staging. Polls never renew this timer. The
  previous active image and revision survive. Local faults still apply
  normal recovery rules. A restart clears both images.
- The simulator should mirror sequencing, errors, revision tracking, units
  and activation with synthetic calibration approval. Test locked and
  approved paths separately. Keep simulator source identification and
  existing status keys. Never use synthetic approval on the controller.

### Trailing reference before drilling

The first drill with part X strictly beyond half the measured length
includes a trailing check before cutting unless already checked on this
load. A successful explicit trailing `findEnd` counts. A fresh leading
reference resets the check. The drill stays outstanding during phase
`reference`. Stop the spindle and park Z before seeking.

With both `reverseStartMm` and `reverseBeamOffsetMm` zero, ClearCore uses
current X, measured length and calibrated trailing geometry to approach
beam 2. It must still be covered before the slow clearing pass. Other
pairs retain the older staging sequence. Check the final fine edge
against the tracked trailing tip, with clamp uncertainty taking priority.

- Beyond clamp uncertainty, trip the clamp fault.
- Within both limits, correct X and clamp tracking, preserve measured
  length and validate the hole again before machining.
- Outside length tolerance but within clamp uncertainty, keep the old
  reference for ejection. Fail the request with `TRAILING_MISMATCH`,
  leave the hole uncounted and pause with `ejectRequired`. Optional
  `trailingErrorMm` is tracked minus expected trailing X at beam 2.
  Show this discrepancy after reconnect too. Resume cannot bypass it.
  Offer explicit eject for manual inspection or eject and reload with
  a fresh load ID for full measurement. Never replay the hole automatically.

### Parameter origins

The [archived homing routine](../controller/reference/legacy-homing.h.txt)
started trailing search at absolute X 200 mm. `reverseStartMm` retains
this option for older configurations. It used a fixed leading backoff and
a timed trailing retreat. Schema 2 uses one measured displacement and
one fine speed for both edges. Verify that backing off clears beam 3 for
the leading edge and covers beam 2 for the trailing edge before creeping.

The [archived ejection routine](../controller/reference/legacy-runtime.ino.txt)
used a fast seek and a slower final push. The provisional 1200 mm/s
seek fits the new 1500 mm/s ceiling. Actual speed also depends on the
configured axis and clamp limits. A clear beam alone cannot locate a stick.

**HMI and simulator migration.** Keep `v: 1`. The controller rejects
configuration schema 1 with `UNSUPPORTED_SCHEMA`. Send the shared fine
and backoff fields once. Retire the separate directional values,
`maxLoadingDistanceMm`, `extraTravelMm`, `ejectMaxSeekDistanceMm` and
`ejectAdvanceDistanceMm`. Review existing margins and signed distances
before migration. Do not silently drop an existing clearance allowance.
The HMI can issue `loadAndMeasure` on scan. There is no scanner event
in this protocol.

### Startup laser check

Each accepted `startup` includes a nonblocking optical test before the hub
reset. Budget about 0.8 seconds in addition to motor startup. While startup
is active the HMI must expect intentional dark receiver readings. Do not
infer a load from them. A blocked path before acceptance gives `LOADED`.
A failed optical sequence gives `LASER_CHECK_FAILED`. A newly blocked beam
during subsequent motor initialization gives `INTERRUPTED`. Inspect the
path and wiring, acknowledge after clearing the cause and issue a fresh
`startup`. The simulator may model this inside the existing startup state.
No additional configuration fields, commands or periodic tests are needed.

## Loading and production

1. After a fresh boot send a full configuration to the controller. The
   original simulator uses `configure`. Explicitly request `startup`. Connecting or configuring never starts motion. Reuse the same
   configuration on reconnect if the revision matches. A restart invalidates
   configuration, homing, stock and pending commands.
2. `loadAndMeasure` requests slow roller feed so the operator can insert a
   stick. ClearCore owns the beams, feed, support and end finding. Match
   profile and both expected cuts to verified geometry before feeding.
   If `features.expectedLoadLength` is true and a job length is available,
   include `expectedLengthMm` in the load request. Otherwise omit it.
   Require a positive value within the selected layout length range.
   Keep this target through empty-feed retries. Always measure tip to tip
   independently, including miters. Publish actual length on completion.
   The nominal length cannot establish stock coverage or relax clamp limits.
   If measured length falls outside tolerance, keep the load available
   for ejection and reject drilling with `LENGTH_MISMATCH` even if a
   later request changes its target. Otherwise changing an already bound
   length returns `JOB_CHANGED`.
3. The HMI checks the current job against that result using the configurable
   **±1 mm** default, inclusive. With a valid match it automatically requests
   the first hole. No second Start press. If no job target is known, report
   the measurement and wait. A miscut stays undrilled pending operator Eject.
4. Each `drill` carries the current `loadId` and `expectedLengthMm`. This
   is the v1 simulator approval mechanism. It lets the controller cross-check
   independently without using a nominal length to shortcut measurement.
   A mismatch blocks drilling for this load while retaining ordinary eject
   eligibility. The first accepted target length is fixed for this load.
   A new load requires a new measurement. Never reuse a load ID
   across a restart. An HMI must discard outstanding commands on reconnect.
5. One hole per request, no queue. ClearCore manages clearance, tool offsets,
   parking, exclusive spindle selection, RPM and feed. Return `complete` when
   Z reaches **that hole's start height** after feeding. This does not
   establish travel clearance or standstill. Reuse a running spindle when
   permitted, change speed before feeding, and stop the previous tool before a
   switch. After completion stop an idle spindle after `spindleIdleMs` (10 s
   default). Status and polling do not renew the timer. Retain the workpiece.
6. `eject` ends normal processing or removes a rejected stick on operator
   request. The controller handles spindle shutdown and parking before
   ejection. Require a valid reference and clamp permission throughout.
   Release wheels individually under the clamp manager, never all at entry.
   Completion invalidates the load. An E-stop or tracking fault overrides
   these paths.

## Request fields

All fields below supplement the envelope. Brackets mean optional. All values
must be within the active configuration. Sensor feedback is independent of
commanded settings.

| cmd | Fields | Behavior |
| --- | --- | --- |
| configure | revision, [lengthToleranceMm], [spindleIdleMs] | Atomic operator settings, positive increasing integer revision. Defaults 1 and 10000. Range 0–100 mm and 1–600000 ms. Idle, unloaded, spindle off. Replaces prior settings, requires startup. |
| startup | none | Check the lasers, initialize motors and home. Requires configuration and no stock. |
| loadAndMeasure | profile, leadingAngleDeg, trailingAngleDeg, [expectedLengthMm] | Signed degrees from square, strictly between −90 and 90 in installed orientation. Positive puts the upper point farther right. Returns loadId and measuredLengthMm. |
| findEnd | end | `leading` or `trailing`, re-reference loaded material. Returns the current load and measured length. |
| getPosition | none | One fresh snapshot during any state, including motion. No position stream. |
| move | axis, exactly one of positionMm or deltaMm, [speedMmPerSec], [loadId and tool for touch-off only] | Absolute commanded axis reference or signed relative increment. Positive speed. Spindle off. |
| jogStart | axis, velocityMmPerSec, [spindleTest] | Signed nonzero hold-to-run velocity. Refresh with a new ID and identical fields before lease expiry. |
| jogStop | none | Ends a jog. Idempotent when idle. |
| spindle | tool, rpm, [direction] | Independent test request. Positive integer RPM requires `cw` or `ccw`. Zero requests off. See [test jog](#standalone-spindle-test-jog). No guided calibration. |
| indicator | [red], [yellow], [green], [beepMs] | At least one field. Boolean lamps persist. One timed pulse (1–10000 ms), independent of the link. Missing fields unchanged. A new beep replaces the timer. A fault owns the red indication. |
| indicator | pulse, onMs, offMs, count | Start or replace one [mast pulse pattern](#mast-pulse-patterns). |
| indicator | stopPulse | Cancel the named output and request off. |
| drill | loadId, expectedLengthMm, tool, xMm, yMm, zStartMm, zStopMm, spindleRpm, feedMmPerSec | Positive integer RPM, positive Z feed, distinct start and stop. Tool 1–3. |
| pause | none | Finish the active action and hold before starting another. See [operator pause](#operator-pause). |
| resume | none | Operator action only. Clear the hold after checking machine state. Only [empty loading timeout](#empty-loading-timeout) restarts feed on Resume. |
| cancel | none | See [Cancel and loaded stock](#cancel-and-loaded-stock). |
| eject | loadId | Park and eject tracked material, even after a job length mismatch. |
| acknowledge | none | Explicitly clear an inactive fault. Never restarts a job. |

Axis is `x`, `y` or `z` (uppercase accepted). Tools are numbered from 1.
Drill X is part X from the furthest leading tip. Y and Z are machine coordinates
with calibrated tool offsets applied by the controller. Machine X increases
rightward from spindle 2. Manual X is the commanded axis reference, which
can be reset by end finding. The default [simulator fixture](../simulator/fixture.json)
uses zero tool offsets and rightward feed. Inclusive minima are 400 mm
for frame, 450 mm for sash, 500 mm for doorSash and 350 mm for mullion.
It accepts +45/−45 leading/trailing cuts for frame, −45/+45 for sash
and doorSash, and square pairs for all four profiles. Schema 2 selects an
exact transferred layout and uses its signed direction, minimum and offsets.
Synthetic acceptance cannot resolve the door-sash clearance question.

### Simulator production behavior

The simulator binds the optional target at acceptance and samples the stick
on arrival. Measurement stops one uncertainty allowance past trailing B1.
A square pass reports the three reference distances. A later findEnd
sets X at the selected fine edge. Automatic trailing checks use the same
limits and error handling as explicit end finding.

The simulator uses constant-speed segments and a timed seating phase.
Legacy eject records retain a separate B2 stop. Tracked records select
a fast segment only when room remains before release. Acknowledging a
fault after homing starts a synthetic 500 ms recovery interval with
motion blocked. Wait for a fresh homed snapshot. See
[production scenarios](../simulator/README.md#production-scenarios).

## Ethernet mast commissioning

The isolated ClearCore build advertises `features.mastCommissioning: true`
and `features.mastPulse: true` on successful configStatus and configCommit.
It always reports `commissioned: false` and `features.spindleTestJog: false`.
Absent or false mastCommissioning grants no additional access. Ignore build
strings for permissions. Forget these features on stale status or disconnect.

In physical machine mode only, allow the existing Manual → Lights & beep
controls and the `indicator` dispatch path independently of full commissioning
when this feature is true. Require a live connection, current configStatus,
no active operation, transfer, recovery, E-stop or fault. A saved configuration,
startup and homing are unnecessary. After an image is committed, its
`enableIndicators: false` disables the exception. Keep normal motion guards.
The feature grants no access to jog, spindle, load, clamp or pneumatic tests.
Do not enable the general controls flag. Never auto-acknowledge a fault.

The endpoint accepts getPosition (unreferenced positions are null), configStatus,
schema 2 transfer, acknowledge and indicator. Validated configuration is staged
in RAM without approving motion. Other decoded commands return NOT_COMMISSIONED.
Fault or detected disconnect clears manual mast requests. Fault red has priority.
Status is sampled, so a short pulse can finish between messages.

The optional diagnostics v1 additions are `laserCheck` (pending, running, pass,
unexpected receiver pattern, expected all dark or aborted) and `laserChannel`
(1–3, meaningful during a test or on failure). Beam status is unknown while
checking or faulted. The isolated check runs after boot when fault-free or
after explicit acknowledgement, independently of client connection. A failed
check remains visible for troubleshooting and grants no additional permissions.

## Mast pulse patterns

This additive v1 extension is implemented in the simulator and main
ClearCore firmware. Older builds support steady lamps and timed beeps only.
The HMI sends one request per channel. ClearCore delegates repetition to CCIO.
No per-edge Ethernet messages or HMI timer are required.

Blink yellow continuously, sound three short beeps in parallel, then stop
yellow when the operator clears the condition. Send the third line only
when ready to turn yellow off.

```json
{"v":1,"id":31,"cmd":"indicator","pulse":"yellow","onMs":250,"offMs":750,"count":0}
{"v":1,"id":32,"cmd":"indicator","pulse":"buzzer","onMs":100,"offMs":150,"count":3}
{"v":1,"id":33,"cmd":"indicator","stopPulse":"yellow"}
```

- Use exactly one form per request. Both selectors accept `red`, `yellow`,
  `green` or `buzzer`. Start requires integer `onMs` and `offMs` each
  1–60000 and integer `count` 0–65535. Zero repeats indefinitely. Positive
  counts specify the number of ON intervals. Stop takes only `stopPulse`.
  Reject mixed forms, missing fields, invalid names or types with INVALID_FIELDS
  and out-of-range integers with OUT_OF_RANGE. Validate before changing outputs.
- Return `complete` immediately upon application. Start ON, alternate ON/OFF
  and finish OFF. No second reply. Replacement restarts ON immediately.
  Stop is idempotent and requests OFF even for a steady lamp or timed beep.
  Setting a boolean lamp or sending `beepMs` supersedes a pattern on that
  channel. Leave all other channels and their timers alone.
- Patterns continue across an HMI TCP disconnect while the controller and
  CCIO remain operational. On reconnect reapply desired indications or stop
  them explicitly. Controller reset clears requests. A fault cancels a red
  pattern and forces steady red. Reject new red patterns with FAULT while
  latched. Stop cannot override fault red. Clearing the fault never restarts
  a canceled pattern. Other channels retain their settings.
- Status keeps the four `indicator` booleans. Each samples the commanded
  level at that instant. A 1 Hz snapshot can miss flashes or sample the
  same phase repeatedly. Do not infer pattern completion from a single OFF.
- Timing bounds are provisional API limits. Verify achievable CCIO timing,
  buzzer duty limits and loss of CCIO communication on hardware. Preserve
  the controller's configuration and link checks. Mast indications provide
  operator information only. On ClearCore, clear steady lamps and stop
  active patterns and beeps before reconfiguration. Even the OFF interval
  of a running pattern blocks reconfiguration with BUSY.

## Status and positions

<a id="optional-motion-preview-simulator"></a>

### Optional motion preview

During tracked X travel either endpoint may include a top-level status field
`"linealMotion":{"velocityMmPerSec":-1000,"targetLeadingXmm":250}`.
The signed commanded speed is in machine coordinates, positive to the right.
The target is the leading tip at the end of this X move in the same coordinates
as `lineal.leadingXmm`. It stays null during length measurement. Omit the object
when stationary or untracked. The simulator sends an additional status on
entering or leaving tracked X motion while retaining the one-second heartbeat.

Clients can project the latest tracked tip locally for the display, bounded
by the target when supplied. A fresh snapshot replaces the projection. Without
the extension, use the last reported tip. Never infer a stick position from
motor X alone or use the projection for job coordinates or machine decisions.
ClearCore samples signed step-generator velocity and applies lineal direction.
It publishes the anchored leading tip target for finite drill and eject
segments. The target stays null during loading or end finding. Suppress
preview when untracked, awaiting clamp travel, stationary or recovering.
Segment changes can produce a snapshot after 20 ms, same-direction speed
changes after 100 ms. Coalesce pending changes under backpressure. A short
segment can be missed. Acceleration, slip and reference resets make
extrapolation approximate. Always replace the estimate with the new sample.

<a id="vertical-motion-preview-simulator"></a>

### Vertical motion preview

For a drill or automatic stock park move, either endpoint can include
`"zMotion":{"velocityMmPerSec":15,"targetZmm":22}`. Use the signed
velocity to interpolate from the current commanded Z to this phase's target.
ClearCore reports the commanded gantry target including tool corrections
where applicable. Roller tops are Z zero. The fixture has zero tool offsets and a shared
−5 mm park. The server sends extra snapshots on vertical segment changes.
Use `activeTool` for the spindle number. Never carry motion through a fault,
lost connection or missing update.

### Clamp and beam feedback (v1 extension)

The ClearCore machine endpoint sends these read-only status fields. They
are optional for older builds. The simulator reports synthetic commands
and beam interception by default outside read-only bench mode. Local display overrides can exercise
reported booleans and unknown values without changing machine inputs. This example shows only the additional fields.

```json
{
  "clampCommandedDown": [true, true, true, false],
  "beamBlocked": [true, false, true]
}
```

- In C1–C4 order, true means the last valve command was down and false
  means up. The controller already tracks this in `commandedClamps()`,
  starting at bit zero. Report null for any unknown command. The display
  updates immediately on receipt. Controller raise and lower timing remains
  independent. This field provides no physical seating or position feedback.
- In B1–B3 order, true means blocked and false means clear. Use the
  cached beam inputs from `darkMask()`. Report null when a reading cannot be
  interpreted. The machine suppresses both arrays during a fault or
  E-stop, and beam readings during startup including the emitter test.
  Clamp commands are unknown before the first command or after a fault
  until the clamp manager issues new commands.
- Send a coherent snapshot with `sampleTimeMs` on connection, once per
  second and when either array changes. Coalesce I/O changes to at most
  one extra snapshot per 20 ms while the output queue is empty. Share the normal nonblocking
  transmit path and coalesce changes under backpressure. Preserve replies
  and fault reporting. These are current states, not an edge history.
  No new commands, polling loop or output control are needed.
- The simulator-only preview estimates an omitted array using stock geometry.
  A null reading stays unknown. Hardware clients should show missing fields
  as unknown. Neither an animation nor a command establishes contact.

### Position samples

`getPosition` returns the following fields alongside the reply envelope.
`commandedMm` is the current step reference, not measured travel. Provide
the leading tip once tracked. Until an independent measurement, keep
`trailingXmm` and `measuredLengthMm` null. Never echo a supplied length.
Unavailable readings use JSON null, never a synthetic zero on the machine.

```json
{"v":1,"id":4,"result":"complete","sampleTimeMs":2500,"commandedMm":{"x":2000,"y":0,"z":0},"lineal":{"leadingXmm":2000,"trailingXmm":0,"measuredLengthMm":2000}}
```

The status snapshot includes the same position fields plus the following.
The state name describes the current operation. Always check activeTool
separately because an idle machine can still have a running spindle.

| Field | Meaning |
| --- | --- |
| v, type, source | 1, status, simulator or clearcore |
| state, phase, activeId | Operation name or unconfigured, needsStartup, idle, paused, fault. Phase and active request ID are null when no operation is retained. |
| configuredRevision, homed | Applied revision or null, axis reference readiness |
| estop, fault, recoveryRequired | Live E-stop input, first latched fault or null, acknowledgement required |
| trailingErrorMm | Optional signed tracking discrepancy in mm. Retained across reconnect while ejection is required after a trailing mismatch. |
| recovering | Optional boolean. ClearCore is waiting for all axis servos to settle. Disable motion controls. |
| cancelPending, ejectRequired | Optional booleans. Finishing the final hole, or loaded job abandoned. See [Cancel](#cancel-and-loaded-stock). |
| pressurePsi | Mean of up to five calibrated samples at least 10 ms apart. Low readings clear history immediately. Null outside the curve or without calibration. |
| loadId, lengthRejected, pausePending | Current measured load or null, controller mismatch latch, pending hold after the current action |
| spindleRpm, activeTool, direction | Array in tool order, active tool number and rotation. Inactive or unavailable feedback is null. ClearCore reports valid spindle 2 readings below 100 RPM as zero for display only. This cannot establish standstill. |
| axes | x/y/z objects with positionMm, torquePct (signed % peak or null), state (disabled, holding, moving, fault) |
| indicator | red, yellow, green and buzzer output booleans |

Example snapshot after retraction with tool 2 still active. Line breaks here
are for readability. The server sends one line.

```json
{
  "v": 1, "type": "status", "source": "simulator",
  "firmwareVersion": null, "firmwareBuild": null, "configSchemaVersion": 2,
  "state": "idle", "phase": null, "activeId": null, "sampleTimeMs": 8500,
  "configuredRevision": 1, "homed": true,
  "estop": false, "fault": null, "recoveryRequired": false,
  "cancelPending": false, "ejectRequired": false, "recovering": false,
  "pressurePsi": 92, "loadId": 1, "lengthRejected": false, "pausePending": false,
  "spindleRpm": [null, 18000, null], "activeTool": 2, "direction": "cw",
  "commandedMm": {"x": 250, "y": 32.5, "z": 5},
  "lineal": {"leadingXmm": 250, "trailingXmm": -1750, "measuredLengthMm": 2000},
  "axes": {
    "x": {"positionMm": 250, "torquePct": 0, "state": "holding"},
    "y": {"positionMm": 32.5, "torquePct": 0, "state": "holding"},
    "z": {"positionMm": 5, "torquePct": 0, "state": "holding"}
  },
  "clampCommandedDown": [true, true, true, true],
  "beamBlocked": [true, true, true],
  "pneumaticTest": [false, false, false, false, false, false, false, false, false],
  "indicator": {"red": false, "yellow": false, "green": false, "buzzer": false}
}
```

Use the status snapshot for display, never as permission to bypass a rejection.
The simulator marks synthetic values with source=simulator. Sample age and
status cadence should be monitored by the HMI. Never keep showing stale values
as live. Run `python3 -m simulator.demo` to see actual replies.

## Interruptions and recovery

The following are provisional simulator decisions. Verify using the simulator
tests, then on isolated equipment before physical use. The independent hardwired
E-stop and safety relay remain authoritative. A network message cannot replace them.

| Trigger | Response | Recovery |
| --- | --- | --- |
| Operator Pause during startup, move, load and measure, end finding, drill or eject | Finish only the current action, disable spindle and hold. Local faults take priority. | Operator Resume before the next action. Eject is available for loaded stock. |
| Operator Pause during jog or standalone spindle test | End jog or disable spindle immediately and hold. | Resume, then a fresh jog hold or spindle command. |
| Operator Pause between holes | Disable spindle and hold loaded job. | Operator Resume or Eject. |
| Detected TCP loss during a running hole | If local interlocks permit, finish only that hole, retract, stop spindle and pause. A fault takes priority. | Reconnect, inspect state, operator Resume. Repeating a hole after Resume is acceptable. |
| Disconnect between holes | Stop spindle and pause a loaded job. No automatic ejection. | Resume explicitly or request operator ejection. |
| Jog lease expires (500 ms), jogStop or disconnect | Stop jogging. Require a finite target on every axis. | New deliberate hold. Renew e.g. every 150 ms while held. |
| Disconnect during other motion | Stop and invalidate interrupted positioning or stock tracking. | Acknowledge, check references and start over as required. Never replay a relative move or eject blindly. |
| E-stop, simulated machine fault, low pressure during operation or lost tracking | Stop commands, remove spindle enables, latch first fault, invalidate load and turn red on. Physical material can still be present. | Remove cause, verify stock and supports, acknowledge. Never resume automatically. Controller reboot needs startup. |
| Job mismatch only | Block drilling, retain tracking. | Operator Eject subject to interlocks. |

### Simulator rejection and fault codes

| Category | Reasons |
| --- | --- |
| Format or sequence | INVALID_JSON, INVALID_REQUEST, UNSUPPORTED_VERSION, INVALID_ID, UNKNOWN_COMMAND, INVALID_FIELDS, OUT_OF_RANGE, STALE_REVISION |
| State | BUSY, NOT_CONFIGURED, NOT_HOMED, NOT_ACTIVE, PAUSED, NOT_PAUSED, LOADED, SPINDLE_ACTIVE |
| Job and stock | NO_LOAD, WRONG_LOAD, MISSING_MINIMUM, UNSUPPORTED_CUT, STOCK_LIMIT, JOB_CHANGED, LENGTH_MISMATCH, TRAILING_MISMATCH, EJECT_REQUIRED |
| Recovery | FAULT, NO_FAULT, CAUSE_ACTIVE |
| Latched causes | ESTOP, LOW_PRESSURE, SIMULATED_FAULT, STOCK_LIMIT, INTERRUPTED, LINK_LOST, TIMEOUT, BEAM_ORDER, CLAMP |

Report the actual reason to the operator. An unsuccessful command never
implicitly retries. The simulator rejects ordinary move, jog and standalone spindle
requests while loaded. It applies the idle timeout to a test spindle too.
On timeout of a motion operation (fixture default 120 s), stop, invalidate
tracking and require acknowledgement. Any unconfigured profile minimum,
unknown cut, invalid axis or excessive rate blocks the request. The fixture
uses 0.001 mm/s minimum nonzero speed. All fixture values are provisional.

## Hardware boundary and remaining work

Production topology is one NUC HMI on a dedicated switch, separate shop
interface, future PoE vision streams to the NUC. No camera timing in v1.
Use the Arduino wrapper TCP server with bounded receive and transmit work,
partial writes and no blocking flush in the controller loop. A 512-byte
request budget is below the installed 600-byte inbound ring. Pace requests,
especially configuration. Verify latency with a slow reader and camera traffic.

The machine build still requires a local commissioning review policy. Never
apply simulator fixture values to hardware. Resolve physical limits, verified
clamp geometry and support, sensor freshness, alarm precedence, spindle coast,
cancel/recovery motion, loading timeout, loss detection and authentication before
deployment. TCP disconnection detection alone has no guaranteed deadline.
The simulator has no authentication, raw hardware commands, physical contact
sensing, real clamp dynamics or safety function. See [safety](safety.md).

### Optional manual pneumatic test (v1, provisional)

Only peers advertising `configStatus.features.pneumaticTest=true` support this
extension. Status `pneumaticTest` contains nine commanded test states in order
(valves 1–8, dust air burst). Boolean means available, null means unavailable.
These are test requests, never cylinder feedback or the production clamp state.
The supply valve is outside this API.

```ndjson
{"v":1,"id":81,"cmd":"pneumaticTest","output":1,"on":true}
{"v":1,"id":82,"cmd":"pneumaticTest","output":9,"on":true}
{"v":1,"id":83,"cmd":"pneumaticTest","output":0,"on":false}
```

Set a single output explicitly. Output 0 with false clears all test outputs.
Output 0 with true renews the three-second lease on existing ON states only.
It can never activate an output. Return complete and immediate status on
changes. The HMI renews while the test page has focus and requests all off
on exit. Clear on timeout, disconnect, E-stop, fault or blocked beam. Require
a fresh ON after recovery. Never restore automatically.

On ClearCore the optional `pneumatic-test-` image publishes nine nulls
until the optical check passes, while any beam is blocked, during configuration
transfer or while an interlock prevents activation. The HMI shows unavailable
channels as dashes. An OFF or all-off request remains valid during lockout.
A channel ON or heartbeat can return `NOT_READY` or `BUSY` (transfer).
The lease covers the group. Each accepted channel ON renews it, and a renewal
without active outputs has no effect. Expiry uses unsigned controller uptime.
After a disconnect a new client inherits no output requests. While any test
is active, configuration changes and other output commands return `BUSY`.
The mast-only and normal images omit the feature and reject pneumatic requests.

The motion-disabled pneumatic bench build requires a healthy three-board
CCIO link and clear, tested optics. It needs no configuration transfer or
homing and does not evaluate calibrated pressure. The simulator also supports
testing while unhomed. It blocks testing during motion, loading, spindle use,
pause, transfer or low pressure and clears tests on pause, cancel or pressure
loss. No motion, spindle start or configuration change is allowed during tests.
