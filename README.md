# bcu (Board Control Utilities)

[![Build status](https://github.com/nxp-imx/bcu/actions/workflows/main.yml/badge.svg)](https://github.com/nxp-imx/bcu/actions/workflows/main.yml)
![GitHub](https://img.shields.io/github/license/nxp-imx/bcu.svg)
[![Coverity Scan Build Status](https://scan.coverity.com/projects/18825/badge.svg)](https://scan.coverity.com/projects/nxpmicro-bcu)

BCU is a command-line tool for controlling NXP boards over FTDI USB. Depending on the board, it can reset the target, select boot modes, control GPIOs, measure power, and read temperature sensors.

For detailed board setup and command options, see the [BCU Wiki](https://github.com/nxp-imx/bcu/wiki) and the `BCU.pdf` release notes on [GitHub Releases](https://github.com/nxp-imx/bcu/releases).

## Installation

### GitHub release binaries

| Platform | Release asset |
| --- | --- |
| Ubuntu x86-64 | `bcu` |
| Ubuntu ARM64 | `bcu_ubuntu_arm64` |
| Windows x64 | `bcu.exe` |
| Windows ARM64 | `bcu_windows_arm64.exe` |
| macOS | `bcu_mac` |

- **Ubuntu:** Install the runtime libraries with `sudo apt install libftdi1-2 libyaml-0-2 libusb-1.0-0` and make the downloaded binary executable with `chmod +x bcu` or `chmod +x bcu_ubuntu_arm64`. See [Linux USB permissions](#linux-usb-permissions) for non-root access.
- **Windows:** Install the [FTDI D2XX driver](https://ftdichip.com/drivers/d2xx-drivers/) for the executable's architecture. It provides `ftd2xx.dll`.
- **macOS:** Install the runtime libraries with `brew install libftdi libyaml libusb`. Check the downloaded binary with `file bcu_mac` and use Homebrew libraries of the same architecture. If the release binary does not match your setup, [build from source](#build-from-source).

### Snap (Linux)

[![Get it from the Snap Store](https://snapcraft.io/static/images/badges/en/snap-store-white.svg)](https://snapcraft.io/bcu-nxp)

The `bcu-nxp` snap requires snapd and uses the `core24` base (Ubuntu 24.04 runtime).

For strict confinement, install with `sudo snap install bcu-nxp`. Connect USB access with `sudo snap connect bcu-nxp:raw-usb` if it is not already connected. Strict mode does not install host udev rules; an administrator can provision the rule below for non-root access.

On Ubuntu with AppArmor, `sudo snap install --devmode bcu-nxp` relaxes confinement and installs the FTDI udev rule automatically if no rule is already installed at that path. No `snap connect` step is needed in devmode. Use `sudo snap refresh bcu-nxp --devmode` to upgrade an existing devmode installation.

### Linux USB permissions

For a native binary or strict snap, install the [FTDI udev rule](snap/local/udev/70-bcu-nxp-ftdi.rules) under `/etc/udev/rules.d/`, run `sudo udevadm control --reload-rules`, and reconnect the FTDI device. The rule grants access to the active local seat and members of `dialout`.

For SSH or headless use on Ubuntu, run `sudo usermod -aG dialout "$USER"` if needed, then log out and back in.

## Quick start

Replace `bcu` with the path to your binary or with `bcu-nxp` if you installed the snap.

```sh
bcu help
bcu lsboard
bcu lsftdi
bcu conf_path
```

Use `lsboard` to find the profile for your board. If several FTDI devices are connected, use `lsftdi` and pass the reported `location_id` as `-id=<location_id>`. For boards with programmed FTDI EEPROM data, `-auto` can detect the profile, but scanning may briefly interrupt serial ports on other connected boards.

For example, to monitor power on an i.MX 95 EVK and write samples to `power.csv`:

```sh
bcu monitor -board=imx95evk19 -dump=power.csv
```

Press Ctrl+C to stop monitoring. Use `bcu conf_path` to locate the YAML configuration file.

## Board support

Pass the exact profile name to `-board=<profile>`. The profiles below are registered in [`board.c`](./board.c); run `bcu lsboard` to see which profiles are available in your installed version. Not every profile supports every command.

| Board family | Profiles |
| --- | --- |
| i.MX 8DXL | `imx8dxlevk`, `imx8dxlevkc1`, `imx8dxl_ddr3_evk`, `imx8dxl_obx` |
| i.MX 8M Plus | `imx8mpevk`, `imx8mpevkpwra0`, `imx8mpevkpwra1`, `imx8mpddr4` |
| i.MX 8ULP | `imx8ulpevkb2`, `imx8ulpevk9`, `imx8ulpwatchval`, `imx8ulpwatchuwb` |
| i.MX 91 | `imx91evk11`, `imx91qsb` |
| i.MX 93 | `imx93evk11`, `imx93evk11b1`, `imx93evk14`, `imx93qsb`, `imx93wevk` |
| i.MX 95 | `imx95evk15`, `imx95evk19` |
| i.MX 943 | `imx943evk19a0`, `imx943evk19b1`, `imx943obx` |
| i.MX 952 | `imx952evk15`, `imx952evk19` |
| S32N79-RDB | `s32n79rdb` |
| NXP custom | `nxp_custom`, `nxp_custom_revB` |
| Bench | `bench_imx8qm`, `bench_imx8qm_revB`, `bench_imx8qxp`, `bench_imx8qxp_revB`, `bench_imx8mq`, `bench_imx6ull`, `bench_mcu` |
| Validation | `val_board_1`, `val_board_2`, `val_board_3`, `val_board_4`, `val_board_5`, `val_board_6`, `val_board_7`, `val_board_8`, `val_board_9`, `val_board_10`, `val_board_11`, `val_board_12`, `val_board_14` |

## Build from source

### Linux and macOS

Install the build dependencies for your platform:

- Ubuntu: `sudo apt install build-essential cmake git pkg-config libftdi1-dev libyaml-dev libusb-1.0-0-dev`
- macOS: Install the Xcode command-line tools and Homebrew, then run `brew install cmake pkgconf libftdi libyaml libusb`.

From the repository root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

The build produces `build/bcu` on Linux and `build/bcu_mac` on macOS.

### Windows

Use Visual Studio 2022 with the C++ toolset and Windows SDK for the target architecture. Run these commands from a Visual Studio Developer Command Prompt at the repository root:

```bat
git submodule update --init --recursive
msbuild Board_Control_Utilities.sln /p:Configuration=Release /p:Platform=x64
```

Use `/p:Platform=ARM64` for an ARM64 build. The executable is `<platform>\Release\Board_Control_Utilities.exe`.

## Support

- NXP employees: File a Jira ticket in the `MLK` project, component `TOOLS`.
- Customers: Open a [GitHub issue](https://github.com/nxp-imx/bcu/issues).
