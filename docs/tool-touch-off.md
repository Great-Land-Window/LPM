# Square-stick tool touch-off

The [offline wizard](../controller/touch_off.py) rehearses one tool per run.
It has no network connection. It prints command fields, assumes rehearsal
moves complete and prompts for recorded position replies. It saves a new
review file only on explicit confirmation. Run from the repository root.

```sh
python3 controller/touch_off.py tool-1-review.json
python3 -m unittest controller.tests.test_touch_off
```

## Operator workflow for the Qt HMI

Open **Manual → Tool touch-off** after startup on a supported endpoint.
Qt limits each step to 1 mm and speed to 1 mm/s or the lower configured
jog limit. The controller independently reviews each path. The panel keeps
readings only while the same load remains tracked. Losing the connection,
a fault or cancellation discards the session. Saving creates a review-only
file with the setup, commanded contact pairs in X, Y, Z order, load, date
and proposed offsets in the HMI settings directory. Record the installed
tool and gauge identity independently. No live offsets change.

1. Identify the installed tool, the profile and a seated, straight test
   stick with two 90° ends. Verify X feeds right. Confirm the specific
   square layout, beam intersections and clamping coverage. Check tool
   clearance for **all three cutters** throughout the proposed path.
   The stock firmware refuses loaded increments until local review.
2. Record the actual cylindrical contact diameter. A measured gauge pin can
   establish spindle center. Its projection applies only to that setup.
   Recheck Z with the installed cutter. An 82° countersink has no single
   side-contact diameter along its taper. Do not substitute its largest
   diameter or a nominal drill size for a measured contact diameter.
3. Select the leading or trailing end and specify the Y face coordinate
   and which side of that face the tool center occupies. The driven roller
   edge is Y zero. Enter a known mount or length correction and a reviewed
   repeatability tolerance and speed. No default contact thresholds.
4. On operator confirmation send `loadAndMeasure` with both angles zero.
   Check the measurement, load identity and seating. Keep spindles off.
   Follow the [loaded move contract](ethernet-api.md#square-stick-touch-off-clearcore-extension).
   Each operator action requests one increment, such as `y -0.1` in mm.
   Wait for completion. No continuous motion, replay or automatic probing.
5. At first contact with the X end, Y face or underside, confirm `touch`
   and capture a fresh stopped `getPosition` reply. Back off and approach
   each face again. Reject inconsistent readings. The offline prompts
   check for both directions on the repeat. They cannot establish physical
   separation, contact, seating or absence of tool deflection.
6. Review the proposal and raw readings. Require independent verification
   against the reference setup. The wizard leaves withdrawal and ejection
   to explicit operator actions. Apply reviewed values via a new configuration
   revision only after unloading, then verify startup and park again.
   Record the installed tool, gauge, date and configuration revision.

Example recorded position for the offline prompts, with values in mm

```json
{"v":1,"id":12,"result":"complete","sampleTimeMs":5000,"lineal":{"leadingXmm":-2,"trailingXmm":-502,"measuredLengthMm":500},"commandedMm":{"x":401,"y":2,"z":-1}}
```

## Calculation

Use the mean of each pair and round final corrections to 0.001 mm.
Position references are commanded values. The operator supplies the contact
observation. With radius R and positive X feed the formulas are as follows.

| Field | Calculation |
| --- | --- |
| offsetXmm | Leading tip X + R, or trailing tip X − R. Use the tracked end, never raw motor X. Spindle 2 stays at zero. Reject excessive residual. |
| offsetYmm | Commanded Y − (known face Y + signed R). R is positive when the center is on the positive Y side. |
| offsetZmm + toolLengthOffsetMm | Commanded Z at contact with the underside seated at roller Z = 0. Subtract the known term to determine the other. |

For example, a 4 mm pin touching a leading end at −2 mm places its
center at X = 0. If the mounting correction is +2 mm and the installed
tool touches the underside at commanded Z = −1 mm, its length correction
is −3 mm. The resulting tip reaches Z = −5 mm at gantry Z = −6 mm.
Another tool can require further retraction.

Future torque-assisted edge detection needs separate characterization of
HLFB noise, contact force, compliance, detection latency and stopping distance.
The existing torque fault limits remain independent.
