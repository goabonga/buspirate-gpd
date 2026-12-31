#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

"""Run buspirate-daemon against simulated devices on pseudo-terminals:
python3 test_daemon.py DAEMON FAKE_BUSPIRATE.

The daemon is always started with BUSPIRATE_GPD_ROOT, so that it never looks
at the serial ports of the machine.
"""

import os
import socket
import stat
import subprocess
import sys
import tempfile
import time
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpd  # noqa: E402

BINARY = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/buspirate-daemon"
FAKE = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/fake_buspirate"
EXAMPLE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "examples", "daemon.toml")


def run(*args):
    env = dict(os.environ, BUSPIRATE_GPD_ROOT="/nonexistent")
    return subprocess.run([BINARY, *args], capture_output=True, text=True, timeout=10, env=env)


class Options(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.config = os.path.join(self.folder.name, "daemon.toml")

    def tearDown(self):
        self.folder.cleanup()

    def write(self, text):
        with open(self.config, "w") as out:
            out.write(text)

    def test_version(self):
        result = run("--version")
        self.assertEqual(result.returncode, 0)
        self.assertRegex(result.stdout, r"^\d+\.\d+\.\d+\n$")

    def test_help(self):
        for option in ("--help", "-h"):
            result = run(option)
            self.assertEqual(result.returncode, 0)
            self.assertTrue(result.stdout.startswith("Usage: buspirate-daemon"))
            for name in ("--socket", "--config", "--check-config", "--dump-config"):
                self.assertIn(name, result.stdout)

    def test_bad_arguments(self):
        for args in (["--unknown"], ["--socket"], ["--config"], ["extra"],
                     ["--check-config", "--socket", "x"], ["--help", "--version"]):
            result = run(*args)
            self.assertEqual(result.returncode, 2, args)
            self.assertIn("Usage: buspirate-daemon", result.stderr)
            self.assertEqual(result.stdout, "")

    def test_dump_config_is_the_example(self):
        result = run("--dump-config")
        self.assertEqual(result.returncode, 0)
        with open(EXAMPLE) as example:
            self.assertEqual(result.stdout, example.read())
        self.write(result.stdout)
        result = run("--config", self.config, "--check-config")
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout, "Configuration valid: %s\n" % self.config)

    def test_invalid_config(self):
        self.write('[device]\npath = "ttyUSB0"\n')
        for args in (["--check-config"], ["--socket", os.path.join(self.folder.name, "s")]):
            result = run("--config", self.config, *args)
            self.assertEqual(result.returncode, 1)
            self.assertIn("device.path: expected an absolute path", result.stderr)
            self.assertTrue(result.stderr.startswith("buspirate-daemon: " + self.config))
        self.assertFalse(os.path.exists(os.path.join(self.folder.name, "s")))

    def test_missing_config(self):
        result = run("--config", os.path.join(self.folder.name, "none.toml"), "--check-config")
        self.assertEqual(result.returncode, 1)
        self.assertIn("none.toml: No such file", result.stderr)

    def test_socket_that_cannot_be_created(self):
        result = run("--config", EXAMPLE, "--socket", "/nonexistent/dir/daemon.sock")
        self.assertEqual(result.returncode, 1)
        self.assertIn("cannot listen on /nonexistent/dir/daemon.sock", result.stderr)


