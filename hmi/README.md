# LPM Qt touchscreen HMI

This 1280 × 800 Qt Quick application uses the [v1 simulator](../simulator/README.md)
on IPv4 loopback by default. Two explicit ClearCore modes are available for
integration. Hardware behavior and test coordinates remain provisional.
Keep the hardwired E-stop and safety relay independent. Physical commissioning,
tool verification and a production job provider are still outstanding.

## Fedora KDE installation

Run from the repository root on the NUC as the desktop user. Close any
previous LPM windows first. Python 3 and sudo access for DNF are required.

```sh
python3 hmi/install-fedora.py --fullscreen
```

The installer requests Fedora build and Qt dependencies, builds and tests
the app, then installs it under the user's data directory. It places
**LPM Simulator**, **LPM Monitor**, **LPM Machine** and **Update LPM** in the application
menu and desktop folder. Use the shortcut actions for windowed or fullscreen
launch. To leave fullscreen on the panel, tap **Home → Windowed** or
**Windowed** in Monitor.

Simulator, Monitor and Machine each run one instance per desktop user.
Launching the same mode again from the desktop shortcut, either shortcut
action, or the CLI requests focus for the existing window and keeps its
display mode and connection.
KDE may deny the focus request under its focus-stealing rules. The repeat
launch still exits without opening a second window or controller connection.
Click the existing window or its taskbar entry if focus stays put.
An offscreen Qt test observed that the backend refused to raise the window
while duplicate launches still exited successfully. Focus behavior on the
Fedora touchscreen remains to be verified.

- Omit `--fullscreen` for windowed shortcuts. Set `--address IP` to change
  the provisional controller address. Verify the isolated network first.
- Add `--autostart simulator` to launch at KDE login. The other choices are
  `monitor` and `machine`. Only one autostart entry is managed. Without
  that option, existing login settings are left alone. Disable the entry in
  KDE Autostart. Login never requests homing, configuration or a job.
- The installer seeds
  `~/.config/lpm/machine-config.jsonc` once and preserves subsequent edits.
  The installed launcher uses this copy. XDG directory overrides apply.
- To run directly, select one command. Simulator owns its local server.
  Monitor and Machine each need the controller's only connection.

```sh
~/.local/bin/lpm simulator --fullscreen
~/.local/bin/lpm monitor --address 192.168.50.20
~/.local/bin/lpm machine --address 192.168.50.20 --fullscreen
```

### Update LPM from GitHub

Install once from a clean Git clone containing this installer. Keep that
clone in place. An older installation needs one rerun of the new installer
with your usual options. Configure the NUC's own GitHub access to the
intended repository and check the tracking branch with `git branch -vv`.
Use the shop network for Git. No credentials are stored by the updater.

1. Finish work and close every LPM mode. Open **Update LPM** on the desktop
   or run `~/.local/bin/lpm-update` as the operator. The desktop shortcut
   shows progress in Konsole and closes it on success. On failure, read the
   error and close the window or press Enter. Existing shortcuts switch to
   this behavior after one successful update. While a desktop update is open,
   repeat launches exit before opening another Konsole window.
2. The updater waits up to one second for a closing session to exit.
   It reports an active LPM session and another updater separately.
   With no running session or updater it checks for local edits, pulls the
   tracking branch with fast-forward only and checks that HEAD matches
   upstream. It will also rebuild an already-current checkout. It runs
   CMake in a fresh directory, all Qt tests and the simulator suite.
3. On success the installed application and Python runtime files switch
   together. Verify **Simulator → Diagnostics → Commissioning** before
   connecting to hardware. The HMI revision is the Git commit at build
   time. API, schema, firmware version and firmware build come from live
   status. Missing fields show unknown. A repository update never flashes
   the controller or establishes compatibility.

If a test fails, the checkout may have advanced. The installed release
remains active. Resolve the issue and repeat **Update LPM**. The updater
does not edit settings, history, startup choices or calibration. Release
directories are retained under `$XDG_DATA_HOME/lpm/releases` (normally
`~/.local/share/lpm/releases`), with `current` and `previous` links under
`lpm`. Re-run the installer for changes to Fedora dependencies or shortcuts.
There are no background pulls or automatic restarts.

