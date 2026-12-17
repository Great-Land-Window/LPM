# Safety baseline

## Purpose and limitation

This document captures the current design intent. It does not establish that
the machine meets any safety standard or that an implementation is safe to
operate. A qualified review of the installed wiring, mechanics, pneumatics,
motion limits, and control logic is required before physical testing or use.

## Existing hardwired behavior

The current design intent is that the normally-closed E-stop/safety-relay chain
does all of the following independently of normal software:

- vents pneumatic supply to the clamp-valve bank;
- removes the 75 V motor-bus supply;
- opens the enable paths to all three spindle drives; and
- retains 24 V motor-hub logic power so ClearPath position recovery remains
  available.

The hardwired E-stop path remains the final authority. Any future ClearCore
output connected to a safety relay or pneumatic-supply valve is supplementary
control, not a replacement for the hardwired path.

## E-stop and recovery intent

1. An E-stop removes energy through the hardwired path.
2. Releasing the E-stop restores the hardware path but does not authorize axis
   motion from the HMI.
3. The HMI displays a recovery-required condition.
4. An operator acknowledges recovery.
5. ClearCore then re-enables the axis servos, allowing their configured
   position-recovery behavior.

Normal E-stop recovery does not require rehoming. A ClearCore restart does
require rehoming because the controller's StepGenerator state is lost. The
implementation must make this distinction visible in machine state and test it
against the installed system.

## Manual and calibration controls

- Manual motion has hold-to-run jog and bounded incremental jog commands.
- Calibration runs with all spindles disabled and reduced motion speed.
- A calibration routine must establish a safe starting state, guide coarse and
  fine approach to a test stick, require explicit operator confirmation before
  recording contact, move to safe clearance, and verify before saving offsets.
- Soft limits, jog speeds, increments, pressure conditions, and calibration
  tolerances are not yet defined. Until they are, no numerical values in the
  legacy sketch should be treated as approved safety limits.

## Required interlocks for design

The implementation should not issue a motion or spindle command unless its
prerequisites are explicitly satisfied. The exact logic remains to be designed,
but must cover at least:

- E-stop and recovery state;
- motor and spindle-drive fault feedback;
- command/state compatibility;
- axis motion completion and timeout;
- pneumatic pressure and clamp position where applicable;
- beam/lineal state needed for clamp clearance; and
- exclusive spindle enable.

## Deferred wiring change

One remaining ClearCore I/O pin may eventually be wired to control the safety
relay and its pneumatic-supply solenoid. No such wiring change currently
exists. Before it is made, document the circuit, failure modes, de-energized
state, interaction with the hardwired E-stop, verification method, and review
owner.
