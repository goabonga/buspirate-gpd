# buspirate-gpd

A companion terminal application for the Bus Pirate debugging tool.

buspirate has no feature beyond what is described here yet: it does not
talk to a device.

## Build

```bash
make
./build/buspirate --version
```

`make install` installs the binary under `$(PREFIX)/bin` (default
`/usr/local`), honouring `DESTDIR`.

`make help` lists the targets and the build options.

## Tests

```bash
make test
```

The unit tests run with AddressSanitizer and UndefinedBehaviorSanitizer;
pass `SANITIZE=` to disable them on platforms that reject them.

## Code quality

```bash
make format-check   # clang-format
make lint           # clang-tidy
make format         # apply clang-format
```
