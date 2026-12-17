# Requirements and open decisions

## Product goal

Build a new controller that safely runs and maintains the LPM while treating
the legacy ClearCore sketch as behavioral reference only. The new system must
support controlled manual setup before it supports unattended production work.

## Functional requirements

1. **Controller ownership:** ClearCore owns low-level motion, I/O, interlocks,
   and machine state. The HMI requests high-level actions and shows status.
2. **Diagnostics first:** The first HMI and simulator release supports machine
   state, faults, recovery, I/O visibility, manual operation, and calibration.
3. **Manual motion:** Operators can select an axis and use both hold-to-run
   jogging and fixed increments. Calibration disables all spindles and limits
   motion speed.
4. **Guided calibration:** A guided routine sets individual X, Y, and Z offsets
   for all three tools plus movable laser/beam and motion-system references.
   It guides a safe approach to a test stick, accepts operator contact
   confirmation, verifies the proposed offset, and saves accepted values.
5. **Clamp management:** The controller tracks both lineal ends and manages
   wheeled clamps so neither a lineal end nor a wheel enters an unsafe zone.
   Initial clamp-clearance zones are hard-coded by material type.
6. **Recovery:** After E-stop release, the HMI presents a recovery message. An
   operator acknowledgement precedes ClearCore re-enabling the axis servos.
   Normal E-stop recovery does not require homing. A ClearCore restart does,
   because its StepGenerator position state is lost.
7. **Job validation:** A future barcode carries lineal/job data. ClearCore
   measures lineal length independently with beam data and compares it with the
   barcode before machining.
8. **Simulator:** A machine simulator exposes the same command/status contract
   as ClearCore so the Qt HMI can be developed and tested without hardware.

## Non-functional requirements

- Motion, communication, and fault supervision must remain responsive during
  every operation.
- Every automatic move needs explicit prerequisites, completion criteria,
  timeout/fault behavior, and recovery state.
- Configuration must be traceable: unit, physical reference, valid range,
  calibration method, revision, and verification result.
- The HMI must make machine state, active faults, required acknowledgement,
  and unavailable commands understandable to an operator.

## Open decisions

- Define the Ethernet protocol, authentication/network boundary, command
  framing, status schema, and error model.
- Confirm the physical pin map, CCIO board topology, wiring, and spindle-drive
  enable/fault polarities.
- Define each material type and its verified clamp-clearance zones.
- Define numerical jog speeds, increments, soft limits, calibration acceptance
  tolerances, and pressure thresholds.
- Decide whether to wire ClearCore control of the safety relay/pneumatic supply
  and, if so, define the hardwired safety boundary and validation plan.
- Specify the barcode schema and the permitted barcode-versus-measured-length
  tolerance.
- Build a verified BOM with purchase links.
