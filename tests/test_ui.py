#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

"""Drive the buspirate-gpd interface in a pseudo-terminal:
python3 test_ui.py BINARY DAEMON FAKE_BUSPIRATE.

The interface is always given a socket of the test, with or without a
buspirate-daemon holding a simulated device behind it.
"""

import fcntl
import os
import pty
import re
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpd  # noqa: E402
import term  # noqa: E402

BINARY = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/buspirate"
DAEMON = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/buspirate-daemon"
FAKE = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/fake_buspirate"


class UiTests(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.TemporaryDirectory()
        self.addCleanup(self.home.cleanup)
        self.socket = os.path.join(self.home.name, "d.sock")

    def configure(self, text):
        folder = os.path.join(self.home.name, "buspirate-gpd")
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, "config.toml"), "w") as f:
            f.write(text)

    def spawn(self, rows=24, columns=80, locale="C.UTF-8", args=(), env=None):
        extra = env or {}
        pid, master = pty.fork()
        if pid == 0:
            fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))
            env = dict(os.environ, TERM="xterm-256color", LC_ALL=locale,
                       XDG_CONFIG_HOME=self.home.name,
                       BUSPIRATE_GPD_SOCKET=self.socket)
            env.pop("NO_COLOR", None)
            env.pop("CTUI_ASCII", None)
            env.update(extra)
            os.execve(BINARY, [BINARY, *args], env)
        self.addCleanup(self.reap, pid, master)
        return pid, master

    def reap(self, pid, master):
        try:
            os.kill(pid, 9)
            os.waitpid(pid, 0)
        except (ChildProcessError, ProcessLookupError):
            pass
        os.close(master)

    def read_until(self, master, needle, timeout=10):
        data, end = b"", time.monotonic() + timeout
        while needle not in data:
            left = end - time.monotonic()
            if left <= 0:
                self.fail(f"{needle!r} not shown; got {data[-400:]!r}")
            ready, _, _ = select.select([master], [], [], left)
            if not ready:
                continue
            try:
                chunk = os.read(master, 4096)
            except OSError:
                break
            if not chunk:
                break
            data += chunk
        self.assertIn(needle, data)
        return data

    def wait_exit(self, pid, master, timeout=10):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if select.select([master], [], [], 0.05)[0]:
                try:
                    os.read(master, 4096)
                except OSError:
                    pass
            done, status = os.waitpid(pid, os.WNOHANG)
            if done:
                return os.waitstatus_to_exitcode(status)
        self.fail("the interface did not exit")

    def test_shows_the_bars_and_quits_on_q(self):
        pid, master = self.spawn()
        self.read_until(master, b"buspirate-gpd")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_quits_on_ctrl_q(self):
        pid, master = self.spawn()
        self.read_until(master, b"buspirate-gpd")
        os.write(master, b"\x11")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_footer_starts_with_the_name_and_ends_with_the_version(self):
        version = subprocess.run([BINARY, "--version"], capture_output=True, check=True).stdout.strip()
        pid, master = self.spawn()
        data = self.read_until(master, version)
        self.assertLess(data.rindex(b"buspirate-gpd"), data.rindex(version))
        self.assertNotIn(b"buspirate-gpd", data[data.rindex(version):])
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_header_starts_with_the_brand_icon(self):
        pid, master = self.spawn()
        data = self.read_until(master, b"buspirate-gpd")
        self.assertIn(" \uf2db ".encode(), data)
        self.assertNotIn(b"[#]", data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_brand_is_an_ascii_tag_outside_utf8(self):
        pid, master = self.spawn(locale="C")
        data = self.read_until(master, b"buspirate-gpd")
        self.assertIn(b" [#] ", data)
        self.assertNotIn("\uf2db".encode(), data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_ascii_draws_the_ascii_tag_in_a_utf8_locale(self):
        pid, master = self.spawn(args=["--ascii"])
        data = self.read_until(master, b"buspirate-gpd")
        self.assertIn(b" [#] ", data)
        self.assertNotIn("\uf2db".encode(), data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def colours(self, **spawn):
        pid, master = self.spawn(**spawn)
        data = self.read_until(master, b"buspirate-gpd")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)
        return re.findall(rb"\x1b\[(?:[0-9;]*;)?[34](?:8;5;[0-9]+|[0-7])(?:;[0-9;]*)?m", data)

    def test_no_color_and_the_variable_draw_without_colours(self):
        self.assertTrue(self.colours())
        self.assertFalse(self.colours(args=["--no-color"]))
        self.assertFalse(self.colours(env={"NO_COLOR": "1"}))

    def test_requires_a_terminal(self):
        result = subprocess.run([BINARY], stdin=subprocess.DEVNULL, capture_output=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"an interactive terminal is required", result.stderr)

    def open_help(self, key=b"\x1bOP"):
        pid, master = self.spawn()
        self.read_until(master, b"buspirate-gpd")
        os.write(master, key)
        self.read_until(master, b"shortcuts")
        return pid, master

    def still_running(self, pid, master, delay=0.3):
        end = time.monotonic() + delay
        while time.monotonic() < end:
            if select.select([master], [], [], 0.05)[0]:
                os.read(master, 4096)
            if os.waitpid(pid, os.WNOHANG)[0]:
                return False
        return True

    def close_and_quit(self, pid, master, closing):
        os.write(master, closing)
        time.sleep(0.2)  # past the escape delay
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_f1_opens_the_shortcuts_and_esc_closes_them(self):
        pid, master = self.open_help()
        self.close_and_quit(pid, master, b"\x1b")

    def test_question_mark_opens_the_shortcuts_and_f1_closes_them(self):
        pid, master = self.open_help(b"?")
        self.close_and_quit(pid, master, b"\x1bOP")

    def test_q_in_the_shortcuts_closes_them_only(self):
        pid, master = self.open_help()
        os.write(master, b"q")
        self.assertTrue(self.still_running(pid, master))
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_close_button_closes_the_shortcuts(self):
        helper = os.path.join(os.path.dirname(BINARY), "test_help")
        result = subprocess.run([helper, "--close", "24", "80"], capture_output=True, check=True)
        y, x = (int(n) + 1 for n in result.stdout.split())
        pid, master = self.open_help()
        click = f"\x1b[<0;{x};{y}M\x1b[<0;{x};{y}m".encode()
        self.close_and_quit(pid, master, click)

    def test_the_configuration_binds_the_shortcuts(self):
        self.configure('[keybindings]\nquit = "x"\nhelp = "h"\n')
        pid, master = self.spawn()
        self.read_until(master, b"buspirate-gpd")
        os.write(master, b"h")
        self.read_until(master, b"shortcuts")
        os.write(master, b"h")
        os.write(master, b"q")
        self.assertTrue(self.still_running(pid, master))
        os.write(master, b"x")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_an_invalid_configuration_stops_before_the_interface(self):
        self.configure("[colours]\n")
        pid, master = self.spawn()
        self.read_until(master, b"colours: unknown configuration table")
        self.assertEqual(self.wait_exit(pid, master), 1)



class Session:
    """The interface in a pseudo-terminal, and what it shows."""

    def __init__(self, test, rows=30, columns=100, args=()):
        self.test = test
        self.pid, self.master = test.spawn(rows=rows, columns=columns, args=args)
        self.screen = term.Screen(rows, columns)

    def pump(self, delay=0.05):
        if select.select([self.master], [], [], delay)[0]:
            try:
                self.screen.feed(os.read(self.master, 65536))
            except OSError:
                pass

    def words(self):
        """The words on the screen, without the frames nor the line breaks:
        a text that was wrapped reads as it was written."""
        text = self.screen.text()
        for frame in "\u2502|\u2588":
            text = text.replace(frame, " ")
        # The dividers of the bars are private use characters.
        text = "".join(" " if "\ue000" <= c <= "\uf8ff" else c for c in text)
        return " ".join(text.split())

    def wait(self, *needles, timeout=10, gone=()):
        """Waits until the screen shows every needle and none of gone, and
        returns its words."""
        end = time.monotonic() + timeout
        while True:
            self.pump()
            text = self.words()
            if all(n in text for n in needles) and not any(n in text for n in gone):
                return text
            if time.monotonic() > end:
                self.test.fail(f"{needles!r} not shown, or {gone!r} still shown:\n{self.screen.text()}")

    def settle(self, delay=0.4):
        end = time.monotonic() + delay
        while time.monotonic() < end:
            self.pump()
        return self.words()

    def keys(self, data):
        os.write(self.master, data if isinstance(data, bytes) else data.encode())

    def click(self, y, x):
        self.keys(f"\x1b[<0;{x + 1};{y + 1}M\x1b[<0;{x + 1};{y + 1}m")

    def wheel(self, y, x, up):
        self.keys(f"\x1b[<{64 if up else 65};{x + 1};{y + 1}M")

    def quit(self):
        self.keys("q")
        self.test.assertEqual(self.test.wait_exit(self.pid, self.master), 0)


class DeviceTests(UiTests):
    """The interface in front of a daemon and of a simulated Bus Pirate."""

    def start_daemon(self):
        config = os.path.join(self.home.name, "daemon.toml")
        open(config, "w").close()
        daemon = bpd.Daemon(DAEMON, self.home.name, self.socket, "--config", config)
        self.addCleanup(daemon.stop)
        return daemon

    def plug(self, name="ttyUSB0", kind="v3"):
        fake = bpd.FakeBusPirate(FAKE, self.home.name, name, kind)
        self.addCleanup(fake.unplug)
        return fake

    def session(self, **spawn):
        """A device, a daemon holding it and the interface showing it."""
        self.fake = self.plug()
        self.daemon = self.start_daemon()
        ui = Session(self, **spawn)
        ui.wait("Bus Pirate v3.5 on")
        return ui

    def test_says_that_the_daemon_is_not_running(self):
        ui = Session(self)
        ui.wait("buspirate-daemon is not running", "no daemon", "Socket /",
                self.socket[:40], "start buspirate-daemon")
        ui.quit()

    def test_socket_option_wins_over_the_variable(self):
        self.fake = self.plug()
        self.daemon = self.start_daemon()
        real, self.socket = self.socket, os.path.join(self.home.name, "none.sock")
        ui = Session(self)
        ui.wait("buspirate-daemon is not running")
        ui.quit()
        ui = Session(self, args=["--ascii", "--socket", real])
        ui.wait("Bus Pirate v3.5 on")
        ui.quit()

    def test_shows_the_device_and_its_log(self):
        ui = self.session()
        ui.wait("Firmware v6.1 r1676, bootloader 4.4", "probe 3.30 V",
                "Mode HiZ Outputs power supplies off, pull-ups off",
                "Pins AUX high, MOSI low, CLK high, MISO low, CS high",
                # What the daemon logged when it took the device.
                "the supplies and the pull-ups are off")
        ui.quit()

    def test_follows_the_device_and_the_daemon(self):
        self.daemon = self.start_daemon()
        ui = Session(self)
        ui.wait("no Bus Pirate", "no device", "no serial port of an FT232R adapter is plugged in")
        fake = self.plug()
        ui.wait("Bus Pirate v3.5 on", gone=["no Bus Pirate", "no device"])
        fake.unplug()
        ui.wait("no Bus Pirate", "was unplugged", gone=["24FJ64GA002"])
        self.daemon.stop()
        ui.wait("buspirate-daemon is not running", gone=["no Bus Pirate"])
        # A daemon started again is found again, with a log of its own.
        self.plug("ttyUSB1", "community")
        self.start_daemon()
        ui.wait("Community Firmware v7.1", gone=["is not running"])
        ui.quit()

    def test_says_why_a_port_is_not_a_bus_pirate(self):
        self.plug(kind="silent")
        self.start_daemon()
        ui = Session(self)
        ui.wait("no Bus Pirate", "no Bus Pirate answered the probe")
        ui.quit()

    def test_scrolls_the_log(self):
        ui = self.session(rows=20)
        oldest, newest = "bootloader 4.4;", "UART mode entered"
        for mode in (bpd.SPI, bpd.I2C) * 7 + (bpd.UART,):
            self.assertEqual(bpd.command(self.socket, bpd.OP_MODE, mode=mode)[0], bpd.OK)
        ui.wait(newest, gone=[oldest])
        ui.keys("\x1bOH")  # Home: the oldest line
        ui.wait(oldest, gone=[newest])
        ui.keys("\x1bOF")  # End: the newest
        ui.wait(newest, gone=[oldest])
        ui.keys("\x1b[5~\x1b[5~\x1b[5~")  # PageUp
        ui.wait(oldest, gone=[newest])
        ui.keys("\x1b[6~\x1b[6~\x1b[6~")
        ui.wait(newest, gone=[oldest])
        ui.keys("kkkkkkkkkk")
        ui.wait(oldest, gone=[newest])
        ui.keys("jjjjjjjjjj")
        ui.wait(newest, gone=[oldest])
        y, x = ui.screen.find("mode entered")
        for _ in range(8):
            ui.wheel(y, x, up=True)
        ui.wait(oldest, gone=[newest])
        for _ in range(8):
            ui.wheel(y, x, up=False)
        ui.wait(newest, gone=[oldest])
        ui.quit()

    def log(self, ui):
        """The lines of the log on the screen, without the frame."""
        lines = ui.screen.lines()
        top = ui.screen.find("Log")[0]
        return [line.strip("\u2502\u2588| ") for line in lines[top + 1:-2]]

    def switch(self, times):
        """Adds lines to the log, as another client does."""
        for i in range(times):
            self.assertEqual(bpd.command(self.socket, bpd.OP_SWITCH, target=bpd.POWER,
                                         on=i % 2 == 0)[0], bpd.OK)

    def test_follows_the_log_or_not(self):
        ui = self.session(rows=20)
        self.switch(20)
        ui.wait("power supplies off", "HiZ power supplies off")
        self.assertNotIn("not followed", ui.settle(0.8))
        ui.keys("f")
        ui.wait("Log (not followed)")
        held = self.log(ui)
        # The lines added meanwhile do not move the ones being read.
        self.assertEqual(bpd.command(self.socket, bpd.OP_MODE, mode=bpd.HIZ)[0], bpd.OK)
        ui.settle(1.2)
        self.assertEqual(self.log(ui), held)
        ui.keys("f")
        ui.wait("HiZ mode", gone=["not followed"])
        self.assertNotEqual(self.log(ui), held)
        # Scrolling up stops following too, and End follows again.
        ui.keys("k")
        ui.wait("Log (not followed)")
        ui.keys("\x1bOF")
        ui.wait(gone=["not followed"])
        ui.quit()

    def test_clears_the_log(self):
        ui = self.session()
        taken = "the supplies and the pull-ups are off"
        ui.wait(taken)
        other = Session(self)
        other.wait(taken)
        ui.keys("\x0c")
        ui.wait("Log", gone=[taken])
        ui.settle(1.2)
        self.assertFalse(any(self.log(ui)))
        # The new lines are shown, the cleared ones do not come back.
        self.switch(1)
        ui.wait("HiZ power supplies on", gone=[taken])
        # The daemon and the other clients keep theirs.
        other.wait(taken, "HiZ power supplies on")
        other.quit()
        # The log is still not followed once cleared.
        ui.keys("f\x0c")
        ui.wait("Log (not followed)", gone=["HiZ power supplies on"])
        ui.quit()

    def test_the_shortcuts_list_the_log_keys(self):
        ui = self.session()
        ui.keys("?")
        ui.wait("Keyboard shortcuts", "Up / k Scroll the log up",
                "End Go to the newest line", "f Follow the log",
                "Ctrl+L Clear the log")
        ui.keys("\x1b")
        ui.wait(gone=["Keyboard shortcuts"])
        ui.quit()

    def told(self, **expected):
        """Waits until the device was told what is expected of it."""
        def reached():
            state = self.fake.state()
            return all(state[name] == value for name, value in expected.items())
        bpd.wait_for(reached)

    def test_nothing_is_switched_without_being_asked(self):
        ui = self.session()
        ui.settle(1.2)
        self.told(mode=bpd.SIM_BBIO, power=0, pullups=0, restarts=1)
        ui.quit()
        self.told(mode=bpd.SIM_BBIO, power=0, pullups=0, restarts=1)

    def test_enters_the_modes(self):
        ui = self.session()
        ui.keys("3")
        ui.wait("Mode I2C, 400 kHz", "I2C mode, the supplies and the pull-ups off",
                "Outputs power supplies off, pull-ups off, AUX low, CS high")
        self.told(mode=bpd.SIM_I2C)
        ui.keys("2")
        ui.wait("Mode SPI, 125 kHz")
        self.told(mode=bpd.SIM_SPI)
        ui.keys("4")
        ui.wait("Mode UART, 300 bit/s", "Receive the bytes received are not read")
        self.told(mode=bpd.SIM_UART)
        ui.keys("1")
        ui.wait("Mode HiZ Outputs", "probe 3.30 V")
        self.told(mode=bpd.SIM_BBIO)
        ui.quit()

    def test_a_click_on_a_tab_enters_its_mode(self):
        ui = self.session()
        ui.wait("HiZ", "SPI", "I2C", "UART")
        y, x = ui.screen.find(" I2C ")
        self.assertEqual(y, 0)
        ui.click(y, x + 2)
        ui.wait("Mode I2C, 400 kHz")
        self.told(mode=bpd.SIM_I2C)
        # A click on the tab of the mode the device is in changes nothing.
        self.assertEqual(bpd.command(self.socket, bpd.OP_SWITCH, target=bpd.POWER, on=True)[0], bpd.OK)
        ui.wait("power supplies on")
        y, x = ui.screen.find(" I2C ")
        ui.click(y, x + 2)
        ui.settle(0.8)
        self.told(mode=bpd.SIM_I2C, power=1)
        y, x = ui.screen.find(" HiZ ")
        ui.click(y, x + 2)
        ui.wait("Mode HiZ Outputs power supplies off")
        self.told(mode=bpd.SIM_BBIO, power=0)
        ui.quit()

    def test_switches_the_supplies_and_the_pins(self):
        ui = self.session()
        ui.keys("p")
        ui.wait("Outputs power supplies on, pull-ups off", "HiZ power supplies on")
        self.told(power=1, pullups=0)
        ui.keys("u")
        ui.wait("Outputs power supplies on, pull-ups on")
        self.told(power=1, pullups=1)
        ui.keys("p")
        ui.wait("Outputs power supplies off, pull-ups on")
        self.told(power=0, pullups=1)
        # AUX and CS are pins of the bus modes.
        ui.keys("a")
        ui.wait("AUX and CS are driven in a bus mode only")
        ui.keys("2")
        ui.wait("Mode SPI", "Outputs power supplies off, pull-ups off, AUX low, CS high")
        self.told(power=0, pullups=0)
        ui.keys("a")
        ui.wait("AUX high, CS high")
        self.told(aux=1, cs=1, power=0)
        ui.keys("e")
        ui.wait("AUX high, CS low")
        self.told(aux=1, cs=0)
        ui.keys("ae")
        ui.wait("AUX low, CS high")
        self.told(aux=0, cs=1, power=0, pullups=0)
        ui.quit()

    def test_probe_looks_for_a_bus_pirate_again(self):
        self.fake = self.plug(kind="silent")
        self.start_daemon()
        ui = Session(self)
        ui.wait("no Bus Pirate answered the probe")
        self.told(received=20)
        ui.settle(1.5)
        self.told(received=20)
        ui.keys("r")
        self.told(received=40, zeros=1)
        ui.quit()

    def test_actions_without_a_daemon_or_a_device(self):
        ui = Session(self)
        ui.wait("buspirate-daemon is not running")
        ui.keys("p3r")
        ui.wait("no daemon buspirate-daemon is not running")
        self.start_daemon()
        ui.wait("no Bus Pirate")
        ui.keys("p")
        ui.wait("no device no Bus Pirate is held")
        ui.quit()

    def test_the_configuration_binds_the_device_actions(self):
        self.configure('[keybindings]\npower = "P"\nmode-i2c = ["i", "F5"]\n')
        ui = self.session()
        ui.keys("p3")
        ui.settle(0.6)
        self.told(mode=bpd.SIM_BBIO, power=0)
        ui.keys("P")
        self.told(power=1)
        ui.keys("\x1b[15~")
        self.told(mode=bpd.SIM_I2C)
        ui.keys("?")
        ui.wait("P Switch the power supplies", "i / F5 I2C mode",
                "e Drive CS high or low", "r Look for a Bus Pirate again")
        ui.keys("\x1b")
        ui.wait(gone=["Keyboard shortcuts"])
        ui.quit()

    def close_cell(self, kind, rows=30, columns=100):
        helper = os.path.join(os.path.dirname(BINARY), "test_request")
        result = subprocess.run([helper, "--close", kind, str(rows), str(columns)],
                                capture_output=True, check=True)
        return tuple(int(n) for n in result.stdout.split())

    def test_configures_spi(self):
        ui = self.session()
        ui.keys("2c")
        ui.wait("SPI settings", "Speed 125 kHz", "Clock idle low", "Enter: apply")
        # The keys belong to the dialog: nothing is switched behind it.
        ui.keys("p3")
        ui.keys("\x1bOC\x1bOC\x1bOB\x1bOC\r")
        ui.wait("Mode SPI, 1 MHz, clock idle high", "SPI configured", gone=["SPI settings"])
        self.told(mode=bpd.SIM_SPI, speed=3, power=0)
        ui.quit()

    def test_configures_i2c_and_uart(self):
        ui = self.session()
        ui.keys("3c")
        ui.wait("I2C settings", "Speed 400 kHz")
        ui.keys("\x1bOD\x1bOD\r")
        ui.wait("Mode I2C, 50 kHz", gone=["I2C settings"])
        self.told(speed=1)
        ui.keys("4c")
        ui.wait("UART settings", "Speed 300", "Format 8N", "Stop bits 1")
        ui.keys("\x7f\x7f\x7f12\r")
        ui.wait("Speed: a number from 300 to 1000000")
        ui.keys("\x7f\x7f9600\x1bOB\x1bOC\r")
        ui.wait("Mode UART, 9600 bit/s, 8E, 1 stop bit", gone=["UART settings"])
        self.told(mode=bpd.SIM_UART, divisor=416)
        ui.quit()

    def test_esc_and_the_close_button_leave_the_settings(self):
        ui = self.session()
        ui.keys("2c")
        ui.wait("SPI settings")
        ui.keys("\x1bOC\x1b")
        ui.wait(gone=["SPI settings"])
        before = self.fake.state()["received"]
        ui.keys("c")
        ui.wait("SPI settings", "Speed 125 kHz")
        ui.keys("\x1bOC")
        ui.wait("Speed 250 kHz")
        ui.click(*self.close_cell("spi"))
        ui.wait(gone=["SPI settings"])
        ui.settle(0.6)
        # Nothing was sent to the device.
        self.told(mode=bpd.SIM_SPI, received=before)
        # In a text field q is a character, and Esc still closes.
        ui.keys("4c")
        ui.wait("UART settings")
        ui.keys("q")
        self.assertTrue(self.still_running(ui.pid, ui.master))
        ui.keys("\x1b")
        ui.wait(gone=["UART settings"])
        ui.quit()

    def test_settings_need_a_bus_mode_and_follow_it(self):
        ui = self.session()
        ui.keys("c")
        ui.wait("HiZ has no settings", gone=["settings Speed"])
        ui.keys("3c")
        ui.wait("I2C settings")
        # Another client changes the mode: the dialog goes with it.
        self.assertEqual(bpd.command(self.socket, bpd.OP_MODE, mode=bpd.SPI)[0], bpd.OK)
        ui.wait("Mode SPI", gone=["I2C settings"])
        ui.keys("?")
        ui.wait("c Change the settings of the mode")
        ui.keys("\x1b")
        ui.wait(gone=["Keyboard shortcuts"])
        ui.quit()

    def test_scans_the_i2c_bus(self):
        ui = self.session()
        ui.keys("s")
        ui.wait("this needs the I2C mode")
        ui.keys("3s")
        ui.wait("2 addresses acknowledged: 0x50 0x68", "scan: 2 addresses acknowledged: 0x50 0x68")
        self.told(mode=bpd.SIM_I2C, power=0, pullups=0)
        ui.keys("?")
        ui.wait("s Scan the I2C bus")
        ui.keys("\x1b")
        ui.wait(gone=["Keyboard shortcuts"])
        ui.quit()

    def test_monitors_the_uart(self):
        ui = self.session()
        ui.keys("m")
        ui.wait("this needs the UART mode")
        ui.keys("4")
        ui.wait("Receive the bytes received are not read")
        self.fake.receive(b"lost")
        ui.keys("m")
        ui.wait("Receive the bytes received are logged", "monitoring the bytes received")
        self.told(echo=1)
        self.fake.receive(b"hello\r\n")
        ui.wait("68 65 6c 6c 6f 0d 0a", "hello..")
        self.assertNotIn("lost", ui.words())
        ui.keys("m")
        ui.wait("Receive the bytes received are not read", "not monitoring")
        self.told(echo=0)
        # Entering a mode stops the monitor.
        ui.keys("m")
        ui.wait("Receive the bytes received are logged")
        ui.keys("4")
        ui.wait("Receive the bytes received are not read")
        ui.keys("?")
        ui.wait("m Monitor the UART, or stop")
        ui.keys("\x1b")
        ui.wait(gone=["Keyboard shortcuts"])
        ui.quit()

    def test_writes_and_reads_i2c(self):
        ui = self.session()
        ui.keys("t")
        ui.wait("HiZ has no bus to write to")
        ui.keys("3t")
        ui.wait("I2C write and read", "Address", "Write", "Read", "Enter: run")
        ui.keys("\r")
        ui.wait("Address: a hexadecimal number from 0 to 7f")
        # A pointer and three bytes written to the memory at 0x50.
        ui.keys("50\t00 \"abc\"\r")
        ui.wait("0x50: 4 written, 0 read", "write 0x50: 00 61 62 63", gone=["I2C write and read"])
        # The dialog comes back as it was left: the pointer, then a read.
        ui.keys("t")
        ui.wait("I2C write and read", "Address 50")
        ui.keys("\t" + "\x7f" * 6 + "\t3\r")
        ui.wait("0x50: 1 written, 3 read", "read 0x50: 61 62 63", gone=["I2C write and read"])
        # A chip that is not there does not acknowledge.
        ui.keys("t")
        ui.wait("I2C write and read")
        ui.keys("\x7f\x7f51\r")
        ui.wait("no acknowledge from 0x51", gone=["I2C write and read"])
        self.told(mode=bpd.SIM_I2C, power=0, pullups=0)
        ui.quit()

    def test_writes_and_reads_spi_and_uart(self):
        ui = self.session()
        ui.keys("2t")
        ui.wait("SPI write and read")
        ui.keys("9f\t3\r")
        ui.wait("1 written, 3 more read", "read: 00 ef 40 18", gone=["SPI write and read"])
        self.told(mode=bpd.SIM_SPI, cs=1)
        ui.keys("4t")
        ui.wait("UART write")
        ui.keys("\x7f\x7f\"AT\\r\"\r")
        ui.wait("3 written", "41 54 0d", gone=["Enter: run"])
        self.told(mode=bpd.SIM_UART, sent=b"AT\r")
        ui.quit()

    def test_esc_and_the_close_button_leave_the_transfer(self):
        ui = self.session()
        ui.keys("3")
        ui.wait("Mode I2C")
        before = self.fake.state()["received"]
        ui.keys("t")
        ui.wait("I2C write and read")
        # The keys are typed in the dialog: q does not quit.
        ui.keys("5q\x1b")
        ui.wait(gone=["I2C write and read"])
        ui.keys("t")
        ui.wait("I2C write and read", "Address 5q")
        ui.click(*self.close_cell("transfer"))
        ui.wait(gone=["I2C write and read"])
        ui.settle(0.6)
        self.told(mode=bpd.SIM_I2C, received=before)
        ui.keys("?")
        ui.wait("t Write and read bytes on the bus")
        ui.keys("\x1b")
        ui.wait(gone=["Keyboard shortcuts"])
        ui.quit()

    def test_a_small_terminal_keeps_working(self):
        self.plug()
        self.start_daemon()
        for rows, columns in ((6, 30), (3, 12), (1, 5)):
            ui = Session(self, rows=rows, columns=columns)
            if rows == 6:
                ui.wait("Bus Pirate v3.5", "HiZ")
            ui.settle()
            ui.keys("\x1b[5~kj3p?")
            ui.settle()
            ui.keys("\x1bc")
            ui.settle()
            ui.keys("\x1b")
            ui.settle()
            ui.quit()


# The tests of UiTests run once, not again from its subclass.
DeviceTests.__test__ = True
for name in [n for n in dir(UiTests) if n.startswith("test_")]:
    setattr(DeviceTests, name, None)


if __name__ == "__main__":
    unittest.main()
