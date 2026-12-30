# LPM cross-chat checklist

Read this file before changing behavior shared by Qt, the simulator and
ClearCore. Update your section with files changed, test results and remaining
questions. Re-read before saving to preserve other chats' work. Chats sharing
this checkout see saved files when they read them. Other worktrees need a
Git sync. No chat receives an automatic notification.

## Current agreement

- Use 3.5 mm for the spindle 1 drill designation. Verify physical tooling separately.
- Pause finishes the current action and holds before the next one. One hole
  includes Z retraction. An active jog or standalone spindle test ends
  immediately. Resume requires operator input and never restarts either.
- Hardware E-stop and faults always take priority. Losing the connection
  while drilling retains the finish-one-hole policy subject to interlocks.
- See the [draft v1 contract](ethernet-api.md#operator-pause) and
  [provisional controller behavior](safety.md#ethernet-interruptions).

## Qt HMI

- [x] Add a 1–50 mm/s simulator jog slider. Keep direction controls fixed.
- [x] Show Pause in Production, the header elsewhere and the pop-out monitor.
  Send on press, show Pausing... and block the next action until Resume.
- [x] Qt defaults to simulation. Explicit `--clearcore-monitor` listens
  without sending requests. `--clearcore` checks source, configuration,
  commissioning and the saved image. Test jobs remain simulator only.
- [x] Qt transfers saved schema 2 records individually, archives confirmed
  revisions and separates startup. Axis jog limits come from the matched
  image, with zero disabling jog. Unset draft fields block transfer.
- [x] Config replies advertise [optional controls](ethernet-api.md#optional-controls).
  Missing flags disable Qt test jog, mast pulse and touch-off controls.
- [x] Match active request IDs and reported action before extending accepted
  request deadlines. Match pending Pause and Cancel flags separately.
- [ ] Verify actual machine identity, wiring, configuration, limits and
  operator recovery on the NUC. No hardware acceptance is implied.

## API and simulator

- [x] Update docs/ethernet-api.md, simulator/machine.py and simulator/server.py.
  Test action completion before Pause completion, explicit Resume, jog
  termination and disconnect while drilling.
- [ ] Review whether the loader should finish waiting for stock if Pause
  arrives before the first beam detects material. Currently the accepted
  load action continues until completion or timeout. ClearCore now holds
  at empty timeout and completes a pending Pause.
- Run `python3 -m unittest discover -s simulator/tests -t .` and
  controller/tests/check_v1.py against the host session output.

## ClearCore

- [x] Extend the pending Pause logic in machine_control.h. Preserve the
  existing separate action and Pause IDs in machine_session.h. Fake drivers
  in controller/tests/machine_api.cpp exercise jog, move, drill, E-stop
  during pending Pause and link loss.
- [ ] Verify motion endpoints, spindle disable and coast, material support,
  E-stop priority and recovery in every phase on appropriate hardware.
  Confirm no next action starts before explicit Resume. Record measurements.
- [ ] Confirm that the installed tooling matches the 3.5 mm designation.

## Verification of action completion on Pause

Both Qt CTest targets and all 22 Python simulator tests passed. The host
machine_api test passed with fake ClearCore drivers. check_v1.py validated
114 snapshots and 245 replies. No firmware was flashed or hardware exercised.

## Mast pulse handoff

- [x] API and simulator implement [mast pulse patterns](ethernet-api.md#mast-pulse-patterns)
  in `lpm_api/__init__.py` and `simulator/machine.py`. All 26 tests in
  `simulator/tests` passed, including pulse replacement, timing, fault red
  and TCP reconnect.
- [x] ClearCore validates the three indicator forms in `api_request.h`.
  `machine_control.h` dispatches to `mast.h`. CCIO runs pulses and one-shot
  beeps independently. `runtime.h` gives fault red priority on latch and
  acknowledgement. `machine_session.h` reports commanded CCIO levels.
- [x] Fake CCIO in `controller/tests/fakes/ClearCore.h` and `runtime_fixture.h`
  supports `machine_api.cpp` coverage of concurrent patterns, finite counts,
  invalid requests, OFF-phase configuration blocking, beep replacement,
  reconnect, link checks and fault red. The host session with undefined
  behavior checks passed. `check_v1.py` validated 119 snapshots and 289
  replies. All 20 C++ host test programs and 26 simulator tests passed.
  Machine and USB diagnostic builds compiled for ClearCore 1.7.1.
- [ ] Verify actual timing, buzzer duty limits, mapping and CCIO loss/recovery
  separately on hardware. No board was exercised for this extension.

## Empty feed retry and spindle test jog

- [x] ClearCore implements [empty loading timeout](ethernet-api.md#empty-loading-timeout)
  and [test jog](ethernet-api.md#standalone-spindle-test-jog) in the request,
  runtime, home task, control and session headers. The draft motion timeout
  is 60000 ms. Jog speed limits remain zero pending calibration.
- [x] Both ClearCore builds and 20 C++ host tests passed. The host API test
  with undefined behavior checks validated 253 snapshots and 349 replies.
  Qt draftRoundTrip passed after updating its expected timeout. No upload.
- [x] API and simulator implement the optional jogStart boolean and
  retry hold with original load request completion. Tests cover timeout while
  Pause is pending, cancellation and loss of the session during the hold.
- [x] Qt preserves the original request ID on paused awaitStock, warns that Resume
  will restart the feed wheels and allows explicit Resume or Cancel.
  Test jog requires an existing standalone spindle and a dedicated hold.
  Ordinary jog and calibration never request spindle motion.
- [ ] Verify actual feed stop, restart, spindle coast, axis limits, lease
  expiry and interlocks on the installed hardware before commissioning.

## Production motion preview

- [x] Owner confirmed the front view for paired 45° cuts. Frame is long face
  up (+45° leading, −45° trailing). Sash is long face down (−45° leading,
  +45° trailing). Updated the local draft to match Qt. No hardware transfer.
- [x] Simulator status supplies [optional X motion](ethernet-api.md#optional-motion-preview-simulator)
  at tracked X transitions and on the existing heartbeat. Qt draws the saved
  layout, moves the stick locally and corrects the estimate on new samples.
  Both Qt CTest targets and 27 simulator tests passed.
- [x] ClearCore samples signed X/Z step-generator velocities. X targets
  use the tracked leading-tip frame for finite drill and eject moves.
  Loading and edge finding have null targets. Changes are coalesced. The current drawing assumes zero tool offsets in simulation.
- [ ] Verify installed geometry, including the short sash handoff example
  in [the configuration review](machine-config.md#two-geometry-checks).
  Simulated clamp and beam states are described below.

## Clamp and beam preview

- [x] Qt mirrors the HTML clamp drawing using the saved local layout. No
  additional requests are sent. The simulation estimates clamp coverage and
  beam interception separately at each beam height.
- [x] Qt accepts the [read-only arrays](ethernet-api.md#clamp-and-beam-feedback-v1-extension).
  The display follows solenoid commands immediately. Controller timing is
  unchanged. The frontProjection test checks instantaneous movement, the sash
  miter at the stacked beams, reported overrides and unknown values.
- [x] ClearCore machine v1 publishes `clampCommandedDown` and `beamBlocked`
  from the valve command mask and sampled beam inputs on changes and the
  heartbeat. Unavailable readings stay null. No new control requests.
- [x] Qt sample jobs have six locations and a numbered spindle following
  `zMotion`. The simulator uses a shared −5 mm park. Qt uses roller-top
  zero for Z and beam height. Keep these fields in shared API changes.
- [ ] Verify actual wheel dimensions, valve timing and beam calibration
  on the machine. Physical clamp position would require independent feedback.

## Roller zero, shared park and square-stock touch-off

- [x] ClearCore uses roller tops at Z zero and one shared park for all
  installed tools. Retain both schema 2 keys. The machine draft sets
  both to −5 mm and startupTimeoutMs to 15000 per motor phase.
- [x] Added [loaded calibration increments](ethernet-api.md#square-stick-touch-off-clearcore-extension)
  and an [offline wizard](tool-touch-off.md). Stock build denies loaded
  increments without installed-machine review. No automatic probing.
- [x] All 20 C++ test programs, 255 session snapshots, 370 replies and
  four wizard tests passed. Machine and diagnostic builds compiled.
  No upload or machine verification.
- [x] Qt uses the reported Z reference and roller-top zero. Manual →
  Tool touch-off uses square stock, one explicit step at a time, repeat
  captures and a separate review file. Loss of tracking, faults, cancellation
  and disconnect discard the session. The stock controller reports touch-off
  unavailable until a local step review is installed.
- [ ] Confirm beam heights, including B2 above the 52 mm clamp track, contact
  geometry, mounting reference, tool projections and path limits. Review
  all three swept volumes before permitting physical calibration.


## Controller cancellation and servo recovery

- [x] ClearCore and simulator use **cancelPending, ejectRequired, recovering**
  and **EJECT_REQUIRED** for an abandoned load. Keep these names across chats.
  Cancel finishes the current hole and retracts under local supervision.
  Send the drill final, any Pause final, then Cancel final. Retain the
  cancelled job for explicit Eject across reconnect. See [Cancel](ethernet-api.md#cancel-and-loaded-stock).
- [x] ClearCore requires disabled HLFB before re-enable, then all three
  enabled, ready, step-idle and ASG settled. See [servo recovery](ethernet-api.md#servo-recovery-on-clearcore).
- [x] Qt blocks scheduling on Cancel press, counts the completed hole once
  and waits for Eject. During servo recovery it warns of possible motion,
  blocking startup, Resume and positioning.
- [ ] Verify position recovery and hardware interlocks against the installed
  system. No upload or machine operation during this review.


## API and simulator integration handoff

- [x] API owner confirms the final wire names `cancelPending`, `ejectRequired`,
  `recovering` and `EJECT_REQUIRED`. Keep these stable across checkouts.
- [x] Python codec and simulator implement schema 2 staging, synthetic approval
  and locked mode, shared park, touch increments, test jog, retry and Cancel.
  See [simulator scenarios](../simulator/README.md#api-integration-scenarios).
  Optional I/O overrides test the display while preserving Qt estimates by default.
- [x] Qt integration tests exercise schema 2 TCP transfer with synthetic
  approval and locked mode, empty retry, mismatched heartbeat, explicit
  Eject after cancellation, test jog, mast pulses and guided capture.
- Verification passed for 42 Python tests including a full schema 2 TCP
  job and matching synthetic records. The fake-driver machine API test
  and check_v1.py validated 379 snapshots and 400 replies. These checks
  cover wire compatibility and selected behavior, not physical validation.


## Qt integration verification

- [x] All three Qt CTest targets passed with loopback and offscreen Qt.
  `hmi/extension_tests.cpp` covers the API paths above. The touchscreen
  workflow checks sample positions, spindle feed and retraction, pop-out
  diagnostics and a receive-only connection with unknown and stale inputs.
- [x] ClearCore machine build compiled. Host session output validated
  against 379 snapshots and 400 replies. Four offline touch-off tests and
  42 simulator tests passed. No upload or live controller connection.
- [ ] Verify actual clamp command timing and optical levels. The TCP
  fields cannot establish seating. Confirm installed tool geometry and
  controller review policies before enabling physical motion.

## Forward geometry and reference lineal

- [x] ClearCore and the machine draft use 300 and 40 mm/s ceilings,
  unchanged fine settings and the [automatic forward coordinate pair](ethernet-api.md#forward-geometry).
  The contact heights are independent of full profile height. The HTML
  drawing can show a higher feature and extrapolates the cut to B2.
- [x] A successful square load can include referenceTravelMm. The
  [offline review](machine-config.md#reference-lineal-procedure) uses
  repeated known-length passes. It never writes configuration.
- [x] Both firmware builds, 21 C++ test programs, six offline Python tests
  and the host API check (379 snapshots, 400 replies) passed. No upload.
- [ ] Qt owners should mirror geometry planning, allow beams
  above the clamp track, and support review of square-pass measurements.
  Keep existing explicit schema 2 values working.
- [ ] Verify actual tip datums and beam interception, measured speed ramps,
  sampling error and slippage. Reverse homing still uses explicit values.

## Profile height handoff

- [x] ClearCore schema 2 supports [profile heights](ethernet-api.md#profile-heights).
  The machine draft now has heightMm (clamp contact) and overallHeightMm
  for each profile. Read the committed values in configStatus or configCommit.
  With overall height and no explicit beam fields ClearCore projects the
  four events. Legacy sets with all four explicit fields remain valid.
- [x] The HTML front view uses both heights. The −45° sash tip is at
  roller zero. Both ClearCore builds and 21 C++ programs passed. Host API
  checks validated 379 snapshots and 408 replies including readback,
  rejected edits and atomic changes. Qt draftRoundTrip passed. No upload.
- [ ] Qt owners should support features.profileHeights,
  readback, shared per-profile editing, automatic event projection and
  preview of the outline above the clamp track. The draft editor already
  lists numeric fields. Retain the previous wire shape for older peers.
- [ ] Verify beam interception and lateral clearance at each wheel and
  bracket. Retain separate contact insets, timing and support approvals.

### Trailing reference handoff

- [x] ClearCore checks the first hole past midpoint and retains explicit
  trailing findEnd. See [operator recovery](ethernet-api.md#trailing-reference-before-drilling).
  Both ClearCore builds, 21 host programs and Qt draftRoundTrip passed.
  Host API checks covered 387 snapshots and 414 replies. No upload.
- [ ] Qt owners should handle reference phase, signed
  trailingErrorMm, TRAILING_MISMATCH and ejectRequired across reconnect.
  Offer manual inspection or full reload and measurement after eject.
- [ ] Commission beam coverage, correction sign, clamp tracking limits,
  ejection after discrepancy and longest approach time on hardware.

## Commissioning diagnostics handoff

- [x] [Status diagnostics v1](ethernet-api.md#commissioning-diagnostics-v1),
  simulator --bench and --diagnostics, receive-only lpm_api.check and
  [commissioning checklist](commissioning.md). 46 Python tests passed.
  A separate three-frame CLI loopback run passed with a 0.996 s max gap.
  No connection to the NUC or physical controller and no upload.
- [ ] ClearCore should publish the optional diagnostics object from existing
  samples, retaining unknowns, output isolation and the 4096-byte frame cap.
  Verify polarity, freshness, CCIO state, motor mapping and bench boot state.
- [ ] Qt should render the extension in Monitor, tolerate legacy status and
  clear stale data. Keep simulator source distinct from physical endpoints.
- [ ] Confirm the installed firmware identity and restore plan before upload.

## Fedora and commissioning diagnostics

- [x] Added per-user Fedora installer, KDE launchers and opt-in login startup.
  The three modes share fullscreen support. Monitor remains receive-only.
  Diagnostics → Commissioning displays reported I/O and scanner status.
- [x] Three Qt suites passed on macOS. Synthetic touch input exercised
  1024×640, 1366×768 and 1280×800. QSerialPort read a split CRLF scan from
  a pseudo-terminal. A temporary installation preserved settings on rerun,
  generated three mode commands and launched the packaged simulator.
- [ ] Run the [NUC acceptance checks](../hmi/README.md#nuc-acceptance-checks)
  on Fedora KDE with the installed USB scanner, panel, gloves and controller.
  No live machine, Fedora packages or physical USB hardware tested here.

### Leading tip X handoff

- [x] ClearCore advertises [leadingTipX](ethernet-api.md#leading-tip-x-reference).
  Both fine passes set X from corrected beam geometry. The draft and
  example omit the retired motor references. Both firmware builds, 21 host
  programs, 387 snapshots, 442 replies and Qt draftRoundTrip passed.
  Coverage includes a longest-stock exit beyond the limit. No upload.
- [ ] Qt owners should honor the feature flag, omit both
  retired fields for supporting peers and check the X travel envelope.
  Simulator compatibility is covered in the four-phase handoff below.
- [ ] Commission the [X limits](machine-config.md#x-soft-limits) including
  repeated loads, maximum stock, both references and final exit clearance.

## Firmware version handoff

- [x] [Firmware version reporting](ethernet-api.md#firmware-version-reporting)
  is part of every machine, Ethernet bench and simulator status. The checker
  prints the identity on connection. Both ClearCore sketches compiled.
  Both host sessions passed, including 387 machine snapshots and 442 replies.
  All 47 Python tests passed. No firmware upload or hardware test.
- [x] Qt Commissioning shows firmwareVersion, firmwareBuild, v and
  configSchemaVersion from live status separately from the compiled HMI
  revision. Unknown and stale firmware fields display unknown.
- [x] The Fedora installer provides [Update LPM](../hmi/README.md#update-lpm-from-github).
  Clean fast-forward updates build and test before switching releases.
  Four updater tests cover failure, session lock, local edits and activation.
- [ ] Verify authorized GitHub access on the NUC, KDE launch and release
  identity against a reviewed release. No automatic firmware transfer.
- [ ] Release packaging should set LPM_FIRMWARE_VERSION and LPM_FIRMWARE_BUILD
  as quoted strings in both Arduino builds using the reviewed release version
  and immutable build identifier. Default development timestamps are local.

### Continuous X feed handoff

- [x] [Continuous X feed](ethernet-api.md#continuous-x-feed) supersedes
  the X position limits in the leading-tip handoff. ClearCore accepts
  older numeric X bounds and ignores them. Y/Z still require both limits.
  Both firmware builds, 21 host programs, 387 snapshots, 446 replies and
  Qt draftRoundTrip passed. No upload or physical test.
- [x] Qt omits X bounds when the peer advertises features.continuousX.
  The simulator accepts omitted or legacy numeric X bounds and requires
  Y/Z bounds. The simulator and host schema fixtures match again.
- [ ] Verify X feed timeout, stock detection, stopping travel, jog lease
  expiry, disconnect and ejection clearance on hardware.

### Updater verification

- [x] A disposable clone fast-forwarded from a local Git remote and rebuilt
  Qt in Release mode on macOS. All three Qt suites, four updater tests and
  48 simulator tests passed. The installed revision matched HEAD, the prior
  executable remained available and the separate controller file was unchanged.
  Earlier failing suites prevented activation. Fedora and GitHub access on
  the NUC still need verification.

### Tracked ejection handoff

- [x] ClearCore advertises [trackedEject](ethernet-api.md#tracked-ejection).
  The draft uses 1200 mm/s fast, 500 mm/s release, 30 mm margin,
  +450 mm exit and 15000 ms timeout. Older schema 2 records keep the
  two-stage B2 stop. No change to eject command or completion fields.
- [x] Both firmware builds, 21 host programs, 386 status snapshots,
  449 replies and Qt draftRoundTrip passed. Host checks include in-flight
  retargeting, miter setback, slow-only start and blocked B2. No upload.
- [ ] Qt owners should implement feature negotiation,
  release speed and margin editing, validation of the two record forms
  and position-based slowdown. Preserve the margin on older connections.
- [ ] Verify grip loss, braking, coast and actual outfeed clearance for
  all profiles and cut directions. Host tests cannot validate these.

### Hard plastic clamp wheels

- [x] ClearCore accepts omitted halfFootprintMm when safetyMarginMm
  includes contact. Earlier positive half-widths remain additive.
  Both firmware builds, 21 host programs, 386 snapshots, 449 replies,
  Qt draftRoundTrip and two reference calibration tests passed. No upload.
- [ ] Qt owners should support omission with positive margin.
  See [loading limits](machine-config.md#clamp-loading-speed). Expected
  length never establishes clamp coverage.
- [ ] Verify timing, contact, tracking uncertainty, midpoint errors and
  short sash handoffs. Confirm individual insets before commissioning.

### Expected length at load

- [x] Qt sends optional expectedLengthMm for scanned production stock
  when features.expectedLoadLength is true. ClearCore checks the layout
  range, binds the job and measures independently. The estimate grants
  no extra clamp coverage. Shared codec accepts the optional field.
- [x] Both board builds, 21 host programs, 386 snapshots, 453 replies
  and 48 Python tests passed. Qt HMI and touch suites passed. The one
  failing extension case passed on rerun with current feature flags.
  No upload or machine test.
- [x] Simulator binds the target through retries and advertises expectedLoadLength.
- [ ] Confirm the minimum for double-miter sash and
  verify actual contact insets, response times and B1 lift clearance.

### Revised stock minimums

- [x] Shared HMI and ClearCore length checks enforce frame 400 mm,
  sash 450 mm and door sash 500 mm inclusive. Mullion remains open.
  Both firmware builds, 21 host tests, 386 snapshots, 453 replies,
  Qt labels and draftRoundTrip passed. No hardware test.
- [x] Simulator fixture, schema records and bounds aligned.
  The controller synthetic schema record now uses 450 mm for sash.
- [ ] Confirm mullion minimum and door sash cut orientation. Review
  [handoff and B1 constraints](machine-config.md#minimum-lengths-for-handoff)
  before commissioning. Qt production labels still support frame and sash only.

### Mullion and door sash decisions

- [x] Square mullion minimum is 350 mm in the machine layout. Door sash
  uses −45° leading and +45° trailing, long face down. These supersede
  the open questions above. Qt draft round-trip, 21 host programs,
  386 snapshots and 453 replies passed. No upload.
- [ ] Verify the door sash contact inset. At 69 mm the B1 clearance
  calculation fails by 15 mm even before travel during lifting.
  Preserve the rejection pending a verified solution.

### Measure-first clamp handoff

- [x] Defer the infeed wheel until B1 clears, the length is accepted
  and X stops. Clamp 2 seats first on rightward entry. This supersedes
  the wheel 1 search restriction above. No wire change. Both ClearCore
  builds, 21 host programs, 379 snapshots and 453 replies passed.
- [ ] Verify unsupported entry, seating, slip and reversal on hardware.
- [x] Simulator defers the infeed wheel until accepted measurement at rest.

### Spindle 2 near-zero display

- [x] ClearCore status and USB estimates display valid S2 readings below
  100 RPM as zero. Preserve raw feedback internally. Commissioning build,
  host tests, 379 snapshots and 453 replies passed. No upload.
- [x] Simulator mirrors the S2 display rule and retains the commanded RPM.

### Pressure commissioning

ClearCore host tests and normal and diagnostic builds passed. HMI and simulator
should allow recovery headroom per [API](ethernet-api.md) and distinguish
filtered pressurePsi from raw pressureMv. Gauge replacement, curve verification
and physical trip and recovery tests remain open.

### Startup optics timing

- [x] ClearCore runs the three-channel check on each accepted startup.
  Allow about 0.8 s plus polling overhead. No API changes. Host tests,
  API trace validation and the ClearCore build passed.
- [ ] Verify the shorter intervals on hardware. A 500 ms OPTICS pulse
  confirms receiver response only at the commissioning timing.

### Ethernet mast commissioning handoff

- [x] ClearCore uploaded with LPM_ETHERNET_COMMISSIONING. See
  [API permissions and diagnostic fields](ethernet-api.md#ethernet-mast-commissioning).
  The host commissioning test and six diagnostic frames passed. Normal host
  tests and 379 status snapshots plus 454 replies passed. Flash verified
  544 pages. USB reported three CCIO boards, link OK, Ethernet up, IO3 low,
  red requested, optics pending. Physical HMI TCP and outputs remain unverified.
- [ ] Qt chat: add a separate indicator permission to the Manual → Lights &
  beep controls and Station::command dispatch. Use features.mastCommissioning
  from configStatus or configCommit even with commissioned=false and no
  physical revision. Keep controls() and all motion gates unchanged. Display
  diagnostics v1, clear permissions on stale/disconnected sessions, and test
  fault and reconnect handling. This image does not advertise pneumaticTest.
- [ ] Verify the dedicated switch, HMI connection, optics response and actual
  lamp and buzzer outputs. Motion needs verified limits, offsets, enabled
  feedback and physical clearance. Valve testing needs a separate verified
  output map and isolated load setup.

### Manual pneumatics handoff

- [x] Qt Manual → Pneumatics, simulator and optional v1 pneumaticTest support.
  Clamp 5–8 are future actuators. I/O-1 active HIGH confirmed by owner.
- [x] Separate motion-disabled Ethernet test build. See [build and recovery](../hmi/README.md#pneumatic-output-testing).
  Qt touchscreen, simulator, fake-pin controller tests and ClearCore compile
  exercised locally. Preserve the mast-only and normal firmware defaults.
- [ ] Verify B0–B7, I/O-1 and output release on the bench, including loss
  of Ethernet, CCIO link failure and hardwired E-stop. Record results in the
  pin checklist. No physical test or upload performed.

- [x] ClearCore returns null channels during lockout and drops the previous
  test session even if the TCP wrapper already lost the socket state. Host
  verification covered all nine channels, invalid fields, transfer exclusion,
  lease expiry across uptime wrap, reconnect, blocked beam, E-stop and CCIO
  failure. ClearCore 1.7.1 compile and 49 simulator tests passed. See the
  [motion-disabled build](../controller/README.md#ethernet-pneumatic-commissioning).
  The installed mast-only firmware has not been replaced by this work.

### API and simulator four-phase handoff

- [x] **Production.** Bound expected length through empty retries, measured
  independently and latched miscuts for ejection. Updated fixture minima
  and cuts. Added the automatic trailing check, signed slip injection and
  discrepancy recovery across TCP reconnect. See [scenarios](../simulator/README.md#production-scenarios).
- [x] **Configuration.** Added height readback, automatic beam projection,
  leading-tip coordinates, continuous X jog endpoints, optional hard-wheel
  footprint and both eject forms. Retained legacy surveyed events and
  numeric X bounds. See [API](ethernet-api.md#profile-heights).
- [x] **Machine simulation.** Added automatic beam and clamp snapshots,
  timed seating and release, B1 and adjacent wheel speed limits, tracked
  eject slowdown, square reference distances and timed servo recovery.
  Simulated pressure recovery uses psi headroom. Raw mV remains a separate
  diagnostic sample. The model does not reproduce ADC filtering or timing.
- [x] **Compatibility.** Added profile boundaries, legacy and projected
  schema transfers, invalid clearance rollback, slip and clamp faults,
  TCP reconnect, ejection and recovery tests. See [production tests](../simulator/tests/test_production.py).
  All 60 Python tests passed, including loopback TCP. The ClearCore host
  trace passed v1 validation with 379 snapshots and 454 replies.
- [ ] Verify physical clearances, especially door sash at B1, beam edges,
  wheel timing, actual slippage, release speed and recovery on the machine.
  Fixture geometry is synthetic. No firmware upload or machine test here.

### Clamp 3 release investigation

- [x] A synthetic Qt touch on Clamp 3 sent output 3 ON and received a
  complete reply and an ON status. The button stayed ON across lease renewals.
  The controller host test against the firmware at e0c879a confirmed that blocking B1 after output 3 ON
  clears every output and publishes null test channels without another request.
- [ ] Capture a tap on the NUC with the affected ClearCore. Close the running
  Machine window and launch with
  `LPM_TRACE_PNEUMATICS=1 ~/.local/bin/lpm machine --fullscreen` from Konsole.
  The trace shows transmitted commands, replies by request ID, test states,
  beam state, E-stop and fault. Output 0 ON is a lease renewal. Compare an
  output 0 OFF request with a controller status that clears all channels
  without an OFF request. Check the beam indicators during Clamp 3 travel
  if the controller clears the channels.

### Local startup and Y/Z jog handoff

- [x] Qt supports Startup and unloaded Y/Z hold-to-run jog at up to 5 mm/s
  with the firmware’s `localStartupJog` capability. The
  firmware-local permission is session-scoped. After reconnect, the HMI
  checks the capability again and requires Startup before jogging. Qt
  loopback tests cover Startup, both axes, lease renewal, release, excluded
  commands and permission reset. Machining retains the commissioning gate.
- [x] Qt re-enables hold-to-run jogging after a successful jogStop reply,
  even if the latest periodic status still reports the previous jog.
  Loopback coverage checks restart before the idle report.
- [x] Hold-to-run buttons request a jog stop when the pointer leaves the button,
  releases, or the gesture is cancelled. Sliding back inside cannot restart
  the jog without a new press. Qt exercises the drag-off sequence with touch.
- [x] Manual axis readouts use periodic status. Spindle test shows when
  a request is pending or the controller rejects a restart during coast.
  The Qt loopback test stops and restarts the same spindle without
  reselecting it. A rejected start requires a fresh operator press.
  Spindle test displays periodic RPM feedback for the selected spindle.
- [x] Applying a new set RPM during a standalone spindle test sends a speed
  update for the same spindle and direction. ClearCore retains validation.
  Qt tests cover the running editor, direction and stopped-spindle guard.
- [ ] Verify the startup sequence and Y/Z movement on the machine.
