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
