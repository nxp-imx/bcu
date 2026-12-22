# bcu (Board Control Utilities)

[![Build status](https://github.com/nxp-imx/bcu/actions/workflows/main.yml/badge.svg?branch=master)](https://github.com/nxp-imx/bcu/actions/workflows/main.yml/badge.svg?branch=master)
![GitHub](https://img.shields.io/github/license/nxp-imx/bcu.svg)
[![Coverity Scan Build Status](https://scan.coverity.com/projects/18825/badge.svg)](https://scan.coverity.com/projects/nxpmicro-bcu)

[![Get it from the Snap Store](https://snapcraft.io/static/images/badges/en/snap-store-white.svg)](https://snapcraft.io/bcu-nxp)
  - Install
    - $ sudo snap install --devmode bcu-nxp; sudo snap alias bcu-nxp bcu
  - Upgrade
    - $ sudo snap refresh bcu-nxp --devmode

_______________________________________________________________________________________________________
## **For more details about BCU, please check the BCU release note(BCU.pdf) in the latest release page.**
_______________________________________________________________________________________________________

# **Running environment**

 - Windows 10/11, 64bit
    - Need install FTDI Driver for Windows.
    - On ARM64, download `bcu_windows_arm64.exe` from GitHub Releases and install the ARM64 [FTDI D2XX driver](https://ftdichip.com/drivers/d2xx-drivers/), which provides `ftd2xx.dll`.
    - Early Windows version(below 1.2.0) need install vs2017 redistribute package

 - Linux with snapd and support for the `core24` base (Ubuntu 24.04 runtime)
    - On Ubuntu with AppArmor, `sudo snap install --devmode bcu-nxp` installs the FTDI USB rule automatically. Run `bcu-nxp`; no alias or `snap connect` step is needed in devmode. Existing devmode installations get the rule on refresh.
    - `--devmode` relaxes the Snap sandbox. A strict install (`sudo snap install bcu-nxp`) does not install host rules. For USB use in strict mode, connect `sudo snap connect bcu-nxp:raw-usb` if it is not already connected. Use `sudo snap run bcu-nxp` or have an administrator provision the [FTDI udev rule](snap/local/udev/70-bcu-nxp-ftdi.rules) for non-root access.
    - The rule grants access to the active local seat and to members of `dialout`. For SSH or headless use on Ubuntu, if `id -nG` does not list `dialout`, run `sudo usermod -aG dialout "$USER"` once, then log out and back in. No `sudo` is needed to run BCU after that. If an already plugged-in FTDI device still does not get the new permissions, reconnect it.

 - Ubuntu with a native binary from GitHub Releases
    - On x86-64, download `bcu` for Ubuntu 18.04 or later. On ARM64, download `bcu_ubuntu_arm64` for Ubuntu 20.04 or later.
    - Install the runtime libraries with `sudo apt-get install libftdi1-2 libyaml-0-2 libusb-1.0-0` and make the downloaded binary executable with `chmod +x`.
    - For non-root USB access, install the [FTDI udev rule](snap/local/udev/70-bcu-nxp-ftdi.rules) in `/etc/udev/rules.d/`, reload the rules, and reconnect the FTDI device.

 - Mac OS 11.x Big Sur or above, x64
    - Need install Homebrew first
      - $ /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
    - Then install other libs by Homebrew
      - $ brew install libftdi libyaml
 - Mac OS 11.x Big Sur or above, arm64
    - Apple Silicon can run x64 binary, but all libs should be installed to the path which is same as x64.
      - $ arch -x86_64 $SHELL
      - $ /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
    - Install other libs by Homebrew to default path(/usr/local/Cellar)
      - $ brew install libftdi libyaml

## Selecting a board

Use `bcu lsftdi` to find FTDI location IDs without probing for a board model.
`bcu lsftdi -auto` also tries to identify boards from EEPROM. Devices with
no matching identity or a failed EEPROM probe are still listed by location
ID, without guessing their model. A successful FTDI enumeration returns
success even if no device is found or identified.

Listing commands and `bcu version` do not require or create a user
configuration file.

For a known board without an identity EEPROM (such as `imx8mpevk`), specify
`-board=BOARD_MODEL -id=LOCATION_ID` when running a board command. You can
also use `-auto -board=BOARD_MODEL` if exactly one connected device can be
identified as that model. BCU does not fall back to another device if
selection fails.

# **Board support**

## i.MX8MP-EVK

- imx8mpevk
- imx8mpevkpwra0
- imx8mpevkpwra1
- imx8mpddr3l
- imx8mpddr4

## i.MX8DXL-EVK

- imx8dxlevk
- imx8dxl_ddr3_evk
- imx8dxl_obx

## i.MX8ULP-EVK

- imx8ulpevk
- imx8ulpevk9
- imx8ulpwatchval
- imx8ulpwatchuwb

## i.MX93

- imx93evk11/imx93evk11b1
- imx93qsb
- imx93evk14

## i.MX91

- imx91evk11
- imx91qsb

## i.MX95

- imx95evk19
- imx95evk15

## i.MX943

- imx943evk19a0/imx943evk19b1

## Measuring power sampling throughput

To capture all samples without the live terminal redraw:

```sh
bcu monitor -board=BOARD_MODEL -nodisplay -dump=capture.csv
```

The progress line reports accepted samples per second. For a steady-state
comparison of two builds, use the same board, rails, ranges, and capture
options; compare the sample counts over the same time span in both CSVs
(the first column is in milliseconds). `-hz=10` limits the live display to
about 10 updates per second; it does not limit the sampling rate.

In the interactive monitor, press `5` to open the reset menu, then type the
boot-mode number and press Enter. Pressing Enter on an empty line selects
the physical boot switches; an invalid selection cancels the reset.

## Server requests

`bcu server` accepts the fixed TCP requests `data request` and `quit` on
port 65432. Existing clients can send each request without a delimiter;
CR, LF and NUL separators are also accepted. A data reply keeps the
`timestamp;rail:value;` format and averages samples since the connection
opened or the preceding data request. TCP can split a reply across reads.
With `-dump=FILE`, reconnecting to the same server process appends samples
to the same capture. No samples are collected while no client is connected.
Run the server only on a trusted network.

On Windows, the server reserves its port exclusively. Close the client
connection promptly after `quit`; a lingering connection can delay rebinding
the port on restart.

_______________________________________________________________________________________________________

## To get support:

 - From NXP internal issue: Create Jira ticket in MLK project, component TOOLS
 - From Customers: Create new Issue in this repo https://github.com/nxp-imx/bcu


_______________________________________________________________________________________________________
