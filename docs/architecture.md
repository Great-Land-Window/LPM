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

The HMI is intended to keep configuration on the NUC and send it to ClearCore
at startup. The storage format, transfer protocol, change approval, and rollback
behavior are still open design decisions.

## Linear conversion boundary

The planned Ethernet adapter converts [external millimeters](requirements.md#linear-units)
to integer micrometers once on ingress and converts back for status. The
simulator must use the same external units. Keep physical coordinates in µm
until applying the calibrated counts/mm of the relevant axis. Never feed a
rounded HMI readout back into position tracking.

Startup, lineal end-finding, ejection and drilling exchange integer µm and
µm/s with the ClearCore adapter. The adapter owns the step reference,
converts µm/s² limits when accepting configuration and programs the drives
during startup. `axis_driver_units.h` handles conversion and `motion_task.h`
tracks the resulting motor commands. Only the driver retains the raw X marker
used for beam-relative travel. No task infers actual workpiece motion from it.

## Current firmware boundary

The ClearCore loop now ticks separate startup, forward/reverse end-finding,
single-hole drilling, ejection, and fault-supervisor tasks. These operations
are independently requested; the legacy fixed hole patterns are not run.
In-process C++
requests and readouts are defined in [controller/README.md](../controller/README.md).
There is no implemented Ethernet API or persistent HMI configuration yet.

## Part position and end angle

The controller treats the X tool offset as the spindle center in fixed machine
coordinates. For rightward feed the requested leading X is hole X plus tool X.
The controller converts the difference between that position and the last
anchored leading X into motor travel and adds the motor reference at the
anchor. Both drill validation and execution use this transform. X soft limits
apply in the configured motor reference frame. A change of reference must be
accounted for in commissioning those limits. The owner defines part zero
at the furthest leading tip, including on a miter.

During an uninterrupted positive homing approach, `beam_sweep.h` observes
both breaks for the leading end or both clearings for the trailing end. It
records commanded positions at loop sampling resolution. Let Δ be signed
machine travel at the beam 2 transition minus that at the beam 3 transition.
For a straight edge, the diagnostic estimate from square is
`atan2((X2 − X3) − Δ, Z2 − Z3)`. A positive angle puts the upper point farther
right. With the nominal 25 mm vertical spacing and equal X, beam 2 breaking
25 mm before beam 3 gives +45°. Use the actual calibrated X and Z separations.

The controller returns no estimate for a missing or unresolved pair. Homing
may reverse before the second edge, and the diagnostic never prolongs travel.
Loop timing, CCIO input latency, slip and profile features can bias the
estimate. At 1,000 mm/s each millisecond corresponds to 1 mm of travel.
No automatic rule selection or angle correction uses this diagnostic.

## Clamp tracking

Provisional until the machine layout and timings are confirmed. The ClearCore
loop checks faults and then services `clamp_control.h` before dispatching motion.
It owns the four installed valve outputs. Homing and ejection issue no valve
commands. The driver supplies the commanded X position in µm.

1. Start with clear beams and wait for the raise timers. Beam 1 establishes
   the leading tip. With unknown length, use only the span back to the
   corrected beam 1 clearing coordinate while it stays blocked. As soon as a
   wheel fits, command it down. Pause feed for the first seating timer,
   then maintain at least one settled down command through positioning.
   Wait for support and settled commands before fine approach.
2. Beam 1 clearing during forward travel gives the tip-to-tip distance from
   the tracked leading tip to the calibrated trailing tip. Check the profile
   minimum and configured maximum. Compare with a supplied length within
   configured uncertainty when available. For unknown stock, keep seeking
   after fine homing if needed. A square 330 mm sash clears beam 1 with its
   leading tip at +22 mm, 15 mm before beam 3. A 400 mm frame clears it at
   +92 mm. Correct an early measurement when anchoring to beam 3.
3. Measure displacement from a fixed motor reference. Forward beam 3 and
   reverse beam 2 must agree with the predicted end within uncertainty.
   Re-anchor both motor and machine coordinates together so a reference
   reset adds no travel. Neither commanded position nor timers detect slip.
4. Match each end by profile and signed cut. Keep footprint, uncertainty,
   margin and extra travel on both ends. Reserve lift travel only toward
   the approaching boundary using commanded direction and speed over the
   response time plus maximum loop interval. Bound that travel by the
   remaining positional move. A lift can interrupt lowering. Wait for a
   pending lift before lowering again or starting a new move.
5. Limit feed by the usable overlap at every adjacent pair divided by both
   valve times plus two loop intervals. Use the profile minimum until an
   unknown piece is measured. During unknown-length search also limit speed
   by the available distance from beam 1 clearing to each wheel divided by
   lift time plus one loop interval. At nominal centers the first gap is
   only 43 mm. At 1,000 mm/s this gives 43 ms against an estimated 100 ms
   lift. Actual limits require measured timings and profile clearances.
6. Keep tracking at idle and through drilling and ejection. Require the
   drilling mask and settled outputs before spindle start. Only the final
   downstream wheel may release without a successor during ejection.
   Completion requires the trailing tip past the exit and all wheels
   commanded up with timers elapsed. Then invalidate tracking.

See [commissioning inputs](hardware.md#provisional-geometry-for-cad-review).
No physical timing bounds have been established.
