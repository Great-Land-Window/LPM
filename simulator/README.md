# Run the LPM simulator

Use Python 3.9 or later from the repository root. The server and example
client use only the standard library. They open loopback connections and
never operate equipment. The HMI fork should use the
[Ethernet API v1](../docs/ethernet-api.md) as its interface.

```sh
python3 -m simulator
```

Connect the Qt client to `127.0.0.1:5000`, or try the following example
client in a second terminal. Only one client can be connected. On macOS,
another service can occupy port 5000. In that case add `--port 15000` to
both commands and change the HMI endpoint to match.

```sh
python3 -m simulator.demo
```

The demo requires a fresh simulator. It prints both directions of the
exchange, configures a 2,000 mm frame job, requests one hole if the stick
passes and ejects it. Restart the simulator for each standalone demo.
For a miscut, run these in separate terminals:

```sh
python3 -m simulator --length-mm 1998.5
python3 -m simulator.demo --target-mm 2000 --tolerance-mm 1
```

No drill request is sent. Type `Eject` at the client prompt to remove the
stick. Any other response ends the demo without ejecting. The server holds
its state across disconnects until stopped with Ctrl-C.

## Exercise the HMI

The server terminal accepts these local commands on macOS and Linux when
connected to a TTY. They are test inputs only and do not exist on the wire.

| Type in server terminal | Expected observation |
| --- | --- |
| `stock 1998.5` | The next load measures 1,998.5 mm. The current stick is unchanged. |
| `stock 2001` | A 2,000 mm job passes at the upper boundary with ±1 mm tolerance. |
| `estop on` | A latched fault aborts operations, drops spindle commands and invalidates the load. |
| `estop off` | Live input clears. Fault remains until HMI acknowledgement. |
| `pressure 20`, then `pressure 92` | Low pressure fault, then input recovery. Acknowledgement still required. |
| `fault` | Inject a generic fault. |
| `quit` | Close the server. |

For the GUI, consume the first status before requesting startup. Keep a
receive buffer across Qt readyRead callbacks, handle every complete LF line
and dispatch by status type or response ID. Acknowledge only at operator
request. Pause allows the current action to finish, including retraction
for a drill. Keep the action and Pause pending until both replies arrive.
Wait for operator Resume before sending the next action. Pause ends jogging
and standalone spindle tests immediately. Resume never replays them.
Test a disconnected HMI by reconnecting while the server is still running.
Use a fresh request ID for every poll. Do not buffer up a backlog of polls.

## What is simulated

[fixture.json](fixture.json) contains synthetic test data, including limits,
speeds, pressure, supported cuts, full-scale RPM and stock length. Replace
these only with other test fixtures. They are not a configuration file for
ClearCore. Loading simulates stock arrival after 250 ms and a short slow
entry before the measuring pass. Axis travel uses linear interpolation.
The spindle reports the commanded speed during simulated spin-up. Torque
is a signed placeholder. There is no physical clamp model, braking curve,
independent position sensor, pressure calibration or hardware verification.

This service is for testing messages, application state and operator choices.
It does not run the embedded firmware. The separate
[controller tests](../controller/README.md#tests-and-build) exercise firmware
logic with fake hardware. Guided calibration and the production Ethernet
adapter remain future work.

## Tests

```sh
python3 -m unittest discover -v -s simulator/tests -t .
```

The TCP suite uses ephemeral loopback ports. For just the deterministic
machine and contract tests, run `python3 -m unittest simulator.tests.test_machine`.
