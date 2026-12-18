# Legacy controller review

## Scope

This review covers [LPM_production.ino](https://github.com/Great-Land-Window/LPM-legacy/blob/main/LPM_production.ino)
from the LPM-legacy repository. It records observed behavior for a replacement
design; it does not validate the sketch or the machine wiring.

The legacy production sketch was reviewed at commit
`ff37bdc3756dedce1031efbd90180675aa755905`. An archived structural split is
kept under `controller/reference/`; the active runtime has since been refactored
into separate nonblocking operations.
The same legacy repository also contains an earlier modular experiment
(`LPM.ino`, `LPM_board.*`, `LPM_motion.*`, `LPM_machine.*`, and
configuration files). Its pin mapping, tuning, and low-pressure bypass differ
from the production sketch and are not adopted as the installed machine baseline.

## What the sketch does

The sketch targets a Teknic ClearCore with three motor connectors:

| Axis | ClearCore connector | Intended role |
| --- | --- | --- |
| X | M0 | Drives the lineal through the wheeled feed system |
| Y | M1 | Positions the shared gantry across the lineal |
| Z | M2 | Positions the tool vertically |

At startup, it resets the motor hub, waits for E-stop release, initializes I/O
and CCIO boards, homes Z and Y, establishes adjusted Y/Z references, then
enables X. Its repeating production sequence is broadly:

1. Home one end of the lineal with laser/beam transitions.
2. Drill the first end using the first spindle and fixed hole locations.
3. Home the opposite end.
4. Drill the opposite end using mirrored fixed locations.
5. Release clamps and eject the lineal.

The sketch uses three laser emitters and beam detectors to find lineal ends.
It also has wrappers for spindle control, axis motion, and clamp outputs.

## Interfaces observed in the sketch

| Interface | Observed assignment |
| --- | --- |
| E-stop | ClearCore I/O-3, normally closed and active low |
| Spindle speed | I/O-0, 0–20 mA output converted externally to 0–10 V |
| Air burst | I/O-1 |
| Motor-hub power/reset relay | I/O-2 |
| Spindle direction | I/O-4, shared |
| Spindle enables | CCIO A1–A3 |
| Tower light and buzzer | CCIO A4–A7 |
| Clamp valves | CCIO B0–B7 |
| Laser emitters | CCIO C0–C3 |
| Beam detectors | CCIO C4–C7 |
| Spindle alarms | DI-6–DI-8 |
| RPM feedback | A-9–A-11 |
| Manifold pressure | A-12 |

This table must be checked against the physical cabinet before it becomes a
wiring specification. The sketch appears to expect multiple CCIO-8 boards but
does not stop when the discovered board count is unexpected.

## Design concerns to address

- **Blocking control flow:** Homing and motion contain unbounded loops. These
  can prevent prompt communication, supervision, and predictable fault handling.
- **Fault propagation:** Automatic alert handling is disabled. Motion wrappers
  report some motor alerts, but callers do not consistently act on a failure.
- **Pneumatic interlocks:** Manifold pressure can be read, but the production
  cycle does not enforce a pressure threshold before motion or drilling.
- **Clamp management:** The clamp-manager function is empty. The replacement
  needs a position-aware manager that preserves clearance around lineal ends.
- **Embedded geometry:** Tool, home, laser, beam, and hole-position constants
  are hard-coded and mix count and decimillimetre concepts.
- **Production workflow:** Hole locations and tool selection are hard-coded.
  The replacement must accept validated job data and make tool/clamp decisions
  explicit.

## Converting historical dimensions

Check the original call site. Legacy absolute X/Y/Z position functions multiply
decimillimeters by counts per decimillimeter. Relative moves take counts
directly. Multiply a decimillimeter distance by 100 for firmware µm, and
multiply counts per decimillimeter by 10 for counts/mm.

The provisional legacy scales are 26.7346886 counts/mm on X and 160 counts/mm
on Y and Z. For example, the legacy absolute park target `Z_PARK = -50`
means −5.0 mm, or −5000 µm, giving −800 Z counts. In contrast, the legacy
`Z_HOME_OFFSET` of 11219 is already in counts. These examples document
historical arithmetic only. Verify the installed axis scales before use.

## Keep as behavioral evidence

The following observed behaviors should be preserved or consciously replaced:

- Z homes before Y, then moves to a clearance position before lateral motion.
- The lineal end is located by a coarse beam move followed by a slower final
  approach.
- Only one spindle drive is enabled at a time, even though speed and direction
  signals are shared.
- The E-stop path removes pneumatic supply, motor-bus power, and spindle
  enables while retaining motor logic power for position recovery.

The new controller should express each behavior as a named state and attach
timeouts, fault outcomes, and recovery rules.
