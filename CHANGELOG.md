# Changelog

All notable changes to this project are documented in this file.
The format is based on [Keep a Changelog](https://keepachangelog.com/).

## [0.2.0] - 2027-01-01

### Added

- define the frames and the encoding of the daemon socket (`cb38f2d`)
- encode the binary mode commands of the Bus Pirate v3 (`15a3448`)
- read and write bytes as hexadecimal text (`ee2286b`)
- describe the state of the device, the requests and the results (`b440e26`)
- find the serial ports of FT232R adapters in sysfs (`b0c473a`)
- drive a Bus Pirate v3 on its serial port (`4edf347`)
- serve the Bus Pirate held to clients on a Unix socket (`787fcf2`)
- ask the daemon for the state and for an operation (`4415189`)
- **config**: read the ports the daemon may probe from a file (`0a9322c`)
- add buspirate-daemon, which holds the Bus Pirate for the clients (`b0547d4`)
- **ui**: show the device the daemon holds and its log (`c899230`)
- **cli**: add --socket to name the socket of the daemon (`e9dec40`)
- **ui**: switch the mode, the supplies, the pull-ups and the pins (`9b2c22f`)
- **ui**: change the settings of the mode in a dialog (`bee0a68`)
- **ui**: scan the I2C bus for the addresses that answer (`9a7c66a`)
- **ui**: monitor the bytes the UART receives (`3289d51`)
- **ui**: write and read bytes on the bus in a dialog (`f82581e`)
- **ui**: follow the log or stop following it with a key (`54e050b`)
- **ui**: clear the log with a key (`5795ff3`)

## [0.1.0] - 2027-01-01

### Added

- add the buspirate cli printing its version, built with make (`ce8b5d5`)
- **ui**: open the interface between the ctui tab and status bars (`1f4a244`)
- **ui**: show the keyboard shortcuts on F1 in a closable dialog (`123d17f`)
- **config**: read the keybindings and the theme from config.toml (`69a4096`)
- **ui**: show a brand icon alone in the header (`d07eaf0`)
- **cli**: add the --ascii and --no-color options (`dcb2a07`)
