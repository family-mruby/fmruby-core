# Family mruby Core

Family mruby OS core firmware — a lightweight embedded OS with multi-VM support for the ESP32-S3 and the ESP32-P4.

## About

Family mruby Core is an embedded operating system for ESP32-S3 (default target: N16R8) and ESP32-P4 boards. On the ESP32-S3 desktop board (NARYA v3), graphics (NTSC-J) and audio (APU-emulated I2S) are delegated to a companion ESP32 running [fmruby-graphics-audio](../fmruby-graphics-audio/) over a serial link. An ESP32-P4 board runs both on its own chip.

- **Multi-VM Runtime**: Run mruby (MicroRuby), Lua 5.4, and native C applications concurrently, each with its own isolated heap
- **Graphics System**: Abstracted graphics API routed to the companion MCU
- **Task Management**: FreeRTOS-based multitasking with per-app memory pools
- **Dual-Platform Development**: Build for ESP32 hardware or for Linux as a simulation target

## Features

- **Multi-VM application support**
  - mruby (MicroRuby) with picoruby mrbgems
  - Lua 5.4
  - Native C apps
- **Graphics & Audio**
  - Controlled via an abstracted API. Actual NTSC output and APU-based audio run on the companion ESP32, reached over UART (default, 921600 bps) with an optional SPI transport.
- **Input**
  - USB host keyboard / mouse / gamepad (HID)
  - I2C keyboard driver
- **Storage**
  - SD card and on-chip littleFS filesystems
- **Development**
  - Linux simulation using the SDL2 host shipped with fmruby-graphics-audio

## Build Requirements

