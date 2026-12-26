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
- [ ] Use verified jog limits when enabling physical controller support.
  The current Qt connection accepts only the simulator.
- Run both HMI CTest targets, including the touchscreen workflow.

## API and simulator

- [x] Update docs/ethernet-api.md, simulator/machine.py and simulator/server.py.
  Test action completion before Pause completion, explicit Resume, jog
  termination and disconnect while drilling.
- [ ] Review whether the loader should finish waiting for stock if Pause
  arrives before the first beam detects material. Currently the accepted
  load action continues until completion or timeout.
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
  and TCP reconnect. Existing host checks validated 114 snapshots and 245
  replies. Those checks do not yet exercise firmware pulses.
- [ ] ClearCore development should extend `controller/LPM/api_request.h`,
  `machine_control.h`, `runtime.h` and the status path in `machine_session.h`.
  Preserve configuration checks and block reconfiguration during OFF phases.
  ClearCore 1.7.1 exposes `CcioPin::OutputPulsesStop(true)` and
  `OutputPulsesStart(onMs, offMs, count, false)`. Stop before replacing for
  immediate restart. Avoid unrelated writes in `indicate()` and the repeated
  red write in the runtime loop. Check legacy beep expiry cannot silence a
  replacement pattern. Preserve fault priority.
- [ ] Add fake CCIO coverage in `controller/tests/machine_api.cpp`. Verify
  actual timing, buzzer duty limits, output mapping and CCIO loss/recovery
  separately on hardware. No board was exercised for this extension.
