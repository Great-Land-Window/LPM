"""Loopback-only, single-session TCP service for the LPM simulator."""
import asyncio
from contextlib import suppress

from lpm_api import MAX_REQUEST, PORT, Rejected, decode, encode, rejection, request_id
from .machine import Machine


class Server:
    def __init__(self, machine=None):
        self.loop = asyncio.get_running_loop()
        self.machine = machine or Machine(now=self.loop.time())
        self.writer = None
        self.tasks = set()
        self.last_motion = (None, None, False, False)
        self.last_io = None
        self.io_due = 0

    async def start(self, port=PORT):
        self.listener = await asyncio.start_server(
            self._session, "127.0.0.1", port, limit=MAX_REQUEST, backlog=4)
        self.timer = asyncio.create_task(self._tick())
        return self.listener.sockets[0].getsockname()[1]

    async def close(self):
        self.listener.close()
        await self.listener.wait_closed()
        tasks = [self.timer, *self.tasks]
        for task in tasks:
            task.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)

    def _flush(self):
        events = self.machine.take_events()
        if not self.writer or self.writer.is_closing():
            return
        # Short X and Z moves can fit entirely between two periodic snapshots.
        motion = (self.machine.lineal_motion(), self.machine.z_motion(),
                  self.machine.cancel_pending, self.machine.cancelled)
        if motion != self.last_motion:
            self.last_motion = motion
            if not events or events[-1].get("type") != "status":
                events.append(self.machine.status())
        io = self.machine.io()
        if (io != self.last_io and self.machine.now >= self.io_due
                and not self.writer.transport.get_write_buffer_size()):
            self.last_io = io
            self.io_due = self.machine.now + .020
            if not events or events[-1].get("type") != "status":
                events.append(self.machine.status())
        for event in events:
            # Never hold the machine loop waiting for a slow or dead reader.
            if self.writer.transport.get_write_buffer_size() > 65536:
                self.writer.transport.abort()
                return
            self.writer.write(encode(event))

    async def _tick(self):
        deadline = self.loop.time() + 1
        while True:
            now = self.loop.time()
            self.machine.tick(now)
            if now >= deadline:
                self.machine.out.append(self.machine.status())
                deadline += int(now - deadline) + 1
            self._flush()
            await asyncio.sleep(.01)

    async def _session(self, reader, writer):
        task = asyncio.current_task()
        self.tasks.add(task)
        try:
            if self.writer is not None:
                writer.write(encode(rejection(None, "BUSY")))
                return
            self.writer = writer
            self.machine.tick(self.loop.time())
            self.machine.out.append(self.machine.status())
            self._flush()
            last_id = 0
            while not writer.is_closing():
                try:
                    line = await reader.readline()
                except ValueError:  # asyncio line limit
                    break
                if not line.endswith(b"\n") or len(line) > MAX_REQUEST:
                    break
                rid = None
                try:
                    msg = decode(line)
                    rid = request_id(msg)
                    if rid <= last_id:
                        raise Rejected("INVALID_ID")
                    last_id = rid
                    self.machine.request(msg, self.loop.time())
                    if msg.get("cmd") in ("pause", "resume", "acknowledge"):
                        self.machine.out.append(self.machine.status())
                except Rejected as exc:
                    self.machine.out.append(rejection(rid, str(exc)))
                self._flush()
                # Yield even when the receive buffer holds many commands.
                await asyncio.sleep(0)
        except ConnectionError:
            pass
        finally:
            if self.writer is writer:
                self.machine.disconnect()
                self.writer = None
            self.tasks.discard(task)
            writer.close()
            with suppress(ConnectionError, asyncio.TimeoutError):
                await asyncio.wait_for(writer.wait_closed(), .5)