### NUC acceptance checks

1. With **Simulator**, open Diagnostics → Commissioning. Verify the mode,
   status sample changes, pressure, mast and scanner. Dashes indicate
   unavailable readings. The simulator omits beam and valve telemetry
   by default. Use `io 1010 01?` in the simulator terminal to test them.
2. Connect the USB serial scanner and select its device, baud and terminator
   under HMI settings. If access fails, inspect the device permissions and
   the desktop user's serial access. Save and check the reader in Diagnostics.
   Use the sample label below with matching simulated stock. Check that
   Home and Production accept a complete scan once, Manual ignores it and
   an incomplete label never starts a job. Re-select the port after reconnect
   if its name changes. Physical modes keep production scanning disabled.
3. At the intended KDE scale, check corner taps, the keypad, press and release
   and cancellation of simulated jog with gloves. Confirm the fullscreen exit.
4. With Monitor on the isolated switch, compare reported beams, pressure,
   valve commands and E-stop indication against independently observed states.
   The bench firmware exposes only a subset. Monitor sends no commands.
   Physical commissioning requires separate verification.

## Double-click on macOS

In Finder, double-click **Launch LPM.command** at the repository root.
Keep the Terminal window open while using the app. The launcher updates a
cached build in `~/Library/Caches/LPM/hmi`, starts the simulator using the
port in Settings and opens the native Qt window. Tap **Start simulator** to
configure and home it. Close the app or enter `quit` in Terminal to stop both.
A busy port leaves the existing process alone. After changing the TCP port,
close the app and relaunch. For a Desktop shortcut, make a Finder alias
and leave the original launcher in the repository.

macOS defaults to loopback port 5050 to avoid Control Center. For a manual
start on Mac, add `--port 5050` to the simulator command below or substitute
your saved port. The launcher requires Apple Command Line Tools, CMake and
the Qt components below. It does not need Qt Test.

## Build and run

From the repository root, use CMake 3.21+, C++17, Python 3 and Qt 6.4+
with Quick, Quick Controls 2, Network, Serial Port and Test. On Fedora KDE
the development packages include qt6-qtbase-devel, qt6-qtdeclarative-devel
and qt6-qtserialport-devel.

```sh
cmake -S hmi -B /tmp/lpm-build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/lpm-build --parallel
ctest --test-dir /tmp/lpm-build --output-on-failure
python3 -m simulator
```

Keep the simulator running. In a second terminal, run
`/tmp/lpm-build/lpm-hmi` or append `--fullscreen` for the panel.
For the local Apple command line tools installation, if the compiler cannot
find standard C++ headers, add the following to the configure command.

```sh
-DCMAKE_PREFIX_PATH=/opt/homebrew -DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
```

1. Wait for Simulator online. Tap **Start simulator** to configure and home the
   connected simulator. Opening or reconnecting the app never requests startup.
2. In Production, choose Sample sash or Sample frame. Both expect 2,000 mm.
   A successful cycle measures, drills six test locations and ejects automatically.
3. Choose Sample miscut with the same stock. The requested 2,010 mm is outside
   the default ±1 mm tolerance. Confirm that no hole starts and tap Eject.
4. Press **Pause** during motion. Use the Production controls, the header
   on other pages or the pop-out monitor. The HMI sends on press and shows
   **Pausing...** until the current action finishes. For a hole this includes
   Z retraction. Loading waits for stock and completes measurement. **Paused**
   prevents the next action until **Resume**. A held jog or standalone spindle
   test ends immediately and requires a new command after Resume. A lost connection can leave the current hole's outcome
   unknown. The HMI can repeat that hole after explicit Resume for the same
   verified paused load. Restarting the app discards the job.
5. In Manual, select 1–50 mm/s on the jog slider before holding a direction.
   The default is 10 mm/s. Release to stop before changing speed. These
   limits match the simulator fixture. Test spindles separately.
   In Diagnostics, request a position snapshot between one-second status frames.

## Controller connections

