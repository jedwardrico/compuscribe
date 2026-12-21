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

## Signing

Every release is signed with an ECDSA P-256 key that only you hold. The firmware has
the matching public key built in (`src/update_key.h`) and refuses any manifest whose
signature does not verify. The signature covers the build number, size and SHA-256 of
`firmware.bin`, so a release cannot be altered, swapped for another image or replayed
as a different build. Someone who gets into your GitHub account can publish a release,
but the board will not install it without your private key.

One-time setup:

1. `python3 tools/make_release.py keygen` makes `keys/update_private.pem` (git-ignored)
   and writes the public key to `src/update_key.h`. **Back up the private key and keep
   it off GitHub.** If you lose it, boards already in use can only be updated over USB;
   if it leaks, anyone can sign updates for them.
2. Commit `src/update_key.h` and flash a build that contains it over USB, once.

Until a key is built in, Ctrl+G shows `[No signing key]` and installs nothing.

## Automatic rollback

A new build starts "on trial". Each start without proof of health is counted; the
build is confirmed after it has run 30 seconds, or when it powers down cleanly. If it
starts three times without being confirmed (a crash loop), the next start switches
back to the previous firmware, restarts, and remembers that build number as bad:
Ctrl+G shows `[Update skipped]` for it (and anything older) until you publish a
higher build.

## Publishing a release

1. Set `FIRMWARE_VERSION` in `src/version.h` to the next number and commit.
2. `python3 tools/make_release.py release <number> <owner>/<repo>` builds, signs and
   writes `release/firmware.bin` and `release/manifest.txt`.
3. `gh release create v<number> release/firmware.bin release/manifest.txt`

## Automatic releases (GitHub Actions)

`.github/workflows/release.yml` runs on every push to `main` that changes the
firmware (`src/`, `platformio.ini`). It runs the tests, builds, signs and publishes a
release whose build number is the latest release's number + 1 (so you don't edit
`src/version.h` for releases). You can also start it by hand from the Actions tab.

One-time setup:

1. Do the key setup above and push `src/update_key.h`.
2. Store the private key as a repository secret:
   `gh secret set UPDATE_SIGNING_KEY < keys/update_private.pem`

Until both exist the workflow only runs the tests and makes no release.

This puts the private key on GitHub, so what protects it is your GitHub account and
who can push to `main`: anyone who can change the workflow or push to `main` can sign
a release. Keep two-factor on, and consider requiring a pull request to change
`main`. (The secret is not exposed to pull requests from forks.)

## Limits (read these)

- **Signing is in the app, not in the chip.** The firmware checks the signature, but
  ESP32 Secure Boot (which makes the chip refuse unsigned code even over USB) is not
  enabled; it burns one-time eFuses and can brick a board, so it is a separate decision.
  Anyone with USB access can still flash anything.
- **Rollback only catches builds that start and then crash or reset.** A build that
  runs but is broken (wrong screen, no keyboard) or hangs without resetting is not
  detected. A crash before `setup()` starts (very early) also is not counted. The
  recovery is a USB flash: the chip's ROM bootloader always works.
- **The first update needs a USB flash** of a build that contains this feature.
  Rollback protects updates installed *by* a build that has it, so the first
  OTA-installed build is the first one under protection.
- Untested on hardware, like the rest of the Wi-Fi code.
