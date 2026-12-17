# LPM — Lineal Processing Machine

LPM is a planned replacement controller for a lineal processing machine. The
machine moves a lineal through driven wheels on the X axis, positions a shared
Y/Z gantry, and uses three spindles to drill or machine the lineal.

This repository currently contains design documentation. It does **not** yet
contain replacement firmware, an HMI, or a validated machine-safety design.
The legacy ClearCore sketch is a behavioral reference, not an implementation
to copy unchanged.

## Documentation

- [Working rules for contributors](AGENTS.md)
- [Legacy sketch review](docs/legacy-review.md)
- [Known hardware](docs/hardware.md)
- [Requirements and open decisions](docs/requirements.md)
- [Proposed architecture](docs/architecture.md)
- [Safety baseline and limits](docs/safety.md)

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
