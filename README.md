# CompuScribe (work in progress)

A distraction-free e-ink typewriter built around an Unexpected Maker
**FeatherS3[D] (ESP32-S3 Feather)**, a 5.76" e-paper display and a Bluetooth
keyboard. There is no desktop, no browser and no notifications: you turn it on and type.

This is the main version of the project. The original version, a Raspberry Pi Zero 2 W
running a small Python program, is in [`pi/`](pi/README.md). It is kept working, and
the two are independent: nothing in `pi/` is used by the firmware (only the tests and
the font generator read it for reference).

**Status:** running on hardware. The firmware has the same features as the Pi
version (typing, bold/italic/underline, page scrolling, status panel with battery,
save / rename / open / new / delete) and cloud backup to Dropbox, Google Drive or WebDAV (Ctrl+E;
see [docs/CLOUD_BACKUP.md](docs/CLOUD_BACKUP.md)). Cloud backup is written but not yet
compiled or tried on the board, and has never been run against the real services.

Confirmed on the board: the display (test pattern and the typing app), BLE keyboard
pairing, typing and reconnecting after sleep, the power button (tap to wake, hold
2 s or Ctrl+Esc to power down), and the Wi-Fi clock check at boot. Not yet checked
on the board: saving, reopening, renaming and deleting files, bold/italic/underline,
page scrolling, and the battery percentage and low-battery shutdown. Everything that
does not touch hardware is also checked on a PC against the Python code (see Tests).

## Why a separate device

The Pi version (`pi/`) is Python on Linux. None of that carries over to a microcontroller,
so this is a fresh firmware project that happens to drive the same panel. The goals:

- Hours-to-weeks battery life (deep sleep between sessions)
- Goal: a second or two from a button press to typing (not measured yet)
- Fewer parts (the Feather has its own LiPo charger and fuel gauge)

## Hardware

- Unexpected Maker FeatherS3[D] (16 MB flash, 8 MB PSRAM)
- Good Display GDEH0576T81 panel + DESPI-C02 adapter (DIP switch P3 = 2.2), same as the Pi build
- Keychron B1 Pro keyboard over Bluetooth LE (seen in a BLE scan; USB host with a
  5 V boost converter is the fallback)
- LiPo cell on the Feather's JST connector

Wiring and open questions: [docs/WIRING.md](docs/WIRING.md).

## Firmware plan

- Toolchain: PlatformIO with the Arduino-ESP32 framework on the pioarduino
  platform (`platformio.ini`).
  CircuitPython is not used: the display driver and the BLE/USB keyboard code
  are more practical in C++, and Arduino-ESP32 has NimBLE and USB host support.
