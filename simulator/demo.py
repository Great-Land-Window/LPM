"""Minimal example HMI for a single simulator job. Never targets a remote host."""
import argparse
import socket
from decimal import Decimal

from lpm_api import MAX_REPLY, MAX_REQUEST, PORT, VERSION, decode, encode


def run(port=PORT, target_mm=2000, tolerance_mm=1, confirm=input):
    with socket.create_connection(("127.0.0.1", port), timeout=5) as sock, \
            sock.makefile("rb") as stream:
        def receive():
            line = stream.readline(MAX_REPLY + 1)
            if not line.endswith(b"\n") or len(line) > MAX_REPLY:
                raise RuntimeError("Simulator disconnected or sent an invalid frame")
            print("<", line.decode().rstrip())
            return decode(line)

        current = receive()
        if (current.get("v"), current.get("source"), current.get("state")) != (
                VERSION, "simulator", "unconfigured"):
            raise RuntimeError("Start a fresh v1 simulator with no other client")
        rid = 0

        def command(cmd, **params):
            nonlocal rid
            rid += 1
            frame = encode(dict(v=VERSION, id=rid, cmd=cmd, **params), MAX_REQUEST)
            print(">", frame.decode().rstrip())
            sock.sendall(frame)
            while True:
                msg = receive()
                if msg.get("type") == "status":
                    if msg["fault"]:
                        raise RuntimeError(msg["fault"])
                    continue
                if msg["id"] != rid:
                    raise RuntimeError("Unexpected response ID")
                if msg["result"] == "complete":
                    return msg
                if msg["result"] != "accepted":
                    raise RuntimeError(msg["reason"])

        command("configure", revision=1, lengthToleranceMm=tolerance_mm, spindleIdleMs=10000)
        command("startup")
        stock = command("loadAndMeasure", profile="frame", leadingAngleDeg=45, trailingAngleDeg=-45)
        command("getPosition")
        actual = stock["measuredLengthMm"]
        difference = Decimal(str(actual)) - Decimal(str(target_mm))
        if abs(difference) <= Decimal(str(tolerance_mm)):
            command("drill", loadId=stock["loadId"], expectedLengthMm=target_mm,
                    tool=2, xMm=250, yMm=32.5, zStartMm=5, zStopMm=22,
                    spindleRpm=18000, feedMmPerSec=12)
        else:
            print(f"Miscut: expected {target_mm} mm, measured {actual} mm, "
                  f"difference {difference:+} mm, tolerance ±{tolerance_mm} mm.")
            if confirm("No holes drilled. Type Eject to remove: ").strip() != "Eject":
                return
        command("eject", loadId=stock["loadId"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=PORT)
    parser.add_argument("--target-mm", type=float, default=2000)
    parser.add_argument("--tolerance-mm", type=float, default=1)
    args = parser.parse_args()
    run(args.port, args.target_mm, args.tolerance_mm)
