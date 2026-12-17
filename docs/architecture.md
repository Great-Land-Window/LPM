# Proposed architecture

## Responsibility boundary

    Qt touchscreen HMI  <---- versioned Ethernet API ---->  ClearCore controller
            |                                                     |
            |                                                     +-- motion state machine
            +-- same API --> machine simulator                    +-- clamp manager
                                                                  +-- spindle manager
                                                                  +-- I/O and fault monitor
                                                                  +-- calibration manager

The HMI may request operations such as entering manual mode, jogging, starting
guided calibration, acknowledging recovery, or loading a job. ClearCore decides
whether prerequisites are satisfied and executes the resulting sequence. The
HMI must never become the source of direct pin sequencing.

## Controller modules

| Module | Responsibility |
| --- | --- |
| Machine state | Owns top-level states such as boot, safe, recovery-required, manual, calibration, automatic, and fault. |
| Motion manager | Validates axis commands, maintains soft limits, issues non-blocking moves, and reports progress/faults. |
| Clamp manager | Tracks lineal endpoints and material-specific exclusion zones; commands clamps only when clearance rules hold. |
| Spindle manager | Enforces mutually exclusive enables, command ramp-up/down, checks drive feedback, and owns tool selection. |
| Safety/I/O monitor | Reads E-stop, pressure, beams, drive faults, and I/O health; commands a safe state when required. |
| Calibration manager | Runs guided, spindle-disabled tool/beam offset routines and persists validated configuration. |
| API adapter | Translates Ethernet commands into validated requests and publishes versioned status/events. |

## Execution model

The legacy sketch blocks inside movement and sensor waits. The replacement
should use cooperative state machines and short polling slices instead. This
allows ClearCore to service Ethernet, check interlocks, monitor timeouts, and
advance machine states without losing responsiveness.

Every state transition should record:

- the command or sensor event that caused it;
- its preconditions;
- the commanded outputs/motion;
- normal completion criteria;
- timeout and fault outcomes; and
- the allowed recovery action.

## API and simulator contract

The API is not defined yet. Its initial surface should support:

- reading machine state, active faults, axis positions, I/O, and configuration;
- requesting safe/manual/calibration states and recovery acknowledgement;
- hold-to-run start/stop and bounded incremental jogs;
- starting or cancelling guided calibration; and
- receiving state and progress events.

The simulator should implement the same commands, state transitions, faults,
sensor events, and calibration data model. It need not simulate physics in the
first version, but must reject unsafe commands the same way as ClearCore.

## Configuration model

Store configuration as named, unit-bearing records rather than opaque motion
counts. Initial records include:

- per-tool X/Y/Z offsets;
- beam and laser positions relative to a named X datum;
- axis soft limits and calibration tolerances;
- material-specific clamp exclusion zones; and
- spindle/tool identity and allowed operating parameters.

The storage format, persistence medium, change approval, and rollback behavior
are still open design decisions.