- Display driver: port of `pi/src/waveshare_epd/epd5in76.py` (itself a port of Good
  Display's Arduino demo) to C++ on the ESP32 SPI peripheral.
- Rendering: 920x680 1-bit framebuffer (~78 KB) in PSRAM or internal RAM, bitmap
  font instead of PIL/TrueType.
- Input: BLE HID keyboard (NimBLE client, bonded once), with a US layout first.
  USB host HID is the fallback.
- Storage: LittleFS on the 8 MB flash.

Rough order of work:

1. ~~Blink / serial "hello" to confirm the toolchain and board~~ (replaced by the display test)
2. Display driver: init, full refresh, partial refresh (`epd5in76`; works on the board)
3. BLE keyboard client (`ble_keyboard`, `hid_keys`; works with the Keychron B1 Pro,
   including reconnecting after sleep)
4. Text, formatting and drawing (`text_buffer`, `textfmt`, `gfx`, bitmap fonts from
   `tools/gen_font.py`)
5. Editor, saving and loading (`editor`, `doc_store`, `storage_littlefs` on the
   flash), status panel (`ui`) and battery gauge (`battery`)
6. Optional: Wi-Fi time sync, cloud backup (Dropbox, Google Drive, WebDAV; Ctrl+E)

## Keys

Same as the Pi version. Typing, Enter (ends a line and saves), Backspace;
**Up/Left** scroll back a page, **Down/Right** forward (the Pi's arrow keys scroll
pages, they do not move a cursor); **Ctrl+B/I/U** bold, italic, underline;
**Ctrl+S** save (asks for a name the first time), **Ctrl+R** rename, **Ctrl+O** open
(Up/Down choose, Shift = a page, Enter open, Delete then y/n, Esc cancel),
**Ctrl+N** new file, **Ctrl+E** back up saved files to the cloud (Dropbox, Google Drive or WebDAV, see
[docs/CLOUD_BACKUP.md](docs/CLOUD_BACKUP.md)), **Ctrl+T** copy documents to or from a PC over USB (see below), **Ctrl+G** install a firmware update over Wi-Fi (see
[docs/FIRMWARE_UPDATES.md](docs/FIRMWARE_UPDATES.md)), **Ctrl+Esc** power down (save, show a message, deep sleep;
press RESET to start again). Documents are Markdown files in `/documents` on the
board's flash. The board has no battery-backed clock, so it sets the time over
Wi-Fi at boot (see Settings); until then file dates are blank. "Most recent first"
uses `/recent.txt`, not file times.

## Copying files over USB

Press **Ctrl+T** (the open document is saved, typing pauses and the screen says
"USB transfer"), then on the PC, with the board plugged in:

```
pip install pyserial
python3 tools/usb_transfer.py list
python3 tools/usb_transfer.py pull backup/              # every document into a folder
python3 tools/usb_transfer.py get "Chapter 1.md"
python3 tools/usb_transfer.py put notes.md              # upload (CRLF is converted)
python3 tools/usb_transfer.py rm "Chapter 1.md"
```

Press **Esc** on the keyboard (or run `usb_transfer.py done`) to go back to typing.
Only `/documents/*.md` can be reached. It uses the board's existing USB serial port,
so there is nothing to flash differently and no `uploadfs` is needed. If a transfer
replaces or deletes the open document, the editor reloads it. The protocol is described
in `src/usb_transfer.h`. Like the rest of the board code it has not been tried on the
hardware yet; the protocol and the PC tool are tested together on a PC.

## Firmware updates

Press **Ctrl+G** to check for a newer firmware and install it over Wi-Fi, with no USB
cable. It uses the same `wifi_ssid` / `wifi_password` as the clock and cloud backup,
and saves your open document first. It needs at least 30 % battery (or the charger
connected), installs only a higher build number than the one running, and checks the
download before switching to it, so a failed download leaves the current firmware
in place. Your documents are not touched. If a new build keeps failing to start, the
board goes back to the previous one by itself.

The first build with this feature has to be flashed over USB; after that, updates
come from the project's latest GitHub release. Publishing releases, the result
messages and the limits are in [docs/FIRMWARE_UPDATES.md](docs/FIRMWARE_UPDATES.md).

## Settings (Wi-Fi time sync)

Copy `config.example.txt` to `data/config.txt`, fill in your network name, password
and timezone (a POSIX TZ string; examples are in the file), and put it on the board:

```
pio run -e typing -t uploadfs
```

At boot the typing app joins that network for a few seconds (up to ~15), sets the
clock from the internet (NTP), and switches Wi-Fi off before Bluetooth starts. The same
file holds the optional cloud backup settings (see `config.example.txt`). With
the clock set, the file browser shows each file's date and unsaved text is archived
under a date-and-time name. With no config, no network or no internet it just carries
on with the clock unset. `data/config.txt` is git-ignored so the password is not
committed; it is stored as plain text on the board's flash.

**`uploadfs` replaces the whole file system and erases saved documents**, so do it
before you start writing, or copy your documents off first. Files saved before the
clock was set keep no date.

## Tests

`test/run_tests.sh` runs on a PC (needs g++, python3 and Pillow; no ESP32). Where
the Python code from `pi/src/` exists, the C++ is compared against it directly:

- text buffer wrapping, including style markers, over thousands of random keystrokes
- `textfmt` and Markdown conversion on thousands of random strings
- file-name cleaning, the battery gauge arithmetic (including its rounding), and the
  settings-file parser
- which documents the cloud backup uploads (against a fake uploader), and the Dropbox,
  Google Drive and WebDAV request sequences (against a fake server)

The editor (save, rename, open, new, delete, prompts, page scrolling) is checked with
scripted sessions on a real folder, and the HID key decoder (shift, caps lock,
rollover, key repeat) with hand-written cases. `test/render_demo.cpp` draws sample
screens to image files for a visual check. Not covered, because it needs the
hardware: the display driver on the panel, BLE, LittleFS, the I2C gauge, Wi-Fi/NTP and
the real HTTPS requests to Dropbox, Google and WebDAV servers.

## Building

```
pio run -e display_test -t upload   # test pattern, no BLE needed
pio run -e typing -t upload         # BLE keyboard -> text on the panel
```

First flash: hold BOOT, tap RESET, release BOOT, then upload. Watch the serial
monitor (`pio device monitor`): the typing app prints each BLE step, including the
HID characteristics it finds and any report sizes it ignores. Put the keyboard in
pairing mode the first time; after that the bond is remembered.

## Not planned (for now)

Classic Bluetooth keyboards (the S3 is BLE only), and rclone (the board talks to
Dropbox, Google Drive and WebDAV directly instead).

## Credits and license

CompuScribe began as a fork of [ZeroWriter](https://github.com/zerowriter/zerowriter1)
and has since diverged from it. Inspired by the [penkesu computer](https://penkesu.computer/).
The display driver is adapted from Good Display's and Waveshare's example code, and
remains theirs. The rest is released under the [license](LICENSE) in this repo.

Use this at your own risk. A wrong wiring or driver setting can damage a display.
