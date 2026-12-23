// Waveshare 4.2" e-Paper, version 1 (400x300, UC8176/IL0398-class controller) driver
// for the ESP32, with the fast partial-refresh waveform from the Zerowriter project
// (https://github.com/zerowriter/zerowriter1), which in turn uses Ben Krasnow's LUT
// (https://benkrasnow.blogspot.com/2017/10/fast-partial-refresh-on-42-e-paper.html).
//
// Same public interface as EPD5in76 in the 920x680 firmware, so the application code
// does not change.
//
// WARNING: like Zerowriter, this drives the panel outside Waveshare's recommended
// specs. It only works on the V1 4.2" panel, not the Rev2.2 / "V2" one (different
// controller; the LUT registers are not the same).
//
// Frame format: 1 bit per pixel, MSB first, 1 = white, row 0 at the top,
// ROW_BYTES (50) bytes per row. Draw into frame() and call display().
//
// How the two modes work (this is what Zerowriter does):
//   Full mode  (init):        the stock slow, flashing LUT. Clears ghosting.
//   Fast mode  (initPartial): a one-phase LUT. Every update sends "old image = all
//                             white" plus the new image, so the controller never
//                             tries a black-to-white transition. Nothing depends on
//                             the previous frame, so there is no history to ghost.
//                             Every update redraws the whole 15 KB frame.
// BUSY is active low (0 = busy). Always call sleep() when finished.
//
// Not thread-safe: call it from one task only.
#pragma once

#include <Arduino.h>
#include <SPI.h>

class EPD4in2 {
 public:
  static constexpr uint16_t WIDTH = 400;
  static constexpr uint16_t HEIGHT = 300;
  static constexpr size_t ROW_BYTES = WIDTH / 8;
  static constexpr size_t FRAME_BYTES = ROW_BYTES * HEIGHT;

  EPD4in2(int8_t cs, int8_t dc, int8_t rst, int8_t busy, SPIClass &spi = SPI);
  ~EPD4in2();

  // Allocate the frame buffer and set up the pins. Returns false if memory could not be allocated.
  bool begin();

  // Mode inits. init() = slow full-refresh LUT, initPartial() = fast LUT.
  // Switching between them while the panel is awake only swaps the LUT (no reset).
  void init();
  void initPartial();

  // Drawing buffer (FRAME_BYTES long). Fill with 0xFF for a white screen.
  uint8_t *frame() { return frame_; }
  void setPixel(int x, int y, bool black);

  // Show frame() using whichever mode was last initialised. Waits for the previous
  // refresh to finish, sends the frame and starts the refresh WITHOUT waiting for it
  // (fast mode), so the next frame can be prepared while the panel updates. In full
  // mode it waits until the flashing sequence is done.
  void display();
  // The 4.2" controller needs the whole frame every time, so these are display().
  void displayBottomStrip(int rows, int repeat = 1) { (void)rows; (void)repeat; display(); }
  // Nothing to settle: updates do not depend on the previous frame.
  bool settlePending() const { return false; }
  void settle() {}
  void clear();   // fill white, using the current mode
  void sleep();   // power off + deep sleep; call init()/initPartial() to wake

  // Orientation fix-ups (both = rotated 180 degrees).
  bool flipX = false;
  bool flipY = false;

  uint32_t spiSpeedHz = 10000000;
  uint32_t busyTimeoutMs = 30000;
  bool timing = false;  // print per-update timings to Serial
  uint16_t partialCount() const { return partialCount_; }

 private:
  void reset();
  void sendCommand(uint8_t cmd);
  void sendData(uint8_t data);
  void sendLut(uint8_t cmd, const uint8_t *lut, size_t n);
  void readBusy();
  void wake();
  void setLut(bool fast);
  void sendFrame(uint8_t cmd, bool white);

  SPIClass &spi_;
  int8_t cs_, dc_, rst_, busy_;
  uint8_t *frame_ = nullptr;
  bool awake_ = false;     // hardware init done and not in deep sleep
  bool partial_ = false;   // fast LUT loaded
  uint16_t partialCount_ = 0;
};
