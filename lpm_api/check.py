"""Receive-only, one-connection Ethernet status check. Never sends an API request."""
import argparse
import asyncio
import json
import sys

from . import MAX_REPLY, PORT, Rejected, decode
from .diagnostics import validate_status


async def observe(host, port, source, samples, timeout, bench=False, diagnostics=False, emit=print):
    reader, writer = await asyncio.wait_for(
        asyncio.open_connection(host, port, limit=MAX_REPLY), timeout)
    clock = asyncio.get_running_loop().time
    previous = stamp = mode = None
    start = advanced = clock()
    first = None
    maximum = 0
    frames = 0
    try:
        # Extra change notifications must not end the observation window early.
        while True:
            line = await asyncio.wait_for(reader.readline(), timeout)
            now = clock()
            if not line:
                raise ValueError("Connection closed before check finished")
            if len(line) > MAX_REPLY or not line.endswith(b"\n"):
                raise ValueError("Oversized or incomplete status")
            msg = decode(line)
            validate_status(msg, source, bench, diagnostics)
            current = msg["sampleTimeMs"]
            identity = (msg.get("readOnly", False), "diagnostics" in msg)
            if previous is not None:
                maximum = max(maximum, now - previous)
                if identity != mode:
                    raise ValueError("Endpoint mode changed")
                if current < stamp and not (source == "clearcore" and
                                            stamp > 0xffff0000 and current < 65536):
                    raise ValueError("Controller clock went backwards")
                if current == stamp and now - advanced >= timeout:
                    raise ValueError("Frozen sampleTimeMs")
            else:
                start, first = now, current
                emit(json.dumps({key: msg.get(key) for key in
                                 ("v", "firmwareVersion", "firmwareBuild", "configSchemaVersion")}))
            if stamp != current:
                advanced = now
            previous, stamp, mode = now, current, identity
            frames += 1
            emit(f'{frames}: {source} readOnly={mode[0]} t={stamp}ms {msg["state"]} '
                 f'estop={msg["estop"]} fault={msg["fault"]} diagnostics={mode[1]}')
            if mode[1]:
                emit(json.dumps(msg["diagnostics"], separators=(",", ":")))
            if now - start >= samples - 1 - .1 and frames >= samples:
                if stamp == first:
                    raise ValueError("No sample clock progress")
                return frames, maximum
            if now - start > samples * timeout:
                raise ValueError("Insufficient status updates")
    finally:
        writer.close()
        await writer.wait_closed()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=PORT)
    parser.add_argument("--source", choices=("clearcore", "simulator"), default="simulator")
    parser.add_argument("--bench", action="store_true", help="require readOnly=true")
    parser.add_argument("--diagnostics", action="store_true", help="require diagnostics v1")
    parser.add_argument("--samples", type=int, default=6)
    parser.add_argument("--timeout", type=float, default=1.6, help="maximum silence in seconds")
    args = parser.parse_args()
    if args.samples < 2 or not 0 < args.timeout <= 60 or not 1 <= args.port <= 65535:
        parser.error("require samples >= 2, timeout in (0,60], port in 1..65535")
    try:
        count, gap = asyncio.run(observe(args.host, args.port, args.source, args.samples,
                                         args.timeout, args.bench, args.diagnostics))
    except (OSError, asyncio.TimeoutError, ValueError, Rejected) as exc:
        print("FAIL:", str(exc) or "connection or status timed out", file=sys.stderr)
        return 1
    print(f"PASS: {count} status frames, longest receive gap {gap:.3f}s. Communications only.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
