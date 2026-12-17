# Hardware baseline

## Status and sources

This is an initial inventory from the legacy sketch and project discussion. It
is not a bill of materials or a wiring diagram. Part numbers, ratings, wiring,
and safety classifications remain to be verified against the installed machine.

## Motion and tooling

| Item | Current understanding |
| --- | --- |
| X motion | Driven wheels advance the lineal through the machine. A ClearPath SDSK servo is controlled through ClearCore M0. |
| Y/Z motion | A shared gantry positions all three spindles. ClearPath SDSK servos are controlled through ClearCore M1 and M2. |
| Spindle 1 | 500 W, 48 V brushless ER11 spindle; 9/64 in drill bit. |
| Spindle 2 | 120 V ER16 spindle and VFD; 3/8 in carbide burr end mill. |
| Spindle 3 | 500 W, 48 V brushless ER11 spindle; 82° carbide countersink. |
| Motor power | A 75 V bus is removed through the safety relay. A 24 V hub supply keeps motor logic and position tracking alive. |

The three spindle drives share a 0–10 V speed command generated from ClearCore
0–20 mA output and a direction signal. Each drive has an independent enable,
RPM signal, and fault signal. The design must enforce one enabled spindle at a
time.

## Pneumatics and clamping

- Eight double-acting solenoids are installed. Four currently actuate wheeled
  clamps that resist drilling force and prevent the lineal from riding up.
- Two single-acting solenoids are installed: one for the dust-clearing nozzle
  and one for pneumatic supply to the clamp-valve bank.
- The pneumatic-supply solenoid is in the hardwired, normally-closed E-stop
  chain. An E-stop vents the valve-bank supply.
- Clamp-clearance zones depend on material type. The initial controller will
  hard-code a verified zone set for each supported material.

## Sensing and controller I/O

The legacy design uses a ClearCore, three CCIO-8 banks, laser emitters, and
beam detectors. It also has spindle RPM/fault feedback, manifold-pressure
feedback, an E-stop input, and tower-light/buzzer outputs. See
[legacy-review.md](legacy-review.md) for the current code-derived pin map.

ClearCore Ethernet is the intended HMI link. The final I/O allocation and
electrical drawings are open work.

## Future additions

- An Intel NUC with touchscreen will host the HMI.
- A barcode scanner will read a data-matrix code containing lineal length and
  other job parameters.
- ClearCore will independently derive the loaded length from laser-beam
  measurements and compare it with the barcode value before machining.
- A final ClearCore pin may be allocated to control the safety relay and
  pneumatic-supply solenoid. This is a deferred wiring proposal, not present
  hardware.
- A linked BOM with supplier part numbers, quantities, and verified links is a
  planned deliverable.
