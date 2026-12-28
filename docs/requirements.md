# Requirements and open decisions

## Product goal

Build a new controller that safely runs and maintains the LPM while treating
the legacy ClearCore sketch as behavioral reference only. The new system must
support controlled manual setup before it supports unattended production work.

## Linear units

| Where | Position, length and offset | Feed and velocity | Acceleration |
| --- | --- | --- | --- |
| Drawings, spreadsheets, HMI, saved configuration, API and simulator interface | mm | mm/s | mm/s² |
| Firmware physical calculations | integer µm | µm/s | µm/s² |
| ClearCore motor commands and step references | counts | counts/s | counts/s² |

Use explicit unit suffixes such as `xMm` externally and `xUm` internally.
Display ordinary dimensions to one decimal place. Keep the original precision
when saving, sending or reloading values. Display rounding must never change
a stored calibration. Internal resolution does not establish machine accuracy.

For example, 123.4 mm enters the controller as 123400 µm. A legacy value of
1234 represents that distance only if its source unit is decimillimeters.
One decimillimeter is 0.1 mm or 100 µm. Spindle speed remains in RPM.

## X coordinate convention

Machine X increases rightward from spindle 2 as viewed from the front.
Part X starts at the furthest leading tip (including miters) and increases along the stick toward its
trailing end. A hole at part X = 250 mm passes under spindle 2 when the
entering datum reaches machine X = +250 mm. For the same hole at a spindle
centered at machine X = −50 mm, the entering datum must reach +200 mm.
The second spindle location in this example is hypothetical.

Limit X speed to **1,500 mm/s** in either direction for every operation.
The controller rejects higher configured maxima. Lower measured or
job-specific limits can apply. This is a command limit, with no independent
measurement of stick velocity.

## Functional requirements

1. **Controller ownership:** ClearCore owns low-level motion, I/O, interlocks,
   and machine state. The HMI requests high-level actions and shows status.
2. **Diagnostics first:** The first HMI and simulator release supports machine
   state, faults, recovery, I/O visibility, manual operation, and calibration.
   Each requested startup must check all three emitter/receiver pairs
   before motor initialization. Leave emitters on afterward. Continue
   sampling the beams without pulsing them during normal operation.
3. **Manual motion:** Operators can select an axis and use both hold-to-run
   jogging and fixed increments. Only an explicit unloaded test hold can
   accompany a previously started, at-speed standalone spindle.
   Calibration disables all spindles and limits
   motion speed.
4. **Guided calibration:** A guided routine sets individual X, Y, and Z offsets
   for all three tools plus movable laser/beam and motion-system references.
   It guides a safe approach to a test stick, accepts operator contact
   confirmation, verifies the proposed offset, and saves accepted values.
   Use [square-ended test stock](tool-touch-off.md), compensate side
   contacts by the measured radius and keep spindle mounts separate from
   tool length. Roller tops define Z zero. Use a single park for automatic
   travel with all three tips at least 5 mm below the roller tops.
5. **Clamp management:** The controller tracks both lineal ends and manages
   wheeled clamps so neither a lineal end nor a wheel enters an unsafe zone.
   During ejection the manager releases each wheel according to lineal
   position, profile and end cut. Ejection must never release all clamps
   as a starting step. During measure-first loading, defer the infeed wheel until beam 1
   clears and X stops. Lower each eligible wheel as soon as full support
   is available. Keep the stick seated through homing and positioning.
   Allow unsupported initial entry and final exit. Calculate ejection
   travel from the measured length, tracked position and calibrated exit.
   Limit the provisional 1,200 mm/s seek by axis and clamp constraints.
   Slow continuously to at most 500 mm/s at least 30 mm before estimated
   loss of grip, allowing for trailing miters. Verify both tuning values.
6. **Recovery:** After E-stop release, the HMI presents a recovery message. An
   operator acknowledgement precedes ClearCore re-enabling the axis servos.
   Block motion until every enabled servo reports settled ASG feedback and
   step output is idle. Discard load tracking and never replay an interrupted
   operation. With retained references E-stop recovery requires no homing.
   A ClearCore restart does,
   because its StepGenerator position state is lost.
