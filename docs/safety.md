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

The current firmware implements a fault latch and an explicit acknowledgement
path. Its integration has only been exercised with fake hardware: the exact
servo recovery motion, stop behavior, and alert clearing require physical and
electrical validation. It does not resume an interrupted job automatically.

## Clamp faults and recovery

The owner reports energized-down outputs with no position sensors. Confirm
the channel mapping and measure the worst loaded lift and lower times,
including valve reversal, pressure variation and CCIO delay. The estimated
100 ms is provisional. Leave timing approval unset pending verification. Check that the required drilling wheels can settle within
the remaining support area at both ends. The X command ceiling is 1,000 mm/s.

Check both minimum lengths, a short reject, beam 1 stuck or clearing early,
reversals and final release under controlled commissioning conditions.
Verify handoffs at the worst allowed speed and pressure. The entry and
exit exceptions cover loading before first seating and ejection after the
last wheel. Loss of the last timed support elsewhere trips the supervisor.
A supplied short job fails configuration. A measured short piece trips
`LinealTooShort`. A wrong supplied length can remain undetected until beam 1
clears. Verify stock identity before relying on a supplied length.

A missed clamp deadline, unavailable position, beam mismatch or missing
required support at spindle start inhibits operation and trips the supervisor.
Travel ending short of the exit also faults. The supervisor requests axis
stops, disables drives and spindles, cancels the job and discards tracking.
The manager stops changing valve commands on fault. The hardwired E-stop
vents air independently. Existing commands can cause movement when air
returns. **The air-restoration sequence remains unverified.** Confirm actual
valve behavior, pressure loss, return of power and mechanical retention before
machine use. A software deadline check cannot stop motion during a stalled loop.

Investigate the cause and verify physical clearance and retention before
acknowledging. Servo recovery may move axes. Acknowledgement does not resume
the job. Clear stock and beams before requesting forward end-finding again before reverse search, drilling or
ejection. Host tests cover timed transitions, reference resets, disagreement
and missed deadlines. Verify beam locations, minimum grip, worst loaded valve
times, stopping distance, loop jitter and clearance on each profile and cut
independently before relying on the model.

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

## Motion conversion checks

Before operation, verify each axis scale, direction, commanded travel, rate
and deceleration against independent measurements. Check beam offsets and
eject travel at the actual loop frequency. The commanded travel threshold
does not account for slip or stopping distance. If travel conversion fails,
the task stops X and the supervisor latches an operation fault. Investigate
the position and configuration before acknowledgement and fresh end-finding.
Host tests exercise conversion and fault logic only.

## Bench laser check

The passive USB diagnostic build reads receivers only. The optional emitter
test is restricted to the bench image, which has no motion or homing task.
Do not use a receiver transition generated by an emitter test as a workpiece
edge. The existing machine build still energizes emitters at initialization.

Before any powered check verify the independent E-stop circuit, physical
isolation from actuators, laser precautions and an empty path. Confirm HIGH
enables C0/C1/C2 respectively and C7/C6/C5 read HIGH when dark. These are
provisional assumptions. The command itself cannot verify an empty path.

The optional test starts dark, lights one emitter at a time, and expects only
its matching receiver to change. It checks for all dark again after each
switch-off. Each phase allows 200 ms to settle and observes the remaining
100 ms, subject to loop timing. Verify both intervals against real devices.
A mismatch, low IO3, USB disconnect, CCIO loss or loop gap over 100 ms
aborts the test and requests the active emitter off. A stalled controller
or lost CCIO link can prevent that request reaching hardware. Verify actual
outputs independently. Investigate the cause before a new explicit test.
Restore the link and restart after CCIO loss. A passing pattern cannot prove
alignment margin, future sensor operation or adequate motion travel limits.

## Spindle alarm polarity

Confirm the healthy and fault logical states for each drive independently.
An asserted selected alarm rejects a drill request. During the drill cycle,
including positioning and the enable delay, the alarm trips the supervisor,
requests axes stopped and disables servo and spindle enables. The spindle
drive fault blocks acknowledgement until the selected alarm clears.
Configuration cannot change during a latched fault. Verify these transitions
with simulated inputs and independently check wiring and loss-of-signal
behavior. An open wire can resemble a healthy drive with some output modes.

## Machine pressure interlock

ClearCore requires pressure strictly above a provisional 30 psi threshold.
The starting cutoff is 4,500 mV at A-12 based on the historical gauge reading.
Verify the installed sensor and the pressure required for reliable clamping
before approving this setting. The analog reading cannot prove clamp contact.

Startup, homing, drilling and ejection requests are rejected at or below
the configured cutoff or above 10,000 mV. During those operations, lineal
tracking or recovery, the same condition latches a pressure fault and invokes
the supervisor stop. Restoring air may move cylinders. Verify physical state
and clearance before acknowledgement. Recovery requires an acceptable
reading and explicit acknowledgement. The interrupted job remains cancelled.

Host tests cover readings at the cutoff and 1 mV above it. Check the actual
switching point and repeatability against a gauge. ADC resolution may skip
these exact values. The bench diagnostic build only observes pressure.

### Isolated electrical commissioning

Follow the [commissioning checklist](commissioning-usb.md) before using
the separate USB sketch. Default INPUTS issues no actuator requests.
For each isolated output bank verify physical deactivation independently
on completion, IO3 stop, abort and link loss. A link fault locks out
further pulses until restart. Verify isolation before restarting.
Never connect valve loads to the dry test bank. Host tests do not
validate physical polarity, timing, energy removal or motor behavior.
