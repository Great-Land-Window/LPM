# LPM commissioning v1 — isolated electrical checks

Start with **INPUTS**. This USB-only sketch does not need a machine
configuration or the NUC. It has no axis enable, movement, spindle
command, hub relay or live pneumatic test. The production lock remains.
All pin assignments, timing and polarity assumptions need verification.

## Before connecting

Have a qualified person isolate hazardous energy using the site's
lockout procedure, dissipate stored energy and verify isolation.
Keep drive and spindle power, valve loads and compressed air isolated.
Use only the isolated controller and signal circuits needed for the
test. Inspect for unexpected outputs during boot and reset. Stop if the
wiring is uncertain or any unexpected movement or output occurs.
The E-stop and USB stop command cannot establish energy isolation.
See [OSHA hazardous energy control](https://www.osha.gov/laws-regs/regulations/standardnumber/1910/1910.147).

1. Extract the entire ZIP. Open LPM_Commissioning/LPM_Commissioning.ino
   with all headers beside it. Select ClearCore (tested compiler package
   1.7.1). Confirm selectedBank is CommissionBank::INPUTS.
2. Use Serial Monitor at 115200 baud with Newline. Send one lowercase
   command at a time and wait for its reply. No startup message is expected.
3. Send `help` and `status`. Expect LPM commission v1, INPUTS, CCIO=3
   and link=OK. Check physical board order A mast, B valves, C lasers.
   Count alone does not establish order. Missing link locks output tests
   until restart. Do not change cabling under power.
4. Record results in commissioning-results.csv. Keep the complete raw
   transcript with board identification, date and build selection.

## First session

| Command | What to observe |
| --- | --- |
| `inputs` | Raw IO3, DI6–8, A9/A11 levels, A10/A12 mV, C7/C6/C5 receivers |
| `watch`, then `report` | During 10 s observe one isolated signal change and return. Report counts both transitions and the longest loop gap in this sketch. Polling can miss short edges. |
| `faults` | Compare IO3 and DI6/7/8 with confirmed terminal states. Record raw states with E-stop engaged and released under isolation. Do not infer a working safety relay from IO3. |
| `pressure-sample`, then `pressure` | Query after at least 0.5 s. Record 50-sample min, mean, max mV and an independent reference. Use isolated instrumentation. Do not pressurize the valve bank. |
| `rpm` | A9/A11 logical widths and periods, A10 voltage. Spindle 2 estimates below 100 RPM display as zero. Raw mV remain visible. Display zero does not establish standstill. No fresh pulse is expected with stopped tools. Compare any isolated test stimulus against an independent reference. |
| `hlfb` or `torque` | X/Y/Z 482 Hz bipolar feedback. 125 tenths_pct means 12.5%. Static or unknown is not a torque reading. No motor power or enable is requested. |
| `beams` | B1/B2/B3 in order. A dark receiver with its emitter off cannot prove obstruction. |
| `outputs` | Bank, armed and active names, last requested action and optical masks. These are software observations only. |

### First installed INPUTS baseline

The operator reported E-stop engaged, drives unpowered and the hub relay
off. CCIO reported three boards and link OK. IO3 read 0. DI6–8 read
0/0/0 with drives off, so powered alarm polarity is still unknown.
HLFB was deasserted on all axes. INPUTS never commands I/O-2 HIGH to
power the hub. The downstream manifold transducer read 1965 mV.
Record repeatability separately from calibration. Releasing E-stop
can restore air and drive power. Keep hazardous energy isolated.

## Separate output checks

Only after verifying the wiring and isolated bench setup, select one
bank in the sketch by changing the right side of the selectedBank line.
Recompile for that bank. No USB command can change banks.

| Bank | Allowed names | Test |
| --- | --- | --- |
| INPUTS | None | Default, read only |
| MAST | green, yellow, red, buzz | A4/A5/A6 for 500 ms or A7 for 100 ms |
| OPTICS | laser1, laser2, laser3 | C0/C1/C2 for 500 ms. Use only with verified laser classification, appropriate controls and an enclosed clear beam path. |
| DRY_CLAMP | b0, b1, b2, b3 | One 500 ms electrical pulse. Disconnect solenoids physically. Use a compatible isolated test load. Never use this bank to actuate cylinders. |

Keep hazardous energy isolated through both IO3 states. Verify IO3
is logically low with the stop engaged, stable for at least 250 ms,
then send `observe-stop`. Verify high in the released state for at least
250 ms and send `observe-release`. If the sense differs, stop testing.
These observations are provisional and cannot verify safety functions.

For example in MAST, send `arm yellow`. Read the selected name and
duration. Only if correct, type the returned `run` command with its
six-digit code within 10 s. Each confirmation is single-use. Query
`outputs` after the pulse and independently check the terminal.
In OPTICS, wait at least 750 ms. Dark mask bits 1, 2 and 4 represent
B1, B2 and B3. Expect 7/6/7, 7/5/7 or 7/3/7 respectively. A mismatch
requires checking alignment, polarity and mapping before repeating.

`stop` requests cancellation and clears the observed sequence. The same
sequence is required after a detected USB loss or loop gap over 100 ms.
An active IO3 stop cancels the test. Link loss locks the session.
The selected pin uses a finite CCIO pulse. Software cannot guarantee
physical output removal on a broken link, frozen controller or wiring
error. Verify independently before reconnecting anything. Never rely
on closing Serial Monitor or on a software timer to remove energy.

## Next decision

Review the recorded input polarity, board order, receiver mapping,
feedback validity and output measurements before developing powered
tests. Axis direction, physical clearance, verified stop behavior,
pressure calibration and independent safeguards remain open. This
sketch cannot commission loaded motion or prove E-stop recovery.

## macOS Arduino CLI trial

From the repository root run `bash controller/mac-inputs.sh` to build and
identify exactly one ClearCore USB port. This step passed on Apple Silicon
with Arduino CLI 1.5.1 and ClearCore 1.7.1. It does not reset the board.

Build the local uploader once with `bash controller/build-mac-bossac.sh`
using Git, Python 3 and Xcode command line tools. This pins Arduino BOSSA
65c1438 and inserts 10 ms between the USB send command and payload.
The ignored controller/.mac-tools directory keeps it separate from Arduino15.

Only after the isolation checks above, closing serial monitors and confirming
the target, run `bash controller/mac-inputs.sh --upload`. This resets the
board and writes flash. The CLI recipe points directly at the local uploader.
Require successful verification and check help and status at 115200 baud.

On this Mac the original write failed verification on 200 of 288 pages.
Some 4096-byte blocks shifted by 45 bytes. A CLI path-only override also
failed verification. Direct patched BOSSA with offset 0x4000 verified all
288 pages and reset the board. Arduino CLI monitor then reported INPUTS
(read only), CCIO=3 and link=OK. The combined CLI recipe still needs a
hardware trial. Keep isolated on any failure and never skip verification.
