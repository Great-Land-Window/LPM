"""Run the loopback simulator for the lifetime of the Qt window."""
import asyncio
import fcntl
import subprocess
import json
import os
from pathlib import Path
import signal
import sys

from simulator.__main__ import handle_input
from simulator.server import Server


def configured_port():
    root = Path(os.environ.get("XDG_CONFIG_HOME", Path.home() / ".config"))
    path = root / "lpm" / "settings.json"
    if not path.exists():
        return 5050 if sys.platform == "darwin" else 5000
    try:
        endpoint = json.loads(path.read_text())["simulator"]
        port = endpoint["port"]
        if (endpoint["host"] == "127.0.0.1" and type(port) is int
                and 1 <= port <= 65535):
            return port
    except (ValueError, KeyError, TypeError):
        pass
    raise ValueError(f"Check the simulator host and port in {path}")


async def launch(binary):
    port = configured_port()
    server = Server()
    try:
        await server.start(port)
    except OSError as exc:
        raise SystemExit(f"Cannot start LPM on 127.0.0.1:{port}. "
                         f"Check for an already running simulator.\n{exc}") from exc
    print(f"Simulator listening on 127.0.0.1:{port}. Close the Qt window to stop both.", flush=True)
    loop = asyncio.get_running_loop()
    try:
        app = await asyncio.create_subprocess_exec(binary, *sys.argv[2:], stdin=asyncio.subprocess.DEVNULL)

        def stop():
            if app.returncode is None:
                app.terminate()

        def command():
            line = sys.stdin.readline()
            if not line or line.strip() == "quit":
                loop.remove_reader(sys.stdin)
                stop()
                return
            try:
                handle_input(server, line)
            except ValueError as exc:
                print(f"Invalid input: {exc}")

        for sig in (signal.SIGHUP, signal.SIGINT, signal.SIGTERM):
            loop.add_signal_handler(sig, stop)
        if sys.stdin.isatty():
            handle_input(server, "help")
            loop.add_reader(sys.stdin, command)
        result = await app.wait()
        return 0 if result == -signal.SIGTERM else result
    finally:
        await server.close()


def main(binary):
    runtime = Path(os.environ.get("XDG_RUNTIME_DIR") or
                   (Path.home() / ".cache" / "lpm"))
    runtime.mkdir(mode=0o700, parents=True, exist_ok=True)
    with (runtime / "lpm-simulator-launch.lock").open("a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return subprocess.call([binary, "--activate-simulator"])
        return asyncio.run(launch(binary))


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1]))
    except (OSError, ValueError) as error:
        sys.exit(str(error))
