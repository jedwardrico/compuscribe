# Firmware updates over Wi-Fi

Press **Ctrl+G** to check for a newer firmware and install it, with no USB cable.
The open document is saved first. Wi-Fi comes from `/config.txt` (the same
`wifi_ssid` / `wifi_password` used for the clock and cloud backup).

The corner shows the result: `[Up to date]`, `[Charge first]` (battery under 30 %
and not charging), `[No Wi-Fi]`, `[No update info]`, `[Update refused]` or
`[Update failed]` (the reason is on the serial log). When an update installs, the
screen says so and the board restarts into the new build.

## How it works

- The board downloads `manifest.txt` from the project's latest GitHub release
  (override with `update_url=` in `/config.txt`). It lists the build number, the
  address of `firmware.bin`, its SHA-256 and its size.
- It installs only when the build number is higher than its own (`src/version.h`),
  so it never downgrades, and only from an `https://` address (checked against the
  root certificates built into the firmware).
- `firmware.bin` is written to the idle one of the two app slots in the 16 MB
  partition table. The SHA-256 and the image are checked **before** the boot slot is
  switched, so a failed or interrupted download leaves the current firmware running.
- Your documents and `/config.txt` live in a separate LittleFS partition and are not
  touched. (`uploadfs` over USB is what erases them; an OTA update does not.)

## Publishing a release

1. Set `FIRMWARE_VERSION` in `src/version.h` to the next number and commit.
2. `python3 tools/make_release.py <number> <owner>/<repo>` builds and writes
   `release/firmware.bin` and `release/manifest.txt`.
3. `gh release create v<number> release/firmware.bin release/manifest.txt`

## Limits (read these)

- **Not signed.** The checksum and HTTPS protect against corruption and against
  someone tampering in transit, but not against a compromised GitHub account or
  repository: whoever can publish a release can run code on the board. Signed images
  (secure boot / signed OTA) are not set up.
- **No automatic rollback.** If a new build is valid but crashes on start, the board
  does not switch back by itself (the Arduino-ESP32 bootloader is built without
  rollback). Recover by flashing over USB: the chip's ROM bootloader always works.
  First update only to builds you have run on a board.
- **The first update needs a USB flash** of a build that contains this feature.
- Untested on hardware, like the rest of the Wi-Fi code.
