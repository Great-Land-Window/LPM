# LPM — Lineal Processing Machine

LPM is a planned replacement controller for a lineal processing machine. The
machine moves a lineal through driven wheels on the X axis, positions a shared
Y/Z gantry, and uses three spindles to drill or machine the lineal.

This repository contains early ClearCore firmware and design documentation for
the replacement controller. The active sketch uses tick-driven operations and
is not validated for machine use. The HMI and simulator are not implemented yet.

Use **millimeters (mm)** for drawings, jobs, configuration, operator displays
and external commands and status. Firmware represents linear dimensions in
integer **micrometers (µm)**. See the [unit convention](docs/requirements.md#linear-units).

## USB diagnostics on Windows

Open [controller/LPM_Passive/LPM_Passive.ino](controller/LPM_Passive/LPM_Passive.ino)
in Arduino IDE with the Teknic ClearCore board package. Keep its folder intact.
No source edits or build flags are needed. The separate LPM sketch defaults to
the machine build and energizes laser outputs. Review the
[bench setup and commands](controller/README.md#usb-bench-console) before use.
Set Serial Monitor to 115200 baud and Newline, then send `help` and `status`.

## Documentation

- [Working rules for contributors](AGENTS.md)
- [Legacy sketch review](docs/legacy-review.md)
- [Known hardware](docs/hardware.md)
- [Interactive front view and hole coordinates](docs/lineal-layout.html)
- [Requirements and open decisions](docs/requirements.md)
- [Proposed architecture](docs/architecture.md)
- [Safety baseline and limits](docs/safety.md)
- [Controller firmware and build instructions](controller/README.md)

## Current direction

- An Intel NUC touchscreen HMI, likely written with Qt, will communicate with
  ClearCore over Ethernet.
- ClearCore will own low-level motion, I/O, interlocks, and machine state.
- The first HMI and simulator scope is diagnostics, recovery, manual jogging,
  and guided calibration—not automatic production processing.
- A future data-matrix barcode supplies job data. ClearCore independently
  measures the loaded lineal with laser beams before machining.

## Safety notice

This is design documentation for a machine with rotating tools, moving axes,
and pneumatic clamps. It is not a safety validation, operating manual, or
authorization to operate the machine. Changes to wiring, emergency-stop
circuits, motion limits, or pneumatic controls require review and validation
by qualified people before use on a physical machine.
