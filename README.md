# buspirate-gpd

[![ci](https://github.com/goabonga/buspirate-gpd/actions/workflows/ci.yml/badge.svg)](https://github.com/goabonga/buspirate-gpd/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/goabonga/buspirate-gpd)](https://github.com/goabonga/buspirate-gpd/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A companion terminal application for the Bus Pirate debugging tool.

It is made of two programs: `buspirate-daemon`, which detects a Bus Pirate
v3.6, holds its serial port and serves it on a Unix socket, and `buspirate`,
the terminal interface, which shows what the daemon holds and acts on it:
the mode, the power supplies, the pull-ups and the pins, and the I2C, SPI and
UART buses. The other functions of the Bus Pirate — 1-Wire, raw 2-wire and
3-wire, JTAG, the programmers, PWM, the frequency counter, the logic
analyser, the bus sniffers and the UART bridge — are not supported.

Only the Bus Pirate v3 hardware (v3.6, and the v3a, v3b and v3.5 that run
the same firmware) is supported; the Bus Pirate v4, v5 and v6 are not.

buspirate-gpd is an independent project: it is not affiliated with, nor
endorsed by, the maker of the Bus Pirate.

## Requirements

- a C11 compiler (gcc or clang) and a C++11 compiler (g++ or clang++);
- [ctui](https://github.com/goabonga/ctui) >= 0.2.0, ncursesw, json-c and
  toml11, found with `pkg-config`;
- Python 3 for the daemon and interface tests.

## Usage

```bash
buspirate [--ascii] [--no-color] [--socket PATH]
buspirate --help
buspirate --version
buspirate --dump-config
buspirate --check-config
```

`--ascii` keeps the interface to ASCII characters, for a font without the
other ones; `--no-color` runs it without colours, as the `NO_COLOR`
environment variable does.

buspirate asks `buspirate-daemon` twice a second, on the socket of
`--socket PATH`, else of `$BUSPIRATE_GPD_SOCKET`, else on
`/run/buspirate-gpd/buspirate-daemon.sock`, and shows:

- the Bus Pirate and its serial port, the versions of its hardware, firmware
  and bootloader, and its chip;
- its bus mode and the settings of that mode;
- whether the power supplies and the pull-ups are on, and in a bus mode the
  levels driven on AUX and CS;
- in HiZ, the levels read on the AUX, MOSI, CLK, MISO and CS pins and the
  voltage on the ADC probe;
- the log of the daemon: what it did to the device and the bytes exchanged,
  which can be scrolled.

From there the keys enter a bus mode — HiZ, SPI, I2C or UART — and switch
the power supplies, the pull-up resistors and, in a bus mode, the AUX and CS
pins. What the daemon answered is shown.

- Nothing is ever switched on its own: starting or quitting buspirate changes
  nothing on the device, and a supply, the pull-ups or a pin only change when
  their key is pressed.
- Entering a mode, HiZ included, turns the supplies and the pull-ups off.
- In a bus mode the Bus Pirate sets the supplies, the pull-ups, AUX and CS
  with one command: the first switch of any of them also drives AUX low and
  leaves CS high, until those are switched themselves. CS high is released
  rather than driven while the outputs are open drain.
- Several buspirate share the one device: each shows what the others did.

`c` opens the settings of the mode the device is in; `Enter` applies them,
`Esc` or the close button leaves them as they are. In it `Up`, `Down` and
`Tab` move between the settings, `Left` and `Right` step through the choices
of one and `Space` lists them.

| Mode | Settings |
| ---- | -------- |
| I2C | speed: 5, 50, 100 or 400 kHz |
| SPI | speed: 30, 125, 250 kHz, 1, 2, 2.6, 4 or 8 MHz; clock idle low or high; data out on the idle to active or the active to idle edge; input sampled at the middle or the end; outputs open drain or 3.3 V |
| UART | speed: 300 to 1000000 bit/s; format 8N, 8E, 8O or 9N; 1 or 2 stop bits; line idle high or low; outputs open drain or 3.3 V |

Entering a mode puts its settings back to those the Bus Pirate starts it
with: I2C at 400 kHz; SPI at 125 kHz, clock idle low, data out on the active
to idle edge, sampled at the middle, open drain; UART at 300 bit/s, 8N, 1
stop bit, idle high, open drain.

`s` scans the I2C bus: each seven bit address from 0x08 to 0x77 is addressed
for a write, and those that acknowledged are named. A scan writes no data,
but every chip of the bus sees its address: it is run only when asked.

`m` starts and stops the monitor of the UART: while it is on, the bytes the
Bus Pirate receives are added to the log, in hexadecimal and as text. They
are not read while it is off, and entering a mode stops it.

`t` writes and reads bytes on the bus of the mode; `Enter` runs the
operation, `Esc` or the close button gives it up. The bytes written and read
are added to the log.

| Mode | Operation |
| ---- | --------- |
| I2C | the bytes are written to the chip at the seven bit address given (in hexadecimal), then as many bytes as asked are read from it; the bus is stopped at the first byte the chip does not acknowledge |
| SPI | CS is driven low, the bytes are written, then as many bytes as asked are read, and CS is released; what the chip sent while the bytes were written is in the log too |
| UART | the bytes are sent |

The bytes are typed as hexadecimal bytes (`a0`, `0x1f`), runs of them
(`a01f`) and texts between double quotes (`"AT\r\n"`, with the escapes
`\r`, `\n`, `\t`, `\0`, `\\` and `\"`), separated by spaces or commas.
One operation writes and reads at most 256 bytes.

When the daemon is not running, when its socket is not open to the user, or
when no Bus Pirate is plugged in, buspirate says so, says why — a serial port
that did not answer as a Bus Pirate v3 is named — and keeps asking: a device
or a daemon that comes back is shown again. `r` has the daemon probe again
the ports it gave up on.

## The daemon

`buspirate-daemon` looks every second for a Bus Pirate on the serial ports,
whether it was plugged in before or after the daemon started, takes the first
one it finds and holds its serial port until the device is unplugged or the
daemon stops. It reads the versions of the hardware, of the firmware and of
the bootloader, and serves the device on a Unix socket: its state, the bus
mode, the power supplies, the pull-up resistors, the AUX and CS pins, the
voltage probe and the pin levels, an I2C address scan, bytes written to and
read from an I2C or SPI device, bytes sent to and received from a UART, and a
log of what was exchanged.

```bash
buspirate-daemon [--socket PATH] [--config FILE]
buspirate-daemon [--config FILE] --check-config
buspirate-daemon --help
buspirate-daemon --version
buspirate-daemon --dump-config
```

| Option | Meaning |
| --- | --- |
| `--socket PATH` | listen on `PATH` instead of `$BUSPIRATE_GPD_SOCKET`, or of `/run/buspirate-gpd/buspirate-daemon.sock` when the variable is not set |
| `--config FILE` | read the configuration `FILE` instead of `/etc/buspirate-gpd/daemon.toml`; a named file must exist |
| `--check-config` | validate the configuration and exit |
| `--dump-config` | write the default configuration, as TOML, to the standard output and exit |

The socket is created with the permissions `0660` and removed when the daemon
stops on `SIGINT` or `SIGTERM`. Each client asks one thing per connection and
the requests are answered one after the other: several clients share the one
device and see the same state. The daemon exits with 0 when stopped, 1 when
its configuration is invalid or it cannot listen on its socket, and 2 for a
bad command line.

### Which serial ports are probed

A Bus Pirate v3 is a serial port behind an FT232R USB adapter, with the USB
identifiers every FT232R has (`0403:6001`): nothing tells it from the many
other devices built on the same adapter before it is spoken to. By default
the daemon therefore **probes the `ttyUSB` port of every FT232R adapter**: it
opens the port at 115200 bit/s, 8N1 — which, as any program opening a serial
port does, raises its DTR and RTS lines — and writes up to twenty bytes of
value zero, the sequence that takes a Bus Pirate to its binary mode. Nothing
else is written unless a Bus Pirate answered. A port that did not answer as
a Bus Pirate v3 is closed and not probed again until it is unplugged and
plugged in again, or a client asks for a new probe. A port that another
program locked is not probed.

If another device of yours must never receive those bytes, restrict the
detection in `/etc/buspirate-gpd/daemon.toml`:

```toml
[device]
# The only serial port to probe, whatever adapter it belongs to.
path = "/dev/serial/by-id/usb-FTDI_FT232R_USB_UART_A1B2C3D4-if00-port0"
# Or: serial ports that are never opened.
exclude = ["/dev/ttyUSB1"]
```

With `path`, no other port is ever opened, and the port is probed whatever
its USB identifiers. [examples/daemon.toml](examples/daemon.toml) is the
default configuration.

### What the daemon does to the device

- Taking the device **resets it**: the daemon puts it in its binary mode and
  restarts it once to read its versions. Whatever mode it was in, it ends in
  HiZ with the power supplies and the pull-ups off, all pins inputs.
- Changing the bus mode also turns the supplies and the pull-ups off.
- The supplies, the pull-ups and the AUX and CS pins are only switched when a
  client asks. In a bus mode the Bus Pirate sets the four with one command:
  the first switch of any of them also drives AUX low and leaves CS high,
  until those are switched themselves.
- When the daemon stops, or gives the device up, it restarts it: the Bus
  Pirate is back in its text terminal, in HiZ, supplies and pull-ups off.
  While the daemon holds the port no other program can use the Bus Pirate.
- A device that stops answering is taken back to HiZ, or given up after a
  message when it stays silent; it is taken again when it is plugged in
  again or a client asks for a new probe.
- The daemon never updates the firmware and never starts the bootloader.

The pin levels and the voltage probe are read in HiZ only. Not implemented:
1-Wire, raw 2-wire and 3-wire, JTAG, the PIC and AVR programming modes, the
bus sniffers, the transparent UART bridge, PWM, the frequency counter,
continuous voltage measurement, the logic analyser, the self-tests and the
reading of the supply voltages.

### The service

`make install` also installs `buspirate-daemon.service` and the system user
`buspirate-gpd` it runs as: without any capability, without network, and
with no device but the USB serial ports (`ttyUSB`). The service is given the
group that owns the serial ports, `uucp` as on Arch Linux; build with
`make SERIAL_GROUP=dialout install` where the ports belong to `dialout`.
Create the user, then start the daemon now and at every boot:

```bash
sudo systemd-sysusers
sudo systemctl enable --now buspirate-daemon.service
```

The socket belongs to the group `buspirate-gpd`: add the users who run
`buspirate` to it, then log in again. They do not need to be in the group of
the serial ports.

```bash
sudo usermod -aG buspirate-gpd "$USER"
```

`journalctl -u buspirate-daemon.service` shows why the daemon cannot start.
A `path` of the configuration that is not a `ttyUSB` port must also be
allowed to the service, with a drop-in (`sudo systemctl edit
buspirate-daemon.service`):

```ini
[Service]
DeviceAllow=char-ttyACM rw
```

## Exit status

| Status | Meaning |
| --- | --- |
| `0` | success |
| `1` | the terminal is not interactive or cannot be initialised, or the configuration is invalid |
| `2` | invalid command line; the usage is printed on the standard error |

## Keys

| Default keys | Action |
| --- | --- |
| `F1`, `?` | show the keyboard shortcuts |
| `Esc` | close the keyboard shortcuts |
| `q`, `Ctrl+Q` | quit |
| `1` | enter HiZ: everything off, the pins and the probe are read |
| `2` | enter the SPI mode |
| `3` | enter the I2C mode |
| `4` | enter the UART mode |
| `p` | switch the power supplies on or off |
| `u` | switch the pull-up resistors on or off |
| `a` | drive AUX high or low (bus modes) |
| `e` | drive CS high or low (bus modes) |
| `c` | change the settings of the mode |
| `t` | write and read bytes on the bus |
| `s` | scan the I2C bus |
| `m` | start or stop the monitor of the UART |
| `r` | look for a Bus Pirate again |
| `Up`, `k` | scroll the log up |
| `Down`, `j` | scroll the log down |
| `PageUp`, `PageDown` | scroll the log by a page |
| `Home` | go to the oldest line of the log |
| `End` | go to the newest line and follow the log again |
| `f` | follow the log, or stop following it |
| `Ctrl+L` | clear the log |

The mouse wheel scrolls the log too, and a click on the name of a mode
enters it.

While the log is not followed, which scrolling up does too, the lines on the
screen stay where they are and the new ones are added below them.

Clearing empties the log of this buspirate only: the daemon keeps its last
256 lines, which the others still show and which come back when buspirate is
started again.

The keys can be changed in the [configuration](#configuration).

## Configuration

buspirate reads `$XDG_CONFIG_HOME/buspirate-gpd/config.toml` (by default
`~/.config/buspirate-gpd/config.toml`) when it exists. Values left out keep their
defaults; an invalid file stops buspirate with a message.

```bash
mkdir -p ~/.config/buspirate-gpd
buspirate --dump-config > ~/.config/buspirate-gpd/config.toml   # start from the defaults
buspirate --check-config                                  # validate the file
```

`[keybindings]` binds each action (`help`, `quit`, `up`, `down`, `page-up`,
`page-down`, `top`, `bottom`, `mode-hiz`, `mode-spi`, `mode-i2c`,
`mode-uart`, `power`, `pullups`, `aux`, `cs`, `probe`, `configure`, `scan`, `monitor`, `transfer`,
`follow`, `clear`) to a shortcut or to a list of up to four: a printable character (`q`, `?`), `Ctrl+A` to `Ctrl+Z`, `F1`
to `F24`, `Up`, `Down`, `Left`, `Right`, `Home`, `End`, `PageUp`, `PageDown`,
`Enter`, `Tab`, `Space`, `Backspace` or `Delete`. An empty list disables an
action, except `quit`; a key cannot be bound to two actions.

`[theme]` sets the colours (`foreground`, `background`, `bar`, `dark`, `soft`,
`inactive`, `text`, `green`, `red`, `yellow`, `info`, `green_bright`,
`yellow_bright`, `red_bright`, `accent`, `cyan`, `black`), each as an
xterm-256 index (`-1` is the terminal default), a colour name (`red`,
`bright_blue`, `default`) or `#RRGGBB`.

[examples/config.toml](examples/config.toml) lists every setting with its
default value.

## Build

```bash
make
./build/buspirate --version
```

`make` builds `build/buspirate` and `build/buspirate-daemon`.
`make install` installs both under `$(PREFIX)/bin` (default `/usr/local`)
the service under `$(PREFIX)/lib/systemd/system`, the system user under
`$(PREFIX)/lib/sysusers.d`, the manual pages under `$(PREFIX)/share/man`,
the two example configurations under `$(PREFIX)/share/doc/buspirate-gpd`
and the licence under `$(PREFIX)/share/licenses/buspirate-gpd`, honouring
`DESTDIR`; `man ./doc/buspirate.1` reads it from the sources.
`make uninstall` removes the files `make install` put there.

`make help` lists the targets and the build options.

## Tests

```bash
make test
```

The unit tests run with AddressSanitizer and UndefinedBehaviorSanitizer;
pass `SANITIZE=` to disable them on platforms that reject them.
The device tests run against a simulated Bus Pirate on a pseudo-terminal,
and the daemon tests start `buspirate-daemon` on such devices; no test opens
a serial port of the machine. The interface tests drive the program in a
pseudo-terminal.
`make test` also stages `make install` and checks what it ships.

## Code quality

```bash
make format-check   # clang-format
make lint           # clang-tidy
make format         # apply clang-format
```

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

[MIT](LICENSE)