class Serving(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.root = self.folder.name
        self.path = os.path.join(self.root, "d.sock")
        self.config = os.path.join(self.root, "daemon.toml")
        self.daemon = None
        self.fakes = []
        with open(self.config, "w") as out:
            out.write("")

    def tearDown(self):
        if self.daemon:
            self.daemon.stop()
        for fake in self.fakes:
            fake.unplug()
        self.folder.cleanup()

    def start(self, config=""):
        with open(self.config, "w") as out:
            out.write(config)
        self.daemon = bpd.Daemon(BINARY, self.root, self.path, "--config", self.config)

    def plug(self, name="ttyUSB0", kind="v3"):
        fake = bpd.FakeBusPirate(FAKE, self.root, name, kind)
        self.fakes.append(fake)
        return fake

    def state(self, since=0):
        return bpd.state(self.path, since)

    def test_socket_is_for_the_group_and_goes_with_the_daemon(self):
        self.start()
        mode = os.stat(self.path)
        self.assertTrue(stat.S_ISSOCK(mode.st_mode))
        self.assertEqual(stat.S_IMODE(mode.st_mode), 0o660)
        self.assertEqual(self.daemon.stop(), 0)
        self.assertFalse(os.path.exists(self.path))

    def test_no_device(self):
        self.start()
        state = self.state()
        self.assertFalse(state["present"])
        self.assertEqual(state["note"], "no serial port of an FT232R adapter is plugged in")
        self.assertEqual(bpd.command(self.path, bpd.OP_MODE, mode=bpd.I2C)[0], bpd.ABSENT)

    def test_device_plugged_in_before_the_daemon(self):
        fake = self.plug()
        self.start()
        # Taken without a client asking.
        bpd.wait_for(lambda: fake.state()["mode"] == bpd.SIM_BBIO)
        state = self.state()
        self.assertTrue(state["present"])
        self.assertEqual(state["path"], fake.path)
        self.assertEqual(state["hardware"], "Bus Pirate v3.5")
        self.assertEqual(state["firmware"], "Firmware v6.1 r1676")
        self.assertEqual(state["bootloader"], "4.4")
        self.assertEqual(state["mode"], bpd.HIZ)
        self.assertFalse(state["power"] or state["pullups"])
        self.assertTrue(state["measured"])
        self.assertAlmostEqual(state["volts"], 3.3)
        self.assertIn("Bus Pirate v3.5 on " + fake.path, state["log"][0]["message"])

    def test_device_plugged_in_and_unplugged_while_the_daemon_runs(self):
        self.start()
        self.assertFalse(self.state()["present"])
        fake = self.plug("ttyUSB2", "community")
        bpd.wait_for(lambda: fake.state()["mode"] == bpd.SIM_BBIO)
        state = self.state()
        self.assertTrue(state["present"])
        self.assertEqual(state["firmware"], "Community Firmware v7.1")
        fake.unplug()
        state = bpd.wait_for(lambda: not self.state()["present"] and self.state())
        self.assertEqual(state["note"], "no serial port of an FT232R adapter is plugged in")
        self.assertTrue(any("was unplugged" in line["message"] for line in state["log"]))
        # Plugged in again, under another name.
        fake = self.plug("ttyUSB0")
        bpd.wait_for(lambda: fake.state()["mode"] == bpd.SIM_BBIO)
        self.assertEqual(self.state()["path"], fake.path)

    def test_device_is_left_safe_when_the_daemon_stops(self):
        fake = self.plug()
        self.start()
        bpd.wait_for(lambda: self.state()["present"])
        self.assertEqual(bpd.command(self.path, bpd.OP_MODE, mode=bpd.SPI)[0], bpd.OK)
        self.assertEqual(bpd.command(self.path, bpd.OP_SWITCH, target=bpd.POWER, on=True)[0], bpd.OK)
        self.assertEqual(bpd.command(self.path, bpd.OP_SWITCH, target=bpd.PULLUPS, on=True)[0], bpd.OK)
        told = fake.state()
        self.assertEqual((told["mode"], told["power"], told["pullups"]), (bpd.SIM_SPI, 1, 1))
        self.assertEqual(self.daemon.stop(), 0)
        told = fake.state()
        self.assertEqual((told["mode"], told["power"], told["pullups"]), (bpd.SIM_TEXT, 0, 0))
        self.assertEqual(told["restarts"], 2)
        self.assertEqual(told["bridged"], 0)

    def test_another_device_is_probed_with_zeros_once(self):
        other = self.plug("ttyUSB0", "silent")
        self.start()
        state = bpd.wait_for(lambda: self.state()["note"].startswith(other.path) and self.state())
        self.assertFalse(state["present"])
        self.assertEqual(state["note"], other.path + ": no Bus Pirate answered the probe")
        told = other.state()
        self.assertEqual((told["received"], told["zeros"]), (20, 1))
        # Not probed again, whatever the time and the clients...
        time.sleep(2.5)
        self.state()
        self.assertEqual(other.state()["received"], 20)
        # ...while the Bus Pirate plugged in beside it is taken...
        fake = self.plug("ttyUSB1")
        state = bpd.wait_for(lambda: self.state()["present"] and self.state())
        self.assertEqual(state["path"], fake.path)
        self.assertEqual(other.state()["received"], 20)
        fake.unplug()
        bpd.wait_for(lambda: not self.state()["present"])
        # ...until a client asks.
        status, message = bpd.command(self.path, bpd.OP_PROBE)
        self.assertEqual(status, bpd.ABSENT)
        self.assertIn("no Bus Pirate answered the probe", message)
        told = other.state()
        self.assertEqual((told["received"], told["zeros"]), (40, 1))

    def test_other_devices_that_answer(self):
        for kind, why in (("garbage", "no Bus Pirate answered the probe"),
                          ("v4", "Bus Pirate v4 is not supported")):
            other = self.plug("ttyUSB0", kind)
            if not self.daemon:
                self.start()
            state = bpd.wait_for(lambda: self.state()["note"].startswith(other.path) and self.state())
            self.assertFalse(state["present"])
            self.assertIn(why, state["note"])
            other.unplug()
            bpd.wait_for(lambda: "plugged in" in self.state()["note"])

    def test_excluded_port_is_never_opened(self):
        first = self.plug("ttyUSB0")
        second = self.plug("ttyUSB1")
        self.start('[device]\nexclude = ["%s"]\n' % first.path)
        state = bpd.wait_for(lambda: self.state()["present"] and self.state())
        self.assertEqual(state["path"], second.path)
        second.unplug()
        bpd.wait_for(lambda: not self.state()["present"])
        self.assertEqual(bpd.command(self.path, bpd.OP_PROBE)[0], bpd.ABSENT)
        self.assertEqual(first.state()["received"], 0)

    def test_configured_port_is_the_only_one_probed(self):
        elsewhere = os.path.join(self.root, "bench")
        ignored = self.plug("ttyUSB0")
        self.start('[device]\npath = "%s"\n' % elsewhere)
        state = self.state()
        self.assertFalse(state["present"])
        self.assertEqual(state["note"], elsewhere + ": not there")
        fake = self.plug(elsewhere)
        state = bpd.wait_for(lambda: self.state()["present"] and self.state())
        self.assertEqual(state["path"], elsewhere)
        self.assertEqual(fake.state()["restarts"], 1)
        self.assertEqual(ignored.state()["received"], 0)

    def test_operations_and_two_clients(self):
        fake = self.plug()
        self.start()
        first = bpd.wait_for(lambda: self.state()["present"] and self.state())
        self.assertEqual(bpd.command(self.path, bpd.OP_I2C_SCAN)[0], bpd.WRONG_MODE)
        self.assertEqual(bpd.command(self.path, bpd.OP_MODE, mode=bpd.I2C), (bpd.OK, "I2C mode, the supplies and the pull-ups off"))
        status, message = bpd.command(self.path, bpd.OP_I2C_SCAN)
        self.assertEqual((status, message), (bpd.OK, "2 addresses acknowledged: 0x50 0x68"))
        status, message = bpd.command(self.path, bpd.OP_TRANSFER, address=0x50, read=2, data=b"\x00")
        self.assertEqual(status, bpd.OK)
        status, message = bpd.command(self.path, bpd.OP_TRANSFER, address=0x21, data=b"\x00")
        self.assertEqual((status, message), (bpd.BUS, "no acknowledge from 0x21"))
        # Another client sees the same device, and the lines it missed.
        second = self.state(first["next"])
        self.assertEqual(second["mode"], bpd.I2C)
        self.assertEqual(second["log"][0]["seq"], first["next"])
        self.assertTrue(any("0x50 0x68" in line["message"] for line in second["log"]))
        self.assertEqual(self.state(second["next"])["log"], [])
        self.assertEqual(fake.state()["mode"], bpd.SIM_I2C)

    def test_uart_monitor(self):
        fake = self.plug()
        self.start()
        bpd.wait_for(lambda: self.state()["present"])
        self.assertEqual(bpd.command(self.path, bpd.OP_MODE, mode=bpd.UART)[0], bpd.OK)
        self.assertEqual(bpd.command(self.path, bpd.OP_CONFIGURE, speed=9600)[0], bpd.OK)
        self.assertEqual(bpd.command(self.path, bpd.OP_MONITOR, on=True)[0], bpd.OK)
        self.assertEqual(bpd.command(self.path, bpd.OP_TRANSFER, data=b"AT\r")[0], bpd.OK)
        fake.receive(b"OK\r\n")
        # Logged by the daemon on its own, read by a client later.
        time.sleep(0.5)
        state = self.state()
        self.assertTrue(state["monitor"])
        self.assertEqual(state["log"][-1]["message"], "read: 4f 4b 0d 0a |OK..|")
        told = fake.state()
        self.assertEqual((told["sent"], told["divisor"], told["echo"]), (b"AT\r", 416, 1))

    def test_device_that_stops_answering(self):
        fake = self.plug()
        self.start()
        bpd.wait_for(lambda: self.state()["present"])
        fake.deaf(-1)
        status, message = bpd.command(self.path, bpd.OP_SWITCH, target=bpd.POWER, on=True)
        self.assertEqual(status, bpd.DEVICE)
        state = self.state()
        self.assertFalse(state["present"])
        self.assertIn("stopped answering", state["note"])
        # It is not taken again on its own, but when a client asks.
        fake.deaf(0)
        time.sleep(1.5)
        self.assertFalse(self.state()["present"])
        self.assertEqual(bpd.command(self.path, bpd.OP_PROBE)[0], bpd.OK)
        self.assertTrue(self.state()["present"])

    def test_noise_on_the_socket(self):
        self.start()
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:
            client.connect(self.path)
            client.sendall(b"garbage garbage garbage garbage")
            client.settimeout(5)
            try:
                self.assertEqual(client.recv(64), b"")
            except ConnectionResetError:
                pass
        self.assertEqual(bpd.exchange(self.path, 99)[0], None)
        self.assertFalse(self.state()["present"])


if __name__ == "__main__":
    unittest.main()
