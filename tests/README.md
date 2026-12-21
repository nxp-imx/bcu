# Hardware-free regression tests

On Linux, install a C compiler, Python 3, pkg-config, and the development
packages for libftdi1, libusb-1.0 and libyaml. Run from any directory:

```sh
python3 tests/run_tests.py
CFLAGS='-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer' \
    python3 tests/run_tests.py
```

The runner builds in a temporary directory, does not overwrite the BCU
binary or version header, and does not open USB devices or board hardware.

Power-monitor tests use a simulated clock and device routes to exercise
refresh timing, shared sense-resistor controls, hidden alternate channels,
and frame rejection on I/O errors. They also check terminal column alignment
across display widths and unit modes. The FTDI tests inspect the actual MPSSE
command bytes and simulate ACKs and short reads without opening a device.

Server tests use local socket pairs and an ephemeral loopback listener. They
exercise split requests, short writes, reconnects and capture output without
opening any board hardware.