Each launch uses one endpoint. The ordinary launcher starts the simulator.
For an isolated controller use one of the following commands from the checkout
after verifying the address. The example IP is provisional. On Fedora replace
`"./Launch LPM.command"` with the path to the built `lpm-hmi`.

```sh
"./Launch LPM.command" --clearcore-monitor 192.168.50.20
"./Launch LPM.command" --clearcore 192.168.50.20
```

- **Monitor** receives status from either ClearCore sketch on TCP port 5000.
  It sends no API requests. It occupies the one client slot. The bench sketch
  lacks the valve and beam fields. Missing readings show unknown. A stale
  link clears readings and ends the connection. Relaunch to reconnect.
- **Machine** expects the main writable ClearCore endpoint. It queries
  `configStatus` on connection. Use Diagnostics → Pop out to share that
  connection. Never connect the synthetic scanner or test jobs to hardware.
  Physical mode disables scanning and sample jobs, as does committing a
  machine image in simulation. Manual actions require the corresponding
  configuration, local controller approval and interlocks.
- A read-only client does not change what the firmware does at boot. The
  main sketch initializes outputs. The shipping machine build has no
  calibration approval callback. It remains motion locked.

## Production preview

The fixed front view puts spindle 2 at the red line (machine X zero).
The stick enters from the left. Once the simulator tracks the leading tip,
the outline uses the label length until the measurement arrives. Frame has
the long face up and sash down for paired 45° cuts. Each end uses its own
signed angle from the load request. The gold ring marks the next drilling
step and pale green marks completed steps. Holes show part X only.
The orange number is the active spindle. Its tip follows the signed
`zMotion` segment from below, referenced to the roller tops at Z zero.
The zero-offset fixture parks at −5 mm. A tool change can hide the number
while no spindle is active.

The [front projection](LinealPreview.qml) follows the
[clamp drawing](../docs/lineal-layout.html). The saved draft supplies
profile heights, clamp and drive centers, beam coordinates and end
margins. The four side drives appear below the stock for clarity.
The view clips long pieces at the edges to preserve scale.

- Green clamps lower over usable top stock. Gray clamps lift outside it.
  The simulation checks each center against the mitered top face and the
  wheel's configured end margin. The wheels switch immediately between
  raised (75 mm) and lowered (up to 25 mm of stroke) on each reported
  solenoid command or simulated change. Controller timing stays independent.
- Filled orange dots indicate blocked beams, blue rings indicate clear
  beams and a dash indicates unknown. Each beam intersects the cut at
  its own height above the roller tops. B2 at 57 mm clears the 52 mm sash.
