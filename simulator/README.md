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
logic with fake hardware. Touch-off increments exercise the protocol only.
They do not model cutter contact or validate a physical path.

## API integration scenarios

- Start `python3 -m simulator --empty`, configure, start up and request
  loading. After the default 60 s the original request remains pending.
  Type `feed ready` in the server terminal and press Resume in the client.
  Only Resume restarts the simulated feed. Use `feed empty` for another
  timeout. Use `beam blocked` and `beam clear` to test blocked restart.
- Send [the synthetic configuration](tests/schema2.ndjson) one line at a
  time on a fresh connection. Expect revision 2 and synthetic approval.
  Use `--locked` for uncommissioned replies and blocked startup. For a
  matching job use `--length-mm 500`, sash and two square ends. Schema 2
  advertises continuous X feed. It ignores legacy numeric X travel bounds
  and requires Y/Z bounds. It also sets jog limits, speeds, layouts, tool offsets, spindle
  settings and shared park. The fixture-only configure workflow remains
  available. Approval in this process has no physical authority.
- With an unused measured square load, try a relative move of 0.5 mm
  at 1 mm/s with tool and loadId, then getPosition. After the first step
  only calibration increments and ejection are available for that stock.
- For an unloaded spindle test, wait for simulated spin-up and supply
  spindleTest=true on each jogStart. Either stop ends the pair.
- Type `io 10?0 011` to display C1–C4 and B1–B3. Use 1 for down/blocked,
  0 for up/clear and ? for unknown. This affects display only. Use
  `io auto` to restore the Qt geometry estimate. Faults mask both arrays.
- Cancel during drilling finishes the hole and requires Eject. Cancel at
  rest with stock also requires Eject. An interrupted non-drilling
  stock operation instead loses tracking and requires recovery.

## Tests

```sh
python3 -m unittest discover -v -s simulator/tests -t .
```

The TCP suite uses ephemeral loopback ports. For just the deterministic
machine and contract tests, run `python3 -m unittest simulator.tests.test_machine`.

## Commissioning diagnostics

Run `python3 -m simulator --bench` for a read-only simulated endpoint or
use `--diagnostics` for synthetic samples alongside normal simulator actions.
Both identify as simulator. Use `python3 -m lpm_api.check --bench --diagnostics`
in a second terminal for the bench case. Release the single connection before
starting another client. The checker prints one line per frame and the raw
diagnostic object when present. See [acceptance steps](../docs/commissioning.md).

Local inputs `mv 4500`, `ccio up`, `ccio down` and `alarms 01?` change
display samples only. Use ? for unknown. These are independent of simulated
pressure in psi and fault handling. The simulated E-stop uses provisional
active-low interpretation. Restart to reset simulated state.
