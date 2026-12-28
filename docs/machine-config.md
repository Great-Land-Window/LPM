# LPM machine configuration review

Edit [machine-config.jsonc](../controller/machine-config.jsonc) for the installed
machine. Search for **OPEN** to find missing measurements and decisions. Search
for **VERIFY** to find estimates, historical settings and nominal dimensions.
**SET** marks an identifier, agreed convention or chosen default. It does
not certify a hardware setting. Keep the [synthetic example](../controller/machine-config.example.jsonc)
for host tests only.

This is a working copy of the [schema 2 records](ethernet-api.md#machine-configuration-transfer).
The [Qt controller settings page](../hmi/README.md#controller-settings)
reads the draft and edits individual values locally. Saving changes neither
transfers the records nor starts the machine. The editor checks field types
and basic ranges. It cannot validate the full machine geometry, calibration
or relationships between settings. The controller rejects nulls.
Keep each missing field null until resolved. Record measurements with the
date, profile, installed tool, reference instrument and configuration revision.
Review the whole image before commissioning. The separate **Transfer…** action
uses fresh request IDs and a new revision, preserving the validated section
sequence. It sends plain JSON over Ethernet.
An accepted transfer alone does not authorize motion.

The simulator uses separate HMI settings for length tolerance and spindle
idle time. The HMI and draft use frame long face up and
sash long face down for paired 45° cuts. Verify the installed
orientation before commissioning. Saving a draft does not affect simulated
motion or overwrite the HMI preferences.

## Nominal CAD geometry

Use drive centers −385, −131, +123 and +376 mm relative to spindle 2.
The three beam centers (X, Z) in mm are (−308, 43), (+37, 57) and
(+37, 32). These are selected CAD defaults pending physical verification.
Keep the conservative full-height miter allowance for ejection.

During [reference calibration](#reference-lineal-procedure), locate B1
relative to spindle 2 independently. Use the reference stick to measure
B1-to-B2 and B1-to-B3 separately. Save all three X coordinates individually,
even if B2 and B3 differ. A known length alone cannot establish absolute
machine X. Keep the CAD Z values unless separately measured.

## What to check first

1. **Check beam intersections from roller tops at Z = 0.** Beam 2 at
   Z = 57 mm can intersect a feature above a 52 mm clamp track.
   Use heightMm for wheel contact and overallHeightMm for the highest feature.
   Recheck the actual beam heights. Check that beam 2 crosses solid
   material on each section. Measure the outer tip's machine X at each
   required transition, including the leading and trailing beam 1 events.
   Square mullion copies the nominal beam centers provisionally.
2. **Check tool references before setting limits.** Establish X/Y/Z
   mounting corrections for each spindle, cutter projection relative to the
   reference tool, machine Z park and tip clearance. Only spindle 2 X is
   zero by definition. Verify increasing motor X feeds right. Check all scales
   and both travel endpoints after setting the home references. Historical
   total strokes do not establish signed Y/Z soft limits. Commission
   [continuous X feed](#continuous-x-feed) separately.
3. **Measure contact and timing.** Confirm the four valve assignments, actual
   contact within the hard wheel buffer, worst lift/lower times and maximum controller loop gap.
   Check the whole travel range, including reversal and loaded conditions.
   The nominal raised and fully extended wheel heights are 75 and 50 mm.
   The 52 mm profiles leave about 2 mm of nominal stroke. No stroke sensor
   verifies seating. Bound tracking uncertainty independently of job tolerance.
4. **Review layouts.** Viewed from the front, frame uses +45° entering and −45°
   trailing, long side up. Sash and door sash use −45° entering and +45° trailing, long
   side down. Verify loading against the [drawing](lineal-layout.html) and
   check whether stock can be flipped.
   Record the unsupported distance
   from each outer tip to usable contact for each wheel, excluding the
   30 mm buffer (includes hard wheel contact). Specify required seated wheels
   for drilling and check near-end holes. Verify all maximum lengths. Add a layout per additional cut
   pair. The 2 m drawing limit is unrelated to machine capacity.
5. **Verify drives, tooling and pressure.** Check each alarm's logical
   ClearCore reading in healthy and fault states. Confirm the LOW pulse
   interpretation on A9/A11 and the 0–10 V feedback on A10. Calibrate
   speed response, cutting feeds, RPM bands, feedback delays and coast
   times. Establish separate signed torque bands and delays for ordinary
   motion and cutting on each axis. Check HLFB scaling against motor settings.
   Record rising and falling pressure readings in the [gauge log](pressure-calibration.csv).
   Review the provisional 60 s motion timeout against observed durations.
   The separate 60 s empty-feed window pauses for operator retry.
   Jog and reverse tests
   remain disabled in this draft. The owner requests mast commands and
   unloaded standalone RPM tests after commissioning. The shared 20 mA
   full-scale command gives 10 V. Verify individual drive response.
   The machine-wide cutting feed ceiling is 5 mm/s (300 mm/min). Set
   each cutter limit independently at or below that ceiling.
6. **Check ejection.** Measure a usable exit coordinate downstream of
   drive 4 (+376 mm). Verify actual clearance once grip is lost. Legacy
   ejection advanced 10,960 counts after the seek, roughly 410 mm of
   relative travel. That distance cannot establish an absolute exit X.

### Ejection tuning goal

Feed quickly while the drive wheels have grip. Reach a gentle release
speed before the trailing end loses contact with drive 4. Tune against
observed coast on the outfeed rollers. After release, commanded wheel
travel cannot measure stock travel.

The draft uses [tracked ejection](ethernet-api.md#tracked-ejection).
The provisional fast ceiling is 1200 mm/s and the release ceiling is
500 mm/s. The 15 s timeout covers both speeds. The commanded exit is
+450 mm, 74 mm beyond the last drive center.

For a square tail, plan for release speed at least 30 mm before the
+376 mm drive center. For a miter, subtract the full horizontal span
of the cut (overall height × absolute tangent of the angle from square).
A 45° frame loses up to 68.5 mm of assumed grip. Its nominal deadline
is therefore +277.5 mm rather than +346 mm for a square tail. These
are trailing-tip coordinates before uncertainty and rounding allowances.
The contact height of the actual drive wheel remains unverified.

The first motor command can stop by that deadline. ClearCore extends
the target to the exit with the lower speed cap as braking begins.
The trigger reserves a full stop from capped speed v at normal
acceleration a, plus one maximum loop interval of travel. At 1200 mm/s
and 2992.368 mm/s² the stop distance v²/(2a) is about 241 mm.
This deliberately allows more room than slowing to 500 mm/s alone.
The fast command remains finite if the update never arrives.

Verify actual deceleration and where the last wheel loses grip on both
cut directions and all profiles. Tune release speed for outfeed coast
and margin for earlier slowdown. Verify short and long stock, a start
inside the slowdown zone, blocked B2 and elapsed timeout. A clear B2
does not establish outfeed clearance.

### Clamp loading speed

Use the four CAD centers at −265, −75, +55 and +245 mm. Include hard
plastic contact in the 30 mm buffer. Verify that contact stays in this
allowance. The 2 mm tracking allowance is provisional. Run every loop.
The 10 ms maximum update gap is a watchdog threshold, not a polling delay.
Verify worst loaded response against the provisional 100 ms in both directions.

While length is unknown, hold clamp 1 up. Beam 1 breaking establishes
the leading tip only. Clamp 2 is the first eligible hold-down. Pause
for seating before continuing to fine homing. After B1 clears, validate
the measured span and stop X before making clamp 1 eligible. Normal
position and movement checks can still keep it raised, especially for
door sash. A job length from the HMI does not bypass this sequence.

The first active wheel is now 233 mm beyond B1 for square stock.
The estimated lift room at wheel 2 after all static allowances is
201 mm for square mullion, 219 mm for frame, 192 mm for sash and
175 mm for door sash. At 300 mm/s the estimated lift requires 33 mm.
Verify the longer unsupported entry span and seating before machining.

### Minimum lengths for handoff

With 190 mm spacing, two 32 mm allowances and 66 mm of travel for
lowering and lifting, the usable clamp track must span at least 320 mm
at 300 mm/s. Add the two cut insets to get the theoretical tip-to-tip
minimum. These estimates assume straight cuts and continuous contact.

| Profile and leading/trailing cuts | Inset per end | Handoff minimum | Selected floor | Planned load ceiling |
| --- | ---: | ---: | ---: | ---: |
| Frame +45°/−45° | 7.5 mm | 335 mm | 400 mm | 300 mm/s |
| Square mullion | 0 mm | 320 mm | 350 mm | 300 mm/s |
| Sash −45°/+45° | 52 mm | 424 mm | 450 mm | 300 mm/s |
| Door sash −45°/+45° | 69 mm | 458 mm | 500 mm | 300 mm/s |

Door sash still lacks 15 mm of static clearance at wheel 1 when B1
clears. Leave it up until material covers the full buffered zone. Check
this transition when reversing with a measured piece.

## Conversion notes

Sources include the [owner's dimensions](hardware.md#provisional-geometry-for-cad-review),
[production sketch](https://github.com/Great-Land-Window/LPM-legacy/blob/main/LPM_production.ino),
[axis definitions](../controller/reference/legacy-axis-parameters.h.txt),
[motion limits](../controller/reference/legacy-motion-parameters.h.txt),
[homing calls](../controller/reference/legacy-homing.h.txt) and
[archived cycle](../controller/reference/legacy-runtime.ino.txt).

| Item | Derivation and review decision |
| --- | --- |
| X scale | 2.67346886 counts per tenth mm × 10 = 26.7346886 counts/mm. Confirm under load. |
| Y and Z scales | 16 counts per tenth mm × 10 = 160 counts/mm. |
| Y zero | 950 / 160 = 5.9375 mm, rounded to 5.938 mm. |
| Z zero | (11219 − 250 × 16) / 160 = 45.11875 mm, rounded to 45.119 mm. This reproduces a 25 mm reference projection. Do not subtract it again in tool compensation. |
| Park and clearance | Park was −50 tenths = −5 mm. The original +18 mm intermediate position was specific to the sash cycle. Use one shared park with the longest installed tip at least 5 mm below roller tops. Allow 15 s per motor startup phase. See [touch-off](tool-touch-off.md). |
| Rates | The driver truncates positive rate magnitudes. X rates from counts round upward to the next 0.001 mm/s or mm/s² to reproduce the original integer command. Positions round to nearest µm. |
| X speed and acceleration | Original 24,000 counts/s ≈ 897.71 mm/s. The requested 1,500 mm/s ceiling and 1,200 mm/s eject seek supersede that setting. Acceleration and E-stop ramp each used 80,000 counts/s². |
| Y and Z limits | 15,000 counts/s and 1,000,000 counts/s² give 93.75 mm/s and 6,250 mm/s². Verify the drive setup and stopping behavior. |
| End references | +1950 and −400 were sash motor reference counts. The outer-tip coordinates at beam events are separate machine measurements. Both homing directions now set X to the corrected leading tip. |
| Cutter feed | The original sketch defines DRILL_Z_VELOCITY as 400 counts/s, or 2.5 mm/s. Its cycle enabled spindle 1. No maximum feed follows from that one operation. |
| Pressure | Historical 4500, 7100 and 9800 mV correspond to 30, 60 and 100 psi. The zero reading was only reported as below 2000 mV. The draft omits that point. Outside the table the firmware cannot interpolate pressure. Both thresholds are strict. |

See [safety and recovery](safety.md) for checks before any physical operation.

## Commissioning evidence still required

The installed-machine review and physical verification remain open. Keep
the stock commissioning gate closed. Record the firmware build, installed
configuration revision, date, reviewer, instrument and trace for each check
under an approved hardware test plan. Host fakes cannot verify these items.

| Check | Required evidence | Result |
| --- | --- | --- |
| Independent stop chain | Electrical drawing and measured sequence for IO3, safety relay, spindle enable removal, bus loss, retained logic, venting and air restoration | Open |
| Axis setup | MSP export for each SDSK, ASG-Position with measured torque at 482 Hz, move-done tolerance and dwell, homing policy, Position Recovery velocity and acceleration | Open |
| Enable timing | Trace bus return, continuous backup, three enable outputs, HLFB, settled physical positions and first new steps. Exclude uncommanded return before acknowledgement and new steps before all axes settle | Open |
| Reference retention | Compare expected and measured X/Y/Z before and after interruption. Establish response to lost backup, missed steps, shifted stock, drive alerts and controller restart | Open |
| Interruptions | Record repeated stops, fault during retract, recovery timeout, pressure loss and disconnect. Verify no replay, spindle disable and continued command inhibition | Open |
| Stock support | Verify each beam intersects each profile, clamp mapping, release and seating times, retained support and worst service gap under Ethernet load | Open |
| Preview | Compare commanded velocity, direction, anchors and time stamps against instrumented motion and the displayed segment, including speed changes and stops | Open |
| Production release | Close configuration gaps and complete [hardware review](hardware.md), [pin checks](pin-checklist.md) and [fault review](safety.md) before authorizing a physical build | Open |

If backup continuity or position retention is uncertain, inhibit routine
recovery pending independent inspection and re-referencing. No software
observation here proves uninterrupted motor logic power.

## Forward homing and square reference passes

In the [draft](../controller/machine-config.jsonc) the 300 mm/s loading
and 40 mm/s approach speeds are ceilings. The fine pass remains 0.375 mm/s,
with a −1.122 mm backoff at 3.741 mm/s. Use `forwardBeamOffsetMm: 0` for [geometry-based planning](ethernet-api.md#forward-geometry).
Verify the corrected tip after changing beam geometry.

For a straight cut with signed angle θ from square and outer tip at height
H, the machine X of the tip at beam i is Xi + (H − Zi) tan θ. Use the
actual tip height, which can differ from the clamp track. For rightward
feed with the nominal beams, approximate B1 to B2 and B3 travels are

| Leading cut | B1 to B2 | B1 to B3 |
| --- | ---: | ---: |
| Frame +45° | 331 mm | 356 mm |
| Square | 345 mm | 345 mm |
| Sash −45° | 359 mm | 334 mm |

The [profile heights](hardware.md#provisional-geometry-for-cad-review)
give the following projected outer tip positions, all in mm. The +45° frame
uses Z = 68.5 mm for its leading tip. The −45° sash uses the confirmed
roller plane at Z = 0.

| Layout | Leading at B1 | Leading at B3 | Trailing at B1 | Trailing at B2 |
| --- | ---: | ---: | ---: | ---: |
| Frame +45° / −45° | −282.5 | 73.5 | −333.5 | 25.5 |
| Mullion square | −308 | 37 | −308 | 37 |
| Sash and door sash −45° / +45° | −265 | 69 | −351 | −20 |

The [drawing](lineal-layout.html) uses the overall heights for the blue
outline and the clamp heights for the wheel track. The [draft](../controller/machine-config.jsonc)
omits explicit beam events so supporting firmware recomputes them when a
height, cut or beam changes. Check the projections against actual optical
intersections. Supply all four surveyed event positions for a nonstandard
profile. See the [height transfer and readback](ethernet-api.md#profile-heights).

### Reference lineal procedure

Target absolute X error of at most 0.5 mm over 2000 mm (250 ppm for
scale error alone). This is a goal, not a measured tracking bound.
After scale correction, independently check locations near 500, 1000,
1500 and 2000 mm on a separate measured reference of sufficient length.
Record signed errors on repeated passes, direction of approach, profile,
feed speed and whether trailing correction occurred. Compare forward-only
and reverse-referenced results separately. A correct total length cannot
establish midpoint accuracy. Investigate variable slip before changing
scale or reducing the clamp tracking allowance.


1. Use one independently measured, straight reference lineal with both
   ends square. Verify seating, optical coverage, and a reviewed square
   layout for its profile. This procedure uses rightward feed and the
   normal loading interlocks. It cannot commission an unconfigured machine.
2. On commissioned hardware, collect at least two separate successful
   square load completions under the same configuration. Between passes
   the operator explicitly ejects and reloads the same stick. Do not drill.
   Save only the matching completion records as NDJSON. Check for slippage
   or false transitions. The first B2 break is speed and sampling sensitive.
3. Run the offline [review tool](../controller/reference_lineal.py). Example
   values below are illustrative. Supply the installed X scale, measured
   length and acceptable repeat spread. Omit the last option unless B1 has
   been located independently relative to spindle 2.

```sh
python3 controller/reference_lineal.py passes.ndjson --length-mm 1000 --counts-per-mm 26.7346886 --spread-mm 0.5 --beam1-x-mm -308
```

4. The proposed scale equals the installed scale times mean B1 span divided
   by certified length. Beam spacings use the reciprocal correction. Reject
   inconsistent passes. Verify on another known length before updating the
   HMI configuration and recalculating layout events. No automatic writes.
   This test cannot identify Z heights, wheel locations, cutter offsets,
   absolute X without an anchor, or separate systematic slip from scale.

### Continuous X feed

Omit minPositionMm and maxPositionMm on X. The feed rollers have no
mechanical endpoints. Their counter before stock acquisition cannot tell
where the stick is. After referencing, X tracks the leading tip. Both
gantry axes still require measured signed limits.

Verify the empty feed timeout, beam order, clamp timing and speed caps
in both directions. Check the shortest and longest approved sticks through
both references, end holes and ejection. Verify downstream clearance
beyond drive 4 at +376 mm before setting exitXmm. Stock length limits
describe supported parts and remain required.

Test X jog stop, lease expiry and disconnect. The controller bounds each
jog command by its rate and operation timeout. The 500 ms lease depends
on loop servicing. Confirm measured stopping travel separately.

### Reverse homing commissioning

The draft selects [tracked staging](ethernet-api.md#trailing-reference-before-drilling)
with both staging fields zero. Fast and slow ceilings match forward
homing at 300 and 40 mm/s. They remain separately editable. Verify the
leading X reading against the projected trailing tip plus measured length.
Check beam coverage, backoff and fine clearing on each profile. Verify
the longest approach under clamp speed limits within 15 s per phase.
The initial loading wait remains 60 s.
