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

The [ClearPath MC/SD manual, pp. 56–57 and 75](https://teknic.com/files/downloads/clearpath_user_manual.pdf#page=75)
describes ASG-Position with Measured Torque and Enable Actions. Position
Recovery after bus loss depends on uninterrupted POWER4-HUB logic backup.
The manual describes possible return on main power restoration. Verify
the actual enable state and timing before relying on operator acknowledgement
to delay motion. Air may also return independently. Software cannot prove
continuity of backup power or retention of encoder and step references.

The installed ClearCore 1.7.1 library and Teknic's
[MotorDriver implementation](https://github.com/Teknic-Inc/ClearCore-library/blob/master/libClearCore/src/MotorDriver.cpp)
distinguish enabling from ready. Ready can include PWM torque feedback.
AtTargetPosition also depends on the previous move type. For previously
homed axes, require disabled, deasserted HLFB and idle steps before
acknowledgement. Only clear the reviewed cancellation alerts for E-stop,
disable or an alert-blocked move. Retain MotorFaulted and limit alerts
for independent diagnosis. Require each axis enabled and ready, no alerts
or active E-stop sensor, idle step generator and steady asserted HLFB.
Verify the actual 482 Hz ASG mode and the MSP in-position window and
settling time. A second E-stop, link loss, fault or motion timeout during
recovery disables axes and requires fresh fault handling.

With retained references, normal E-stop recovery does not require rehoming. A ClearCore restart does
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
the remaining support area at both ends. The X command ceiling is 1,500 mm/s.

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
- Ordinary jogging requires spindle off. Only the explicit unloaded
  [standalone test jog](ethernet-api.md#standalone-spindle-test-jog) may
  accompany an already running spindle. Verify tooling clearance, travel
  limits, stop distances and guarding before commissioning. Both commands
  stop on release, lease expiry, link loss, Pause or fault. Verify enable
  removal, actual coast time and no restart on Resume independently.
  The controller cannot sense a clear work envelope from clear beams alone.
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

## Loading and ejection checks

Verify seating through the longer unsupported entry to clamp 2 with
each profile. Inspect for riding up, slip and lost beam alignment.
During measurement keep clamp 1 raised through B1 clearing and the
subsequent X stop. Confirm a blocked or missing transition never enables
clamp 1. Verify that reversal waits for pending valve timers and that
door sash cannot enter a lowered wheel. Confirm lost support after seating
stops motion and invalidates tracking. Inspect, acknowledge and reload
only after resolving the cause. Timers do not prove cylinder position.

Start with all beams clear. During empty feed, a downstream beam before
or simultaneous with beam 1 trips `BEAM_ORDER`. When an empty seek expires
with all beams clear, stop X, retain homing and hold the accepted request.
The operator must check the entry and path before Resume, which restarts
feed. Verify that blocked beams inhibit retry, no timer restarts motion
and cancel exits the hold. A lost link during the hold discards the retry.
A stalled park or timeout after stock acquisition still trips `TIMEOUT`.
On a fault the supervisor stops motion, disables drives and invalidates
stock tracking. Inspect the stock path and sensors,
clear the cause, acknowledge and request a fresh load. Never auto-retry.
Verify both downstream inputs individually, simultaneous breaks, missing
stock, a stuck receiver and X jog lease expiry during commissioning.
X has no absolute travel cutoff. Check stock detection and timeouts
separately from Y/Z soft limits. If jog renewals cease, the running loop
stops the jog after 500 ms. Require a fresh deliberate hold to restart.
A stalled loop may allow the full finite command to execute.

Verify the shared backoff and fine approach for both end cuts. Check
beam 2 clearance and the final release with short and long pieces.
For [tracked ejection](ethernet-api.md#tracked-ejection), verify the
speed transition before loss of grip for square and mitered tails.
Test a blocked B2 beyond the expected crossing, a rejected move extension
and timeout. Each must stop motion and invalidate stock tracking. Inspect
the outfeed and clear the cause before acknowledgment and fresh loading.
After the last drive loses contact, commanded travel cannot establish
actual exit. Check physical clearance independently. The 1500 mm/s
ceiling and 1200 mm/s seek request remain provisional for this controller.

## Motion conversion checks

Before operation, verify each axis scale, direction, commanded travel, rate
and deceleration against independent measurements. Check beam offsets and
eject travel at the actual loop frequency. The commanded travel threshold
does not account for slip or stopping distance. If travel conversion fails,
the task stops X and the supervisor latches an operation fault. Investigate
the position and configuration before acknowledgement and fresh end-finding.
Host tests exercise conversion and fault logic only.

## Startup laser check

The machine build requests all three emitters on at initialization.
With an empty path, each explicit startup disables axes and spindle
drives, commands all emitters off, then checks each emitter alone and
checks for darkness again after each one. Finally it commands all three
on and requires all three paths clear. Only then may the hub reset and
homing begin. Provisional startup timing is 75 ms to settle and at least 25 ms
of matching samples per pattern. The eight patterns take about 0.8 s at
a fast loop rate, longer with coarse polling. Verify all three channels
at this timing before use. The manual OPTICS pulses remain 500 ms. No automatic idle or periodic switching occurs.

A wrong pattern or service gap over 100 ms during the optical test
latches `LASER_CHECK_FAILED`. A blocked path during motor startup trips
`INTERRUPTED`. Motion stays disabled and homing remains invalid. On
failure or cancellation during the test the machine requests all emitters
on again. Verify actual outputs independently, especially after CCIO loss.
Inspect obstructions, alignment, wiring and timing. Clear the path,
acknowledge the fault and explicitly repeat startup. Acknowledgement alone
cannot start the axes. Do not interpret test transitions as workpiece edges.

Before commissioning, verify the polarities and timing below on isolated
hardware. Test stuck-clear, stuck-dark and crossed channels, obstruction
after restoration, E-stop and communication loss. Verify that no axis
enables before a pass. The host tests use simulated receivers only.

## Bench laser check

The passive USB diagnostic build reads receivers only. The optional
`check-empty` command belongs to the separate bench image, which has no
motion or homing task. It leaves emitters off.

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

The interlock trips on a single low or invalid sample. Initial qualification
and recovery require 100 ms at least 100 mV above the raw cutoff and, with
a curve, at least 1 psi above the pressure cutoff. A sampling gap over 25 ms
restarts pending qualification. These margins and times are provisional.
Host tests exercise threshold noise, gaps and invalid readings. Check the actual
switching point and repeatability against a gauge. ADC resolution may skip
these exact values. The bench diagnostic build only observes pressure.

## Mast outputs

The owner reports all three lamps and the buzzer installed and previously
tested. Verify A4 green, A5 yellow, A6 red and A7 buzzer with the installed
wiring and confirm permissible timing and buzzer duty before commissioning.
The main build delegates pulses to CCIO. TCP loss alone does not silence
a buzzer pattern. After reconnect, explicitly stop any unwanted patterns.
A latched machine fault cancels red pulses and requests steady red, leaving
other channels alone. After the cause clears and acknowledgement succeeds,
red follows its steady request. A canceled pattern requires a new command.
Test a fault during both ON and OFF phases. CCIO link loss can prevent the
physical indication. Verify actual outputs and link recovery independently.
These indications have no role in the hardwired stop circuit.

## Ethernet interruptions

These are provisional controller responses. The hardwired E-stop and safety
relay remain independent. Operator Pause allows continued movement and
cutting until the current action finishes. It is unsuitable for emergency stopping.

- On operator Pause the controller completes the accepted startup, move,
  measurement, end search, hole including retraction, or ejection. It then
  disables the spindle and holds before any next action. A jog or standalone
  spindle test ends on receipt of Pause. Resume requires operator action and
  does not restart a jog or spindle test. With stock loaded, the controller
  checks support and position reference before Resume. Pressure checks and
  fault supervision remain active. A waiting loader may continue turning
  until stock arrives or the configured timeout expires.
- Verify response order, final positions, spindle disable and absence of a
  next action in each phase. Test E-stop and local fault priority while
  Pause is pending. Host tests use fake drivers. Physical stopping behavior,
  spindle coast and recovery require independent hardware verification.
- A detected disconnect during active drilling finishes only the accepted
  hole if local interlocks permit. After Z returns to its start height the
  controller disables the drive and pauses. Between holes, loss disables the
  spindle and pauses a loaded job immediately. Reconnect, inspect the stock,
  load ID and status, then explicitly Resume or Eject. No request is replayed.
- Jog lease expiry, stop or disconnect cancels the jog. Loss during other
  motion or servo recovery latches LINK_LOST. [Cancel during a drill](ethernet-api.md#cancel-and-loaded-stock)
  finishes the hole through retraction if interlocks permit, disables the
  spindle and requires explicit ejection. Pause allows Resume. Neither is an
  emergency stop. Cancelling other active stock motion latches INTERRUPTED. Local pressure, feedback, clamp, drive and
  E-stop faults override any pending finish. The supervisor stops commands,
  removes enables, invalidates tracking and forces red. A fault can leave
  a tool in the material. Inspect the machine and restore safe conditions
  before acknowledging. Acknowledgment can re-enable homed axes and cause
  physical motion. It never restarts the job.
- On a normal completion, a spindle may remain enabled while the HMI is
  deciding the next hole. Reuse requires the same tool, direction, RPM and
  unchanged clamp coverage over travel. Otherwise the controller disables
  the drive and waits the configured coast interval. Ejection parks Z before
  feeding. A commanded stop, elapsed timer or completion event cannot prove
  standstill. Verify coast, offsets, all-tool clearance and work support.
- Test physical link removal, HMI shutdown, a stalled reader and a stalled
  HMI that still acknowledges TCP. The firmware drops a stalled output queue
  after 2 s or outstanding TCP data with no acknowledgment progress after
  3 s. These provisional checks cannot detect all application failures or
  guarantee an upper bound on detection. Jog has its own 500 ms lease.
- Before motion tests, measure maximum loop time, memory use and sensor
  freshness under sustained polling, burst traffic, retransmission and
  reconnects. ClearCore 1.7.1 drains received packets inside the wrapper.
  Verify the actual worst case against clamp timing and stopping distances.
  Exercise local faults during feed, retract and pause, verify output states
  independently, and confirm no automatic restart after reconnect or reboot.

## Physical settings and torque limits

A partial transfer must never alter the running configuration. Disconnect,
fault, blocked beam, abort or 30 s of transfer inactivity discards staging.
A failed replacement retains the last committed image. Resolve the cause,
query configStatus and restart the transaction if necessary. Successful
commit invalidates startup readiness. A local reviewer must independently
confirm the complete data and output permissions before any physical use.
No reviewer is installed in the machine sketch. The default locked result
cannot authorize startup, even if a client claims the values are verified.

Normal and cutting-feed thresholds use the same signed HLFB scale. Switch
on actual feed issuance and revert on completion or cancellation. Crossing
a band boundary starts its own delay. A missing measurement breaks the
continuous interval. A sustained excursion latches TORQUE, stops commands,
removes enables and invalidates tracking. Investigate the load, tool,
clamping and drive state before acknowledgment. Re-establish stock tracking.
The drive's configured torque limit remains independent.

Before commissioning, verify the signs and units of home, spindle and tool
corrections, moves at soft limits after rounding, and all three axes under
known normal and cutting loads. Verify current and pressure calibration
against instruments, including missing samples and values outside the curve.
Exercise incomplete and rejected transfers, power loss and disconnects.
Confirm no command or stored revision starts motion by itself. Host tests
exercise these policies with fake devices and establish no physical bounds.

## Shared Z park and touch-off

Roller tops define Z zero. Reject configuration if the shared parked step
violates travel or the Z motor home reference would leave less clearance
during Y homing. Verify the sign, scale, home position, full swept paths
and every installed tool projection independently. The nominal 5 mm margin
and 15 s startup phase limit remain provisional. A position command cannot
confirm tip clearance. Startup faults require cause removal and a new startup.

[Touch-off](tool-touch-off.md) is spindle-off only. A fresh square layout,
valid tracking and support, verified speed limits and a local path reviewer
are prerequisites. No reviewer is installed by default. The reviewer must
cover all three tools, actual stock shape, clamps, stopping distance and a
clear withdrawal path. Do not enable this with an unconditional callback.
Review motor following error and settling before using commanded positions.
Cancel or link loss during a step stops the operation and invalidates tracking.
Inspect stock and tooling, remove the cause and acknowledge before recovery.
Never infer an empty machine from a lost load ID. Verify interlocks, retreat
and interruption behavior under an approved commissioning plan before use.

### Isolated electrical commissioning

Follow the [commissioning checklist](commissioning-usb.md) before using
the separate USB sketch. Default INPUTS issues no actuator requests.
For each isolated output bank verify physical deactivation independently
on completion, IO3 stop, abort and link loss. A link fault locks out
further pulses until restart. Verify isolation before restarting.
Never connect valve loads to the dry test bank. Host tests do not
validate physical polarity, timing, energy removal or motor behavior.

## Ethernet mast commissioning

The isolated LPM_ETHERNET_COMMISSIONING image without LPM_PNEUMATIC_TEST keeps the hub request low,
requests disabled motors and spindle drives, does not configure clamp outputs
and rejects all network motion, spindle and pneumatic requests. A received
configuration cannot unlock them. Keep the [commissioning isolation](commissioning-usb.md#before-connecting)
in place through reset and both E-stop states. Independently verify wiring
and CCIO order. The hazardous energy controls remain external to firmware.

Boot with E-stop engaged latches ESTOP and requests red on healthy CCIO.
With verified isolation and an empty enclosed beam path, release and explicitly
acknowledge. Acknowledgement enables no motors. A nonblocking optical check
runs automatically when fault-free and requests all emitters on afterwards.
A mismatch is diagnostic in this image. Investigate before any further
machine tests. The production startup interlock remains separate.
An E-stop or fault cancels manual mast requests and requests emitters off
where communication permits. Detected TCP loss clears manual mast requests.
Broken CCIO requires restart. Verify physical state independently since
a lost connection cannot guarantee output removal. Commanded outputs and
electrical input levels do not establish safety function performance.

## Ethernet pneumatic commissioning

Adding LPM_PNEUMATIC_TEST enables the [manual test extension](ethernet-api.md#optional-manual-pneumatic-test-v1-provisional)
only with the motion-disabled Ethernet commissioning build. B0–B7 are the
eight valve coils. Only the first four are presently connected to clamp
cylinders. I/O-1 is the dust nozzle. All nine start commanded LOW. Neither
the hardwired supply solenoid nor its safety relay is an API output.

Before connecting actuators, verify the map and polarity on isolated test
loads per the [commissioning guide](commissioning-usb.md). Keep hazardous
energy isolated for electrical checks. Confirm the controller drops the
requests on page exit, all-off, lease expiry, TCP disconnect, a dark beam,
E-stop, fault and CCIO loss. Verify actual electrical levels independently.
A link or controller failure can prevent a LOW request from reaching hardware.

This image has no calibrated pressure interlock. Clear beams cannot establish
a clear work area. Both energizing and de-energizing a double-acting valve
can move the cylinder. Air restoration can also cause movement. The nozzle
can expel debris. The three-second software lease is not a safety function.
Use independent safeguards and an approved physical test procedure before
introducing air. Stop on unexpected behavior and isolate stored energy.

Clear the cause and acknowledge latched faults. A CCIO link fault requires
a restart. Require a passed optical check, all paths clear and a fresh
operator request. No previous ON state is automatically reapplied.