7. **Job validation** requires at least 400 mm tip to tip for frame, 350 mm for square mullion,
   450 mm for sash and 500 mm for door sash, inclusive. Check supplied lengths in the HMI and again
   in firmware. Allow an explicit measure-first request for unknown stock.
   Allow at most 60 seconds from load acceptance for beam 1 to break.
   If empty feed expires, stop the wheels and wait for explicit operator
   Resume to retry that load. Never retry a tracking or sensor fault.
   Stop and fault if beam 2 or 3 breaks first or at the same sample during
   the seek. Use beam 1 restoration to measure and reject undersize stock.
   For [API v1](ethernet-api.md), measure every stick before drilling.
   The HMI compares the full result with the job using a configurable ±1 mm
   inclusive default. On a match it requests processing automatically. A
   miscut stays undrilled until the operator requests ejection. The
   controller must independently check the measurement before drilling.
   A future barcode carries lineal/job data. ClearCore
   measures lineal length independently with beam data and compares it with the
   barcode before machining.
8. **Simulator:** A machine simulator exposes the same command/status contract
   as ClearCore so the Qt HMI can be developed and tested without hardware.
9. **Spindle speed monitoring:** Measure the active spindle's RPM. Fault and
   pause the operation if it remains outside the configured expected range or
   feedback becomes unavailable. A guided HMI calibration should map spindle
   RPM to analog command for each drive.
10. **Axis torque:** Read and display each axis's signed measured torque as a
    percentage of peak rating when valid HLFB measurements are available.
    Provide separate normal and cutting-feed bands and delays for each
    axis. A sustained violation latches a fault. See [HLFB scaling](hardware.md).
11. **Independent operations:** Provide separately callable operations to find
    either end of a lineal, machine a hole using a specified tool, X/Y position,
    RPM, Z start/stop and feed, and eject the lineal. Do not automatically run
    the legacy fixed end-hole patterns.

## Non-functional requirements

- Motion, communication, and fault supervision must remain responsive during
  every operation.
- Every automatic move needs explicit prerequisites, completion criteria,
  timeout/fault behavior, and recovery state.
- Configuration must be traceable: unit, physical reference, valid range,
  calibration method, revision, and verification result.
- The HMI owns persistent configuration on the NUC and sends it to ClearCore
  at startup. ClearCore validates it and refuses automatic operation until the
  required configuration is supplied. The [schema 2 transfer](ethernet-api.md#machine-configuration-transfer)
  stages a complete revision in ClearCore RAM. Keep tool-length corrections
  separate from spindle mounting offsets. A local commissioning decision
  remains necessary before enabling any transferred physical settings.
- The HMI must make machine state, active faults, required acknowledgement,
  and unavailable commands understandable to an operator.

## Open decisions

- Future option — turn off laser emitters after prolonged inactivity.
  Define idle eligibility, wake-up delay and fresh clear-path checks before
  enabling any motion. Never treat an intentional dark interval as stock.
- Verify the [v1 implementation](ethernet-api.md) on isolated hardware, including
  command latency, disconnect detection and machine network access controls.
- Confirm the physical pin map, CCIO board topology, wiring, and spindle-drive
  enable/fault polarities.
- Define each material type and its verified clamp-clearance zones.
  Specify required drilling
  support near each end.
- Define numerical jog speeds, increments, Y/Z soft limits, calibration acceptance
  tolerances, and validate the provisional machine pressure requirement of
  greater than 30 psi against the gauge and clamping requirements.
- Define spindle speed tolerance, spin-up timeout, sustained-deviation interval,
  feedback freshness, calibration method, and operator recovery procedure.
  Determine which tool-breakage or crash conditions RPM feedback can detect;
  it is not guaranteed to detect every failure.
- Define signed torque limits and timing per axis and how loss of valid torque
  measurement should affect motion. Static asserted HLFB is not zero torque.
- Decide whether to wire ClearCore control of the safety relay/pneumatic supply
  and, if so, define the hardwired safety boundary and validation plan.
- Specify the barcode schema and verify measurement accuracy against the job tolerance.
- Build a verified BOM with purchase links.