- **Docker** — the ESP-IDF toolchain image is pulled on first build. The tag is pinned in the `Rakefile` (`ESP_IDF_VERSION`, currently `v5.5.4`) rather than floating on `:latest`, so that two machines building the same commit get the same toolchain. A local build of the image is also available via [docker/](docker/).
- **Ruby** — the build orchestrator is a `Rakefile`, and two build steps run on the host rather than in the container: the Spinel AOT compiler (see [below](#spinel-aot-compiler)) and the editor's type database, which needs the `rbs` gem. For flashing, install `serialport` as well:
  ```bash
  gem install rbs
  gem install serialport
  ```

## Quick Start

### Preparing the Docker image (optional — built image is fetched from GHCR by default)

```bash
cd docker
./build.sh
```

### Building

The board is selected with `FMRB_HW_TARGET`, on the command line or in
`.env` (this machine's settings, not tracked; `.env.example` shows the form).
The command line wins over `.env`, which wins over the tracked defaults in
`config/build.env`. Switching between boards with different
chips (or different chip revisions) needs `rake clean_all` first.

```bash
# Retro: NARYA v3, ESP32-S3 (the default)
rake build:esp32

# Modern: M5Stack Tab5, ESP32-P4
FMRB_HW_TARGET=TAB5 rake build:esp32

# Modern: NARYA v4 prototype (ESP32-P4-Nano + LT8912B HDMI), ESP32-P4
FMRB_HW_TARGET=NARYAv4 rake build:esp32

# ATOM Display (N8R8) — support suspended, currently does not build
#FMRB_HW_TARGET=ATOM_DISPLAY rake build:esp32

# Use SPI link instead of the default UART (Retro)
CMAKE_OPTS="-DFMRB_LINK_TRANSPORT=SPI" rake build:esp32

# Linux target (simulation — requires fmruby-graphics-audio/sdl2-display)
rake build:linux

# List all available tasks
rake -T
```

Tab5 and NARYA v4 binaries are not interchangeable even though both are
ESP32-P4: they pin different chip revisions (v1.x vs v3.x).

### Spinel AOT compiler

Part of the firmware is Ruby compiled ahead of time to C by [Spinel](https://github.com/kishima/spinel). The compiler runs on the **host** (the IDF container has no Ruby set up for it), so the build needs a working copy of it, whichever engine is selected.

`rake build:*` provisions it automatically on a fresh clone: it clones the commit pinned in `components/fmrb_spinel_rt/SPINEL_PIN` into `vendor/spinel` and builds it. After that the build does not rebuild the binary; it checks that `vendor/spinel/bin/spinel` exists, and neither `rake clean` nor `rake clean_all` touches `vendor/`. Run the setup task explicitly when the pin moves, or as the first step of a clean build:

```bash
rake spinel:setup   # fetch + build the pinned compiler (no-op when up to date)
rake clean_all
rake build:esp32
```

`spinel:setup` compares `vendor/spinel/.built_commit` with the checkout's HEAD and rebuilds only on a mismatch. Set `SPINEL_DIR=/path/to/checkout` to build against your own working copy instead of the pinned one.

### Flashing and running on ESP32

```bash
rake check-port   # detect & cache the serial port once
rake flash        # flash the current build
rake monitor      # open idf.py monitor
```

### Running the Linux simulation

See the repository root [README.md](https://github.com/family-mruby/family-mruby/blob/main/README.md) for a one-shot `docker compose up` integration path.

### Cleaning

```bash
rake clean       # clean picoruby incremental artifacts
rake clean_all   # full clean (forces target reconfigure)
```

Run `rake clean` after editing anything under `lib/` (mrbgems/patches are re-copied on build). The Linux build (`build-linux/`) and the ESP32 build (`build/`) have separate directories, so switching between them needs no clean; switching between ESP32 boards with different chips needs `rake clean_all`.

Neither task touches `vendor/`, so the Spinel compiler survives a full clean — add `rake spinel:setup` in front when you want the host tooling rebuilt as well (see [Spinel AOT compiler](#spinel-aot-compiler)).

## Security Note

The networking features (WiFi / BLE) have **no access control**. They are meant for
development on a trusted local network.

- **Remote desktop (HTTP / WebSocket) and the remote control (`/app/*`, `/fs/*`,
  `/audio/*`, `/sys/*`)** — what they allow depends on the build
  (`doc/remote_guard/plan.md`):
  - **Development build** (`FMRB_DEV_REMOTE_CTL`, the default): unauthenticated.
    Any client on the same network can view the screen, send keyboard / mouse
    input, start and stop apps, and read and write **every file, the WiFi
    password, the API keys and the Asterism private keys included**;
    `/sys/reboot` restarts the board. A development build lets anyone on the
    network copy the board's keys. See `doc/dev_remote_ctl/plan.md` ("the
    development build").
  - **Release build** (`FMRB_RELEASE=1 rake build:esp32`, which passes
    `-DFMRB_DEV_REMOTE_CTL=OFF`): closed until the owner turns on
    **Config > Remote control** on the device (it stays on, across restarts,
    until it is turned off; turning it off closes the open viewer
    connections). A new PC pairs only while the owner has stepped that row to
    **Pair a PC**, which shows a six-digit number; the PC sends it once
    (`ruby tools/fmrb_rd_fs.rb <IP> pair <number>` in the family-mruby tools)
    and receives a token, which every request must carry. Up to four PCs are
    kept (only the SHA-256 of each token, in NVS); Config forgets them all.
    Files are written only under `/home`, `/app` and `/mnt/sd`, and the keys
    and passwords are never read. `/status` stays open. Plain HTTP: the token
    can be seen by anyone who can watch the network traffic.
- **BLE debug service** — starts at boot by default on the Retro board (NARYA v3)
  and NARYA v4 (`ble_auto_start` in the system configuration, the "BLE Auto
  Start" setting); on Tab5 it is off until that setting or the desktop's BLE Setup
  turns it on, and AtomS3R and StickS3 run it only in setup mode. While it runs it has
  no pairing, bonding or encryption (deliberately disabled for Web Bluetooth
  compatibility): any client in radio range can connect, inspect running applications
  and their variables, spawn or kill them, and read and write ordinary files through
  the file service. Except on Tab5, it cannot be stopped without a reboot.
- **WiFi credentials** are stored in plain text on the device (`config/wifi.toml`,
  deployed into the filesystem image).

Use these features only on a network you trust, at your own risk, and never expose
the device directly to the Internet.

## License

See the [LICENSE](LICENSE) file for details.

This project uses third-party open source software. See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) for dependency licenses.

Creative assets bundled with this repository ship under their own licenses (CC0 / CC BY) — see [ASSETS.md](ASSETS.md).

The CA bundle the boards trust for HTTPS, `config/cacrt_fmrb.pem`, is ESP-IDF's full bundle (Mozilla's CA list, MPL-2.0) minus the roots in `config/cacrt_exclude.txt`; rebuild it with `rake certs:bundle`.

### Your apps

Apps you write and run on Family mruby are your own work. They are Ruby (or Lua,
BASIC, MicroPython) scripts that the firmware reads and interprets at run time,
not part of the firmware, so the GPL-3.0 of this repository does not extend to
them. Release them under whatever license you like, or none at all.
