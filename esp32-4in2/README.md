# CompuScribe for the Waveshare 4.2" V1 e-paper panel (400x300)

A copy of the ESP32 firmware in [`../src`](../src) adapted to the **Waveshare 4.2"
e-Paper, version 1** (400x300, UC8176-class controller), the panel the
[Zerowriter](https://github.com/zerowriter/zerowriter1) project uses. The 5.76"
firmware in the repository root is untouched and the two are independent.

**Status: not run on hardware.** The host tests pass and the screens were rendered
and checked on a PC, and the driver's command stream was checked against Zerowriter's.
The firmware itself has not been built with PlatformIO or tried on a panel.

## Why this exists

Zerowriter has no ghosting and low latency because it loads its own fast waveform
(LUT) into the panel (Ben Krasnow's fast-partial LUT) and always sends "old image =
all white" with the new frame, so no update depends on the previous one. The 5.76"
panel's SSD2677 controller has no LUT registers (the waveform is in OTP), so that
cannot be done there. The 4.2" V1 controller does have them.

## Panel: V1 only

Check the back of the panel. **A "Rev2.2" or "V2" sticker means the wrong panel**: it
has a different controller and this LUT will not work (Zerowriter has a separate
branch for it). Buy a V1.

## Wiring

Same pins as the 5.76" build (see [`../docs/WIRING.md`](../docs/WIRING.md) and
`src/config.h`): CS = GPIO1, DC = GPIO7, RST = GPIO10, BUSY = GPIO11, SCK = GPIO36,
MOSI (DIN) = GPIO35, 3.3 V and GND. The panel must be in 4-wire SPI mode.

## What differs from the 5.76" firmware

- `src/epd4in2.{h,cpp}` replaces `epd5in76.*`, with the same interface. Two modes:
  `init()` loads the stock slow LUT (flashes; clears the screen), `initPartial()` loads
  the fast LUT used while typing. Every update sends the whole 15 KB frame.
  `display()` does not wait for the refresh to finish; it waits for the previous one
  first, so the next frame can be drawn while the panel updates.
- Screen size is 400x300 (`gfx.h`). Fonts are Courier Prime at 14, 18 and 22 px
  (`tools/gen_font.py`).
- **10 text lines of 34 columns** (was 14 of 52), then the input line.
- The status panel is two rows in the small font: session time, words and characters;
  then `Pg 1/1` bottom left, the file name centred, and the battery bottom right. There
  is no page progress bar.
- The file list shows name (cut at 17 characters), date and words; the highlighted file's total writing time is in the status panel, in place of the character count.
- The Christmas splash is scaled to fit. The USB-drive message wraps onto two lines.
- A slow full refresh now happens every 150 fast updates (`FULL_REFRESH_AFTER` in
  `src/app_typing.cpp`), not every 60. The fast waveform is one-sided, so a periodic
  full refresh is still worth having; tune it by eye.
- `settle()` and the temperature sensor are gone: they were workarounds for the
  SSD2677's partial waveform.

## Things to check first on the board

1. `pio run -e display_test -t upload`: pattern, then five boxes with fast updates.
   If the picture is upside down or mirrored, set `epd.flipX` / `epd.flipY` in `main.cpp`
   (and in `app_typing.cpp`).
2. `pio run -e typing -t upload` and look at the timings on the serial monitor.
3. Latency knobs in `epd4in2.cpp` (all Zerowriter's values): PLL `0x3C` (100 Hz) and the
   LUT phase counts (`0x0E` = 14 frames).

**This drives the panel outside Waveshare's recommended specs**, as Zerowriter does and
warns. Use at your own risk.

## Tests

`sh test/run_tests.sh` (host only; needs g++ and python3). The Python reference
files still read `../pi/src` for the wrapping and formatting logic.
`test/render_demo.cpp` writes the screens to PBM files for a visual check.
Regenerate the fonts with `python3 tools/gen_font.py`.
