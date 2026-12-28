# LPM wiring checklist

Provisional. Compare the installed wiring with the **machine build**. Record
wire numbers, terminal voltages and observed logical states separately in the
[editable checklist](pin-checklist.csv). Blank results mean unchecked.
Directions are relative to ClearCore. Unassigned means no current software
assignment. It does not establish that a terminal is physically free.

**HIGH = 1 and LOW = 0 in software.** The installed ClearCore Arduino core
1.7.1 returns connector state for digital reads. Its local input driver
inverts the raw input bit, and the CCIO manager inverts received input bits.
On DI-6 through DI-8, grounding the signal reads HIGH. See
[Teknic’s negative-true input diagram, p. 13](https://www.teknic.com/files/downloads/clearcore_user_manual.pdf#page=13).
Record each drive’s healthy and fault readings before selecting FaultHigh
or FaultLow. A drive that grounds the line on fault requires FaultHigh. Output HIGH means the
firmware requests the active output state. Record what each attached device
actually does, including any relay or interface inversion. See Teknic’s
[hardware manual, pp. 10–18](https://www.teknic.com/files/downloads/clearcore_user_manual.pdf#page=10)
for terminal types and wiring examples.

## ClearCore local I/O

| Pin | Direction | Function | Assumed logic or scaling |
| --- | --- | --- | --- |
| I/O-0 | Analog out | Shared spindle speed | 0–20 mA through 500 Ω gives 0–10 V. Stop requests 0 mA. Full scale S1/S3 12,000 RPM and S2 24,000 RPM, provisional linear maps. |
| I/O-1 | Out, reserved | Dust nozzle solenoid | Polarity unknown. Named only, no setup or command. |
| I/O-2 | Out | 24 V motor hub relay | Owner confirms HIGH powers hub. Startup requests LOW for 2 s then HIGH. Check relay contact arrangement. |
| I/O-3 | In | Normally closed E-stop status | LOW trips. HIGH permits this check only. Also selected as M0–M2 E-stop input. |
| I/O-4 | Out | Shared spindle direction | Drilling commands LOW (CW). Verified reverse spindle test requests HIGH (CCW). Verify orientation separately on all drives. |
| I/O-5 | Unassigned | Spare, owner confirmed | No assumed polarity. No safety relay control implemented. |
| DI-6 | In | S1 alarm | Unverified. If grounded on fault, HIGH fault and LOW healthy. |
| DI-7 | In | S2 VFD alarm | Unverified. If grounded on fault, HIGH fault and LOW healthy. Check VFD output configuration. |
| DI-8 | In | S3 alarm | Unverified. If grounded on fault, HIGH fault and LOW healthy. |
| A-9 | Digital in | S1 RPM | Both edges. Logical LOW duration P in seconds gives provisional RPM = 15/P. Confirm width vs period. |
| A-10 | Analog in | S2 actual RPM | 0–10 V corresponds to 0–24,000 RPM. |
| A-11 | Digital in | S3 RPM | Both edges. Same provisional LOW width calculation as A-9. |
| A-12 | Analog in | Manifold pressure | Owner confirms 4–20 mA through 499 Ω, nominal 2–10 V. Read mV. Verify pressure curve and trip threshold. |

## CCIO A · first board, cabinet

| Pin | Direction | Function | Assumed logic or scaling |
| --- | --- | --- | --- |
| A0 | Unassigned | Possible future momentary button | Comment only. No polarity assigned. |
| A1 | Out | S1 enable, 3.5 mm drill | HIGH enable, LOW disable. |
| A2 | Out | S2 VFD enable, 3/8 inch burr | HIGH enable, LOW disable. |
| A3 | Out | S3 enable, 82° countersink | HIGH enable, LOW disable. |
| A4 | Out | Green tower light | Provisional HIGH on. Ethernet control requires verified indicators. |
| A5 | Out | Yellow tower light | Provisional HIGH on. Ethernet control requires verified indicators. |
| A6 | Out | Red tower light | HIGH during supervisor fault, otherwise follows verified lamp request. |
| A7 | Out | Tower buzzer | Provisional HIGH for beepMs. Requires verified indicators. |

## CCIO B · second board, pneumatic valves

| Pin | Direction | Function | Assumed logic or scaling |
| --- | --- | --- | --- |
| B0 | Out | Clamp 1, X −265 mm | HIGH lower, LOW raise. |
| B1 | Out | Clamp 2, X −75 mm | HIGH lower, LOW raise. |
| B2 | Out | Clamp 3, X +55 mm | HIGH lower, LOW raise. |
| B3 | Out | Clamp 4, X +245 mm | HIGH lower, LOW raise. |
| B4 | Out | Valve 5 | Configured output, no clamp command. Load and polarity unverified. |
| B5 | Out | Valve 6 | Configured output, no clamp command. Load and polarity unverified. |
| B6 | Out | Valve 7 | Configured output, no clamp command. Load and polarity unverified. |
| B7 | Out | Valve 8 | Configured output, no clamp command. Load and polarity unverified. |

Verify physical hose order left to right. There are no wheel position inputs.
The supervisor stops updating clamp commands on fault. Air restoration can
move a cylinder even before servo re-enable.

## CCIO C · third board, external laser junction box

| Pin | Direction | Function | Assumed logic or scaling |
| --- | --- | --- | --- |
| C0 | Out | Laser 1, X −308 Z 43 mm | HIGH on, LOW off. Pairs with C7. |
| C1 | Out | Laser 2, X +37 Z 57 mm | HIGH on, LOW off. Pairs with C6. |
| C2 | Out | Laser 3, X +37 Z 32 mm | HIGH on, LOW off. Pairs with C5. |
| C3 | Out, reserved | Laser 4 | Unconfigured. Polarity unknown. |
| C4 | In, reserved | Receiver 4 | Unconfigured. Polarity unknown. |
| C5 | In | Receiver 3, lower fine beam | HIGH dark or blocked, LOW illuminated. |
| C6 | In | Receiver 2, upper fine beam | HIGH dark or blocked, LOW illuminated. |
| C7 | In | Receiver 1, entry and length | HIGH dark or blocked, LOW illuminated. |

The machine build commands C0–C2 HIGH during initialization, before motion
configuration. The passive bench build reads C7/C6/C5 without turning on
emitters. A dark input alone does not distinguish an obstruction from an
unpowered emitter. The optional test requires confirmed wiring and polarity.

## Motor and communication connectors

| Pin | Direction | Function | Assumed logic or scaling |
| --- | --- | --- | --- |
| M-0 | Motor I/O | X feed | Step/direction inverted direction setting. Positive travel assumed to move stock right. |
| M-1 | Motor I/O | Y gantry | Step/direction inverted direction setting. Physical sign to confirm. |
| M-2 | Motor I/O | Z gantry | Step/direction inverted direction setting. Physical sign to confirm. |
| M-3 | Motor I/O | No assigned axis | All-motor mode selection also covers M-3. No motion commands assigned. |
| COM-0 | Bus | CCIO-8 chain | Owner confirms cabinet A → pneumatics B → external laser box C. |
| COM-1 | Unassigned | No current function | No polarity assigned. |
| USB | Serial | Bench console | 115200 baud, CR or LF. Machine has no command dispatcher. |
| Ethernet | Network | Planned NUC link | No current command transport. |

M-0 through M-2 use step, direction and enable outputs with HLFB input.
The code sets direction inversion on all three. EnableRequest(true) requests
enable and false requests disable. Owner confirms 482 Hz HLFB, ASG-Position with measured torque.
The controller uses bipolar PWM. Static asserted means ready. Check drive
configuration and cable mapping. Connector assignments alone cannot establish
motor cable conductor voltages or actual movement directions.

## Independent hardwired circuits

| Pin | Direction | Function | Assumed logic or scaling |
| --- | --- | --- | --- |
| Safety relay · bus | Hardwired | 75 V servo supply | E-stop removes bus power. The 24 V logic supply normally remains powered. |
| Safety relay · air | Hardwired | Valve bank supply and dump | E-stop removes solenoid power and vents bank. Air reported to return on release. |
| Safety relay · drives | Hardwired | Three spindle enables | E-stop opens each enable path independently of A1–A3. |

Verify these paths independently of I/O-3. No current output controls the
safety relay. A software state cannot establish actual contact or pressure
state. See [safety baseline](safety.md) and [bench console](../controller/README.md#usb-bench-console).

## Sources

- [Local and CCIO assignments](../controller/LPM/pin_definitions.h), [axis and port assignments](../controller/LPM/axis_parameters.h)
- [Machine runtime](../controller/LPM/runtime.h), [startup](../controller/LPM/startup_task.h), [bench diagnostics](../controller/LPM/bench_diagnostics.h)
- [Legacy behavior](../controller/reference/legacy-runtime.ino.txt) where explicitly labeled
- ClearCore 1.7.1 installed sources, variant.cpp, DigitalIn.cpp, CcioBoardManager.cpp and MotorDriver.cpp
