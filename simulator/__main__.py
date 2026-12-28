import argparse
import asyncio
import math
import sys

from lpm_api import PORT
from .server import Server


def handle_input(server, line):
    m = server.machine
    parts = line.split()
    if parts in (["estop", "on"], ["estop", "off"]):
        m.set_inputs(estop=parts[1] == "on")
    elif len(parts) == 2 and parts[0] == "pressure":
        m.set_inputs(pressure=float(parts[1]))
    elif len(parts) == 2 and parts[0] in ("mv", "ccio", "alarms"):
        key, value = parts
        if key == "mv":
            mv = None if value == "?" else int(value)
            if mv is not None and not 0 <= mv <= 10000:
                raise ValueError("Expected 0–10000 or ?")
            m.diag_inputs["pressureMv"] = mv
        elif key == "ccio":
            if value not in ("up", "down", "?"):
                raise ValueError("Expected up, down or ?")
            m.diag_inputs["ccioLink"] = {"up": True, "down": False, "?": None}[value]
        else:
            if len(value) != 3 or not set(value) <= set("01?"):
                raise ValueError("Expected three bits, e.g. 01?")
            m.diag_inputs["spindleAlarmInput"] = [None if c == "?" else c == "1" for c in value]
        m.diagnostics = True
        m.out.append(m.status())
    elif parts in (["feed", "empty"], ["feed", "ready"]):
        m.stock_available = parts[1] == "ready"
    elif parts in (["beam", "blocked"], ["beam", "clear"]):
        m.beam_blocked = parts[1] == "blocked"
    elif len(parts) == 2 and parts[0] == "slip":
        slip = float(parts[1])
        if not math.isfinite(slip) or abs(slip) > 100:
            raise ValueError("Expected -100 to 100 mm")
        m.slip_mm = slip
    elif len(parts) == 2 and parts[0] == "stock":
        m.stock_mm = length_mm(parts[1])
        print(f"Next stick: {m.stock_mm} mm")
    elif parts == ["io", "auto"]:
        m.preview_io = None
    elif len(parts) == 3 and parts[0] == "io":
        levels = {"1": True, "0": False, "?": None}
        if len(parts[1]) != 4 or len(parts[2]) != 3 or not set("".join(parts[1:])) <= levels.keys():
            raise ValueError("Expected io 1010 01? (C1-C4 then B1-B3)")
        m.preview_io = tuple([levels[c] for c in group] for group in parts[1:])
    elif parts == ["fault"]:
        m.trip("SIMULATED_FAULT")
    else:
        print("Commands: mv 4500 | ccio down/up | alarms 01? | io 1010 01? | io auto | feed empty/ready | beam blocked/clear | stock MM | slip MM | estop on | estop off | pressure PSI | fault | quit")


def length_mm(text):
    value = float(text)
    if not math.isfinite(value) or value <= 0:
        raise ValueError("stock length must be finite and positive")
    return value


async def main(args):
    server = Server()
    server.machine.bench = args.bench
    server.machine.diagnostics = args.diagnostics
    server.machine.approve_config = not args.locked
    server.machine.stock_available = not args.empty
    if args.length_mm is not None:
        server.machine.stock_mm = args.length_mm
    actual = await server.start(args.port)
    print(f"LPM simulator listening on 127.0.0.1:{actual}", flush=True)
    done = asyncio.Event()

    def command():
        line = sys.stdin.readline()
        if not line or line.strip() == "quit":
            done.set()
            return
        try:
            handle_input(server, line)
        except ValueError as exc:
            print(f"Invalid input: {exc}")

    interactive = sys.stdin.isatty() and sys.platform != "win32"
    try:
        if interactive:
            handle_input(server, "help")
            server.loop.add_reader(sys.stdin, command)
        await done.wait()
    finally:
        if interactive:
            server.loop.remove_reader(sys.stdin)
        await server.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="LPM v1 loopback TCP simulator")
    parser.add_argument("--bench", action="store_true", help="Read-only simulated diagnostics")
    parser.add_argument("--diagnostics", action="store_true", help="Add synthetic diagnostic samples")
    parser.add_argument("--locked", action="store_true", help="Keep schema 2 commits uncommissioned")
    parser.add_argument("--empty", action="store_true", help="Withhold stock until feed ready")
    parser.add_argument("--port", type=int, default=PORT)
    parser.add_argument("--length-mm", type=length_mm, help="Synthetic stock length in mm")
    try:
        asyncio.run(main(parser.parse_args()))
    except KeyboardInterrupt:
        pass
