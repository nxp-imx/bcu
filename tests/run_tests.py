#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Build and run hardware-free regression tests outside the source tree."""

import os
from pathlib import Path
import shlex
import sys
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parent.parent
SOURCES = [
    "tests/test_bcu.c", "tests/test_i2c.c", "tests/test_port.c", "board.c", "board_data.c", "bcu_parser.c",
    "bcu_yaml.c", "bcu_ftdi_eeprom.c",
]


def main():
    packages = ["libftdi1", "yaml-0.1", "libusb-1.0"]
    cflags = subprocess.check_output(
        ["pkg-config", "--cflags", *packages], text=True
    )
    libs = subprocess.check_output(
        ["pkg-config", "--libs", *packages], text=True
    )
    with tempfile.TemporaryDirectory(prefix="bcu-tests-") as directory:
        build = Path(directory)
        (build / "version.h").write_text(
            '#define GIT_VERSION "bcu_1.2.0-test"\n', encoding="utf-8"
        )
        subprocess.run(
            [sys.executable, str(ROOT / "tools/gen_board_data.py"),
             str(ROOT / "boards.yaml"), str(build / "boards_data.h")],
            check=True,
        )
        if (build / "boards_data.h").read_bytes() != (ROOT / "boards_data.h").read_bytes():
            raise SystemExit("boards_data.h is stale, regenerate it from boards.yaml")
        binary = build / "test_bcu"
        command = [*shlex.split(os.environ.get("CC", "cc"))]
        command += shlex.split(os.environ.get("CFLAGS", "-O1 -g"))
        command += ["-std=gnu99", f"-I{build}", f"-I{ROOT}"]
        command += shlex.split(cflags)
        command += [str(ROOT / source) for source in SOURCES]
        command += shlex.split(os.environ.get("LDFLAGS", ""))
        command += [*shlex.split(libs), "-lm", "-o", str(binary)]
        subprocess.run(command, check=True)
        # Config round trips must never open the user's BCU configuration.
        subprocess.run([str(binary)], cwd=build, env={**os.environ, "HOME": "."},
                       timeout=30, check=True)


if __name__ == "__main__":
    main()