- These are display estimates. They do not predict the controller's
  handoff timing or verify grip. Qt uses the
  [clamp and beam status fields](../docs/ethernet-api.md#clamp-and-beam-feedback-v1-extension)
  in preference to the geometric model. Valve commands establish neither
  wheel position nor seating. Hardware has no fallback to synthetic readings.

Qt uses the simulator's [optional motion preview](../docs/ethernet-api.md#optional-motion-preview-simulator)
to animate the estimated leading X without polling. It corrects the estimate
on fresh samples, stops at the reported target or after 1.15 s without a new
sample, and hides untracked stock. An operator position request also updates
the estimate. Diagnostics and job calculations continue to use reported data.

## Live diagnostics

Tap **Diagnostics → Pop out ↗**. Move the window beside the main view or onto
another display. It requests always-on-top placement and shares the main
socket. One-second status updates continue when changing pages. **Get position**
requests an immediate snapshot without starting a position stream. The monitor
shows commanded positions, signed torque, motor states, manifold pressure,
spindle RPM, E-stop, faults and lineal tracking. A lost connection clears
the readings. Moving focus away from Manual ends a held jog. Closing the
monitor leaves the job alone. Closing the main window also closes the monitor.

## Controller settings

From Settings, tap **Controller settings** to edit the local
[machine draft](../controller/machine-config.jsonc). Tap **HMI settings**
to return. Scroll the section list and field list independently. Tap a number
to edit it or a boolean to toggle it. **Clear** restores JSON null. **Save
draft** writes the changed values atomically. **Reload file** reads an
external edit and asks before discarding pending changes. Unsaved edits stay
in memory across navigation and are lost on exit.

The editor uses the checkout path recorded at build time. Set
`LPM_MACHINE_CONFIG` to an absolute JSONC file path for a separate local
copy. Protocol identifiers, section order and point counts are structural.
Change these in a text editor when adding or removing records. Review
annotations remain intact, including OPEN and VERIFY after a value changes.
See the [hardware review checklist](../docs/machine-config.md).

### Transfer and startup

**Transfer…** sends the saved schema 2 draft after operator confirmation.
Verify the machine identity, calibration evidence, travel, outputs, coast and
stock path first. Unset values block transfer. The checked-in draft remains
incomplete. Never substitute a test fixture for the machine configuration.
Qt assigns a new revision, sends compact records in order and waits for
each individual completion. It can abort before commit. A failed record
ends the attempt. Reconnect queries current state without resending commands.

After commit the app archives the submitted draft next to settings, keyed
by endpoint and revision. The saved draft, archive, physical revision and
current revision must agree and the peer must confirm commissioning.
If a commit reply is lost without an archive, verify the state and transfer
again under a fresh revision. A matching number alone cannot establish
machine identity. **Startup** is a separate operator request. On a machine
image the general record supplies the tolerance and spindle idle settings.
The axis records supply individual jog limits. Zero disables jogging.

## Manual tests and tool touch-off

- **Spindle test** uses a dedicated unloaded hold. Select axis, speed and
  tool before starting the standalone spindle. Wait for RPM feedback, then
  hold a test direction. Each renewal explicitly requests test mode. Release
  stops both. The ordinary Axes jog remains unavailable with a spindle on.
- **Lights & beep** offers independent timed pulses for each lamp and buzzer.
  Tap the channel to cycle it, enter on/off milliseconds and count, then
  start or stop the selected channel. Zero count repeats until stopped.
  Pulses can persist across disconnect. Fault red has priority.
- **Tool touch-off** follows the [square-stock procedure](../docs/tool-touch-off.md).
  Enter the measured setup, confirm loading and check length and seating.
  Each press moves one requested increment. Confirm two contacts per axis
  with a back-off and approach between them. **Save review** writes a separate
  JSON file beside settings. It never applies offsets. Withdraw before
  confirming ejection. The controller must advertise support. The stock
  machine build refuses these loaded steps. The simulator can rehearse them.

## HMI settings and history

On first launch the app writes `$XDG_CONFIG_HOME/lpm/settings.json` or
`~/.config/lpm/settings.json`. Use Settings to edit, save or reload the same
file. Save while unloaded with spindles off, then run startup. Invalid settings
block new production. Toggle sash and frame entering ends independently.
Both default to 2 for testing. Verify saw setup before any future machine use.

The scanner button cycles detected serial devices and an empty sample-only
option. Configure matching baud (default 9600), 8N1 and CRLF, CR or LF suffix.
The file also holds the loopback TCP port, calculation timeout in ms, and
reserved workbook path. Only the test calculation source is enabled.
The adjacent history.jsonl records a measurement event with UTC time, nominal
and actual mm, tolerance, ID and profile per measured cycle. Join later events
by cycle UUID to distinguish finished, ejected and interrupted work. A missing
final event can indicate an interrupted session.

## Input and workbook boundary

The proposed UTF-8 scan format uses one complete line, at most 2048 bytes.
No embedded commas, semicolons or line breaks in text fields. Example with an
optional extra hole follows.

```text
LPM1,83710,Smith,E,sash,TT,L,RH,1274.2,45,45;3,982.7,18.2;
```

Fields are version, ID, name, letter, profile (sash or frame), family (TT),
member (T/B/L/R), exterior hinge side (LH/RH), nominal tip-to-tip mm and saw
angles 1 and 2 (unsigned 0 or 45 degrees). The vertical member on the hinge
side is Hinge and its opposite is Gear. The default entering end selects the
leading angle. For the provisional fixture, frame has the long face up and
sash down. Each optional record adds an operation number, X mm from the
leading tip and Y mm. Only Home and Production accept new scans when ready.
To exercise this example, use `stock 1273.8` in the simulator console.

[Calculation and Result](job.h) define the integration boundary. After checking
the measured length with the [shared minimums](job_validation.h) and the
inclusive tolerance, Qt supplies nominal and actual lengths, orientation,
member, handing and job identity. The future workbook owns hardware selection,
trim rules, rebate and mounting offsets, shear blocks and final coordinates.
It must return fresh ordered rows for the request. Label extras are appended
by Qt exactly once. The local XLSX remains untouched and is not evaluated.

Scans use X = 250 and X = measured length minus 100 mm. The sample
buttons add four evenly spaced locations between those two. Sample sash
also countersinks the last location, making seven steps at six positions.
Simulator Y uses the fixture's zero offset. Operations 1–5 use test drill
spindle 1 at 9,000 RPM, Z 5 to 22 mm, feed 15 mm/s. Operation 4 adds a test
countersink step on spindle 3. Unknown codes and rows outside the fixture
block the whole list. Actual face conversions, tool codes, depths, motion
limits, clearances and offsets need separate verification.

## Recovery and test coverage

- The first reply has a 3 s deadline. After acceptance, matching status
  renews a 4 s completion deadline, including pending Pause or Cancel.
  A 2.5 s stale link is handled separately. A paused `awaitStock` with
  the original active request waits for the operator indefinitely while
  heartbeats continue. **Resume will restart feed wheels**. Cancel ends
  that load. A reconnect never replays it. Rehearse using `feed empty`
  and `feed ready` in the simulator console.
- Cancel during drilling prevents further scheduling. Count the final
  completed hole once, then await explicit Eject. During reported servo
  recovery Qt warns of possible motion and blocks startup and Resume.

- A stale link, wrong source or invalid session prevents new commands.
  Recheck the status and tracked load after reconnect. Never replay a move
  or ejection. Release, cancellation, focus loss or navigation stops jog
  renewal. The simulator's 500 ms lease provides a second limit.
- An E-stop or fault blocks production. Clear the physical cause in the
  simulator, acknowledge, check references and run startup. Acknowledge
  cannot resume production. A failed calculation leaves stock undrilled.
  Operator ejection requires a valid tracked load.
- CTest uses temporary settings and ephemeral simulator ports. It exercises
  the Qt client and the QML screens with synthetic pointer input. For a manual
  check send `estop on` and `estop off` in the simulator console and confirm
  no automatic restart. Check the actual Fedora display, USB reader, touch
  cancellation and glove use on the NUC before deployment.

### Pneumatic output testing

Open **Manual → Pneumatics** in Simulator or Machine mode. Tap any combination
of Clamp 1–8 (CCIO B0–B7) and Air burst (I/O-1). Tap again to switch off.
The screen displays requested output levels. Clamps 5–8 are reserved for
future hardware. **All off** clears the test outputs. Monitor stays read-only.

The physical peer must advertise the optional [API extension](../docs/ethernet-api.md#optional-manual-pneumatic-test-v1-provisional).
Build the motion-disabled ClearCore test image from the repository root with

```sh
arduino-cli compile --fqbn ClearCore:sam:clearcore \
  --build-property 'build.extra_flags=-DLPM_ETHERNET_COMMISSIONING -DLPM_PNEUMATIC_TEST' controller/LPM
```

Look for the `pneumatic-test-` firmware build prefix. The standard machine
and mast-only builds omit this feature. No homing or configuration transfer
is needed. Check the CCIO link, optics self-test and clear beams. This image
shows the raw pressure signal and has no calibrated pressure cutoff.
The independent hardwired E-stop and supply valve remain essential.

Leaving the page or losing focus requests LOW for all nine outputs. Firmware
also requests LOW on disconnect, a three-second renewal timeout, a blocked
beam, fault or E-stop. After clearing the cause, acknowledge any latched
fault and tap again. No output resumes automatically. A broken CCIO link
can prevent delivery of LOW. Physical valve positions are unsensed.
Before relying on the mapping, verify the individual pins, release behavior,
disconnect and E-stop response on the bench. Machine testing is pending.
