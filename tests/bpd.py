# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

"""What the Python tests share: the socket of buspirate-daemon, read and
written without the C code under test, and the simulated Bus Pirate."""

import os
import signal
import socket
import struct
import subprocess
import time

MAGIC = 0x42504431
VERSION = 1
STATE_REQUEST, STATE, COMMAND, RESULT = 1, 2, 3, 4
SECTION_DEVICE, SECTION_MODE, SECTION_PINS, SECTION_LOG = 1, 2, 3, 4
OP_PROBE, OP_MODE, OP_CONFIGURE, OP_SWITCH, OP_I2C_SCAN, OP_TRANSFER, OP_MONITOR = range(1, 8)
HIZ, SPI, I2C, UART = range(4)
POWER, PULLUPS, AUX, CS = range(4)
OK, ABSENT, WRONG_MODE, INVALID, BUS, DEVICE = range(6)
SIM_TEXT, SIM_BBIO, SIM_SPI, SIM_I2C, SIM_UART = range(5)


def exchange(path, frame_type, payload=b""):
    """Send one frame and return the type and the payload of the answer."""
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:
        client.settimeout(20)
        client.connect(path)
        client.sendall(struct.pack(">IIII", MAGIC, VERSION, frame_type, len(payload)) + payload)
        data = b""
        while True:
            chunk = client.recv(65536)
            if not chunk:
                break
            data += chunk
    if len(data) < 16:
        return None, data
    magic, version, answer, length = struct.unpack(">IIII", data[:16])
    assert magic == MAGIC and version == VERSION and length == len(data) - 16
    return answer, data[16:]


class Reader:
    def __init__(self, data):
        self.data, self.at = data, 0

    def u32(self):
        self.at += 4
        return struct.unpack(">I", self.data[self.at - 4:self.at])[0]

    def u64(self):
        self.at += 8
        return struct.unpack(">Q", self.data[self.at - 8:self.at])[0]

    def f64(self):
        self.at += 8
        return struct.unpack(">d", self.data[self.at - 8:self.at])[0]

    def text(self):
        length = self.u32()
        self.at += length
        return self.data[self.at - length:self.at].decode()


def state(path, since=0):
    """The state of the device as a dict, with the lines of the log."""
    answer, payload = exchange(path, STATE_REQUEST, struct.pack(">Q", since))
    assert answer == STATE, answer
    found, at = {}, 0
    while at < len(payload):
        tag, length = struct.unpack(">II", payload[at:at + 8])
        found[tag] = Reader(payload[at + 8:at + 8 + length])
        at += 8 + length
    r = found[SECTION_DEVICE]
    out = {"present": bool(r.u32()), "path": r.text(), "hardware": r.text(),
           "firmware": r.text(), "bootloader": r.text(), "chip": r.text(),
           "note": r.text()}
    r = found[SECTION_MODE]
    out["mode"] = r.u32()
    for name in ("power", "pullups", "aux", "cs", "monitor"):
        out[name] = bool(r.u32())
    r = found[SECTION_PINS]
    out["measured"], out["pins"], out["volts"] = bool(r.u32()), r.u32(), r.f64()
    r = found[SECTION_LOG]
    out["next"] = r.u64()
    out["log"] = []
    for _ in range(r.u32()):
        out["log"].append({"seq": r.u64(), "time": r.f64(), "level": r.u32(),
                           "source": r.text(), "message": r.text()})
    return out


def command(path, op, mode=0, speed=0, push_pull=False, idle_high=False,
            active_to_idle=False, sample_end=False, frame=0, two_stop=False,
            inverted=False, target=0, on=False, address=0, read=0, data=b""):
    """Run an operation and return its status and its message."""
    payload = struct.pack(">14I", op, mode, speed, push_pull, idle_high,
                          active_to_idle, sample_end, frame, two_stop, inverted,
                          target, on, address, read)
    payload += struct.pack(">I", len(data)) + data
    answer, payload = exchange(path, COMMAND, payload)
    assert answer == RESULT, answer
    r = Reader(payload)
    return r.u32(), r.text()


class FakeBusPirate:
    """The simulated device of tests/fake_buspirate.c, plugged in a tree."""

    def __init__(self, binary, root, name="ttyUSB0", kind="v3"):
        self.process = subprocess.Popen(
            [binary, root, name, kind], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, text=True)
        assert self.process.stdout.readline() == "ready\n"
        self.path = name if "/" in name else os.path.join(root, "dev", name)

    def ask(self, line):
        self.process.stdin.write(line + "\n")
        self.process.stdin.flush()

    def state(self):
        self.ask("state")
        fields = dict(f.split("=", 1) for f in self.process.stdout.readline().split())
        sent = bytes.fromhex(fields.pop("sent"))
        out = {name: int(value) for name, value in fields.items()}
        out["sent"] = sent
        return out

    def receive(self, data):
        self.ask("rx " + data.hex())
        self.state()

    def deaf(self, count):
        """Ignore the next count bytes; -1 ignores them for ever."""
        self.ask("deaf %d" % count)
        self.state()

    def unplug(self):
        if self.process.poll() is None:
            self.process.stdin.close()
            self.process.wait(timeout=10)
        self.process.stdout.close()


class Daemon:
    """A buspirate-daemon looking for its devices in a tree."""

    def __init__(self, binary, root, path, *args):
        self.path = path
        env = dict(os.environ, BUSPIRATE_GPD_ROOT=root)
        self.process = subprocess.Popen(
            [binary, "--socket", path, *args], stderr=subprocess.PIPE,
            text=True, env=env)
        deadline = time.monotonic() + 10
        while not os.path.exists(path):
            assert self.process.poll() is None, "the daemon stopped"
            assert time.monotonic() < deadline, "no socket"
            time.sleep(0.02)

    def stop(self):
        """Stops the daemon and returns its exit status."""
        if self.process.poll() is None:
            self.process.send_signal(signal.SIGTERM)
        status = self.process.wait(timeout=10)
        self.process.stderr.close()
        return status


def wait_for(condition, timeout=10):
    deadline = time.monotonic() + timeout
    while True:
        value = condition()
        if value:
            return value
        assert time.monotonic() < deadline, "timed out"
        time.sleep(0.05)
