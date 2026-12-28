# LPM commissioning record

Use a fresh copy per session. Record date, operator, machine ID, NUC OS,
Git SHA, board serial, firmware image and build, switch port, address,
test result, observations and reviewer. All hardware assumptions remain
provisional. A passing TCP test only establishes observed communications.

For isolated electrical checks see the [USB commissioning guide](commissioning-usb.md)
and [results sheet](commissioning-results.csv).

## 1. Preserve the installed machine

- [ ] Identify the installed ClearCore and whether it holds the production
  program. Record the exact source, toolchain, settings and verified restore
  procedure. Resolve any uncertainty before replacing an image.
- [ ] Have the responsible qualified personnel review the installed wiring,
  [pin checklist](pin-checklist.md), [safety requirements](safety.md),
  independent E-stop, stored energy controls and site isolation procedure.
  Stop if unexpected outputs or motion occur. Follow site recovery procedures,
  investigate, and require review before another test.
- [ ] Keep installed machinery out of the software-only stages. No upload,
  physical actuation or motion is authorized by completing this checklist.
  The main sketch initializes outputs at boot even with a monitoring client.

## 2. Fedora NUC and local test

- [ ] Confirm the intended release contains the HMI, simulator, checker and
  required configuration files. A pull cannot retrieve uncommitted work.
  Record the current revision and preserve local settings and job history.
  Use LPM_MACHINE_CONFIG pointing at a separate absolute JSONC path outside
  the checkout. Do not overwrite that copy during updates.
- [ ] For the installed Fedora app, close all modes and use
  [Update LPM](../hmi/README.md#update-lpm-from-github). Record the HMI
  revision separately from the live firmware identity in Diagnostics →
  Commissioning. Confirm configuration and history are unchanged.
- [ ] For a manual build, follow [Qt dependencies and build instructions](../hmi/README.md#build-and-run).
  With the application closed and the checkout clean, run from repository root.

```sh
git status --short --branch
git rev-parse HEAD
git pull --ff-only
git rev-parse HEAD
cmake -S hmi -B ../lpm-build -DCMAKE_BUILD_TYPE=Release
cmake --build ../lpm-build --parallel
ctest --test-dir ../lpm-build --output-on-failure
python3 -m unittest discover -s simulator/tests -t .
```

- [ ] Stop on conflicts or failed checks. Retain the previous build and
  its matching settings. Use a separate build directory per release when
  retaining a known working executable. Confirm fullscreen touch and scanner
  operation against the normal simulator before any physical connection.
- [ ] For diagnostics start `python3 -m simulator --bench`. In another
  terminal run `python3 -m lpm_api.check --bench --diagnostics`.
  Expect simulator source, readOnly true, advancing samples and PASS.
  In the server terminal try `mv 5200`, `ccio down`, `alarms 01?` and
  `estop on`. Verify raw changes, unknown values and interpreted state.
  Restart the simulator to reset. Stop the server during a run and verify FAIL.

## 3. Isolated Ethernet acceptance

- [ ] Confirm endpoint identity and unused addresses. Proposed NUC machine
  NIC 192.168.50.10/24, board 192.168.50.20/24, TCP 5000. Verify no subnet
  overlap, machine gateway or forwarding onto the shop network. Only test
  an independently approved, isolated bench target. No automatic discovery.
- [ ] Close other clients. The utility takes the single connection and
  sends zero application bytes. Even a read-only client can occupy that
  slot and trigger disconnect handling. Never attach during a job.
- [ ] With an identified passive board running the existing bench sketch,
  run the following. Add `--diagnostics` only for a build advertising the
  [diagnostic extension](ethernet-api.md#commissioning-diagnostics-v1).

```sh
python3 -m lpm_api.check --host 192.168.50.20 --source clearcore --bench --samples 15
```

- [ ] Record initial status, source, readOnly, state, E-stop, sample times
  and largest gap. Confirm unknowns stay unknown. Check for roughly 1 Hz
  updates at rest. Additional event frames are allowed. Exit 0 means the
  framing, selected fields and stream continuity checks passed. Default
  maximum silence is 1.6 s. Exit 1 means failure. A continuous event stream
  cannot independently prove the periodic timer. PASS can include faults.
- [ ] After the checker exits, run
  `../lpm-build/lpm-hmi --clearcore-monitor 192.168.50.20`.
  Confirm missing readings, disconnect indication, cleared stale values and
  a fresh initial sample on relaunch. Record evidence for each channel
  against independent measurements. Never infer physical clamp position
  from an output command. Verify diagnostics cannot change outputs.

## 4. Separate machine release review

- [ ] Resolve [configuration gaps](machine-config.md), local commissioning
  approval, control wiring, pressure and beam calibration, tool envelopes,
  limits, clamp support and recovery evidence. Review the exact installed
  build independently. Keep synthetic data off the physical endpoint.
- [ ] Record outstanding failures, authorized scope and signoff before any
  separate powered test plan. No motion or production acceptance is implied.

## Optional remote maintenance

SSH permits operating the NUC terminal from the Mac over its shop interface.
It is optional for Git updates. Use an authorized account and the NUC's
verified shop hostname. Keep the shop connection separate from the machine
network. The NUC needs its own repository access in either workflow.
No SSH service, credentials, firewall changes or automatic updates are
installed by this procedure. Pulling source never flashes ClearCore.
