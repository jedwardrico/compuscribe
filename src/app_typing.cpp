// CompuScribe ESP32: BLE keyboard -> editor -> e-paper, with saving, formatting and
// the status panel. Untested on hardware. Build with `pio run -e typing`.
#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>

#include <memory>
#include <vector>

#include "battery.h"
#include "ble_keyboard.h"
#include "boot_guard_esp.h"
#include "ota_esp.h"
#include "version.h"
#include "cloud_sync.h"
#include "cloud_http_esp.h"
#include "cloud_providers.h"
#include "config.h"
#include "doc_store.h"
#include "editor.h"
#include "epd5in76.h"
#include "hid_keys.h"
#include "power_button.h"
#include "settings.h"
#include "storage_littlefs.h"
#include "time_sync.h"
#include "ui.h"
#include "usb_transfer.h"

static const char *KEYBOARD_NAME = "Keychron";   // substring of the BLE name
static const int INPUT_STRIP_ROWS = 240;         // bottom rows refreshed while typing
static const uint32_t SETTLE_IDLE_MS = 800;      // typing pause before the input line is re-driven for contrast
static const int FULL_REFRESH_AFTER = 60;        // partial updates before a full refresh
static const int LOW_BATTERY_SHUTDOWN = 5;       // percent: save and power off (when not charging)
static const uint32_t CONFIRM_BUILD_MS = 30000;   // a new build that has run this long without a reset is good
static const uint32_t BATTERY_POLL_MS = 30000;
static const uint32_t WAKE_HOLD_MS = 50;         // after a button wake, the button must stay down this long
static const uint32_t RELEASE_WAIT_MS = 10000;   // max wait for the button to be released before sleeping

static EPD5in76 epd(EPD_CS_PIN, EPD_DC_PIN, EPD_RST_PIN, EPD_BUSY_PIN);
static BleKeyboard ble;
static KeyDecoder decoder;
static LittleFsStorage storage;
static DocStore docs(storage);
static Editor editor(docs, [] { return (uint32_t)millis(); });
static Battery battery;
static PowerButton button;
static Settings settings;
static bool lowBatteryShown = false;
static bool buildConfirmed = false;
static uint32_t lastBatteryPoll = 0;
static uint32_t lastRedrawMs = 0;

static BatteryInfo batteryInfo() {
  BatteryInfo b;
  b.present = battery.present();
  b.percent = battery.percent();
  b.charging = battery.charging();
  return b;
}

static bool buttonDown() { return digitalRead(POWER_BUTTON_PIN) == LOW; }

// Switch the keyboard's supply (low-side N-FET gate). Off is held through deep
// sleep so the gate stays low and the keyboard draws nothing.
static void keyboardPower(bool on) {
  if (KEYBOARD_EN_PIN < 0) return;  // keyboard wired straight to the pack
  gpio_hold_dis((gpio_num_t)KEYBOARD_EN_PIN);
  pinMode(KEYBOARD_EN_PIN, OUTPUT);
  digitalWrite(KEYBOARD_EN_PIN, on ? HIGH : LOW);
  if (!on) gpio_hold_en((gpio_num_t)KEYBOARD_EN_PIN);
}

// Save, show a goodbye message, cut the keyboard's power and go to deep sleep.
// The power button wakes the board again.
static void powerDown(const char *msg) {
  bootGuardConfirm();  // a clean power-down proves the build started fine
  editor.saveNow();
  ui::renderSplash(epd.frame(), msg);
  epd.init();  // leave partial mode: a full-screen refresh clears ghosting for a clean splash
  epd.display();
  delay(3000);
  epd.sleep();
  // The wake is level-triggered: if the button is still held we would wake at once.
  uint32_t t0 = millis();
  while (buttonDown() && millis() - t0 < RELEASE_WAIT_MS) delay(10);
  keyboardPower(false);
  gpio_deep_sleep_hold_en();
  esp_sleep_enable_ext0_wakeup((gpio_num_t)POWER_BUTTON_PIN, 0);  // wake when pulled low
  esp_deep_sleep_start();
}

// After waking from the button, only carry on if it is held for WAKE_HOLD_MS;
// otherwise it was a glitch, so go straight back to sleep.
static void checkWakeHold() {
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT0) return;
  uint32_t t0 = millis();
  while (millis() - t0 < WAKE_HOLD_MS) {
    if (!buttonDown()) {
      esp_sleep_enable_ext0_wakeup((gpio_num_t)POWER_BUTTON_PIN, 0);
      gpio_deep_sleep_hold_en();  // keep the keyboard off (hold survives the wake)
      esp_deep_sleep_start();
    }
    delay(5);
  }
}

static void redraw(Redraw r) {
  if (r == Redraw::None) return;
  uint8_t *frame = epd.frame();
  if (r == Redraw::Input) {
    ui::renderInput(frame, editor, batteryInfo());
    epd.displayBottomStrip(INPUT_STRIP_ROWS);
    return;
  }
  ui::renderDisplay(frame, editor, batteryInfo());
  if (r == Redraw::DisplayFull || epd.partialCount() >= FULL_REFRESH_AFTER) {
    // clear ghosting: full refresh, then back to partial mode
    epd.init();
    epd.display();
    epd.initPartial();
  } else {
    epd.display();
  }
}

// Ctrl+E: copy new and changed documents to the cloud service from config.txt.
// Blocks for the few seconds it takes (typing waits; keys pressed meanwhile are
// queued by BLE and handled afterwards). The result goes to the status corner.
static Redraw runBackup() {
  if (!settings.hasCloud()) {
    Serial.println("Cloud: not set up in /config.txt (see docs/CLOUD_BACKUP.md)");
    editor.showMessage("[Setup?]");
    return Redraw::Display;
  }
  EspHttp http(settings);
  std::unique_ptr<Uploader> uploader = makeUploader(settings, http);
  CloudResult res = cloudBackup(storage, *uploader);
  Serial.printf("Cloud: %s %s\n", res.message.c_str(), res.detail.c_str());
  editor.showMessage(res.message);
  return Redraw::Display;
}

// Write everything to the USB serial port, waiting if its buffer is full.
static void serialWriteAll(const std::string &s) {
  size_t off = 0;
  uint32_t t0 = millis();
  while (off < s.size() && millis() - t0 < 5000) {
    size_t n = Serial.write((const uint8_t *)s.data() + off, s.size() - off);
    if (n) { off += n; t0 = millis(); }
    else delay(1);
  }
}

// Ctrl+T: let a PC list, download, upload and delete documents over the USB cable
// (tools/usb_transfer.py). Typing is paused until Esc on the keyboard, a long press
// of the power button, or BYE from the PC. Nothing is printed to the serial log meanwhile.
static Redraw runTransfer() {
  UsbTransfer xfer(storage, docs);
  ui::renderSplash(epd.frame(), "USB transfer. Esc to finish");
  epd.display();
  while (Serial.available()) Serial.read();
  bool done = false;
  while (!done) {
    ble.loop();
    if (ble.takeDisconnected()) decoder.releaseAll();
    std::vector<KeyEvent> events;
    uint8_t report[8];
    size_t len;
    while (ble.popReport(report, len)) decoder.onReport(report, len, millis(), events);
    decoder.tick(millis(), events);
    for (const KeyEvent &e : events)
      if (e.type == KeyType::Escape && !(e.mods & MOD_CTRL)) done = true;
    if (button.update(buttonDown(), millis()) == ButtonEvent::LongPress) done = true;

    uint8_t buf[256];
    std::string out;
    int avail;
    while ((avail = Serial.available()) > 0) {
      size_t n = Serial.readBytes(buf, avail < (int)sizeof buf ? avail : sizeof buf);
      xfer.feed(buf, n, out);
      if (xfer.finished()) break;
    }
    if (!out.empty()) serialWriteAll(out);
    if (xfer.finished()) done = true;
    delay(1);
  }
  if (xfer.changed()) editor.reloadAfterTransfer();
  editor.showMessage(xfer.changed() ? "[Transferred]" : "[USB done]");
  return Redraw::DisplayFull;  // the splash picture is on the panel
}

// Ctrl+G: look for a newer firmware release and install it. The open document is
// already saved. On success the board restarts into the new firmware (a few
// seconds of black-and-white splash first); otherwise the reason shows in the corner.
static Redraw runUpdate() {
  EspHttp http(settings);
  // A connected BLE keyboard shares the radio and starves a 1.5 MB Wi-Fi download, so
  // stop BLE for the update and bring it back afterwards.
  ble.end();
  auto progress = [](const std::string &msg) {
    Serial.printf("Update: %s\n", msg.c_str());
    editor.showMessage(msg);
    redraw(Redraw::Display);
  };
  UpdateResult res = checkAndInstallUpdate(http, settings, battery.present(), battery.percent(), battery.charging(), progress);
  Serial.printf("Update: %s %s\n", res.message.c_str(), res.detail.c_str());
  if (!res.installed) ble.begin(KEYBOARD_NAME);
  if (res.installed) {
    char msg[48];
    snprintf(msg, sizeof msg, "Updated to build %d. Restarting", res.newVersion);
    ui::renderSplash(epd.frame(), msg);
    epd.display();
    delay(2000);
    epd.sleep();
    ESP.restart();
  }
  editor.showMessage(res.message);
  return Redraw::Display;
}

static Redraw maxRedraw(Redraw a, Redraw b) { return (int)a >= (int)b ? a : b; }

// Warn once when the battery runs low; power off before it runs out.
static Redraw checkBattery() {
  if (!battery.present() || battery.charging()) {
    lowBatteryShown = false;
    return Redraw::None;
  }
  int pct = battery.percent();
  if (pct <= LOW_BATTERY_SHUTDOWN) {
    powerDown("Battery low. Powered down");
  } else if (pct <= ui::LOW_BATTERY_WARN && !lowBatteryShown) {
    lowBatteryShown = true;
    return Redraw::Display;  // redraw so "LOW" appears
  } else if (pct > ui::LOW_BATTERY_WARN) {
    lowBatteryShown = false;
  }
  return Redraw::None;
}

void setup() {
  Serial.begin(115200);
  Serial.printf("CompuScribe ESP32 typing app, build %d\n", FIRMWARE_VERSION);
  bootGuardAtStart();  // may roll back to the previous firmware and restart

  pinMode(POWER_BUTTON_PIN, INPUT);  // external 10 k pull-up to 3V3
  checkWakeHold();
  gpio_deep_sleep_hold_dis();  // release the holds set before sleeping
  keyboardPower(true);

  epd.timing = true;
  if (!epd.begin()) {
    Serial.println("Could not allocate frame buffers");
    while (true) delay(1000);
  }
  if (!storage.begin()) Serial.println("Could not start the file system: nothing will be saved");

  // Timezone, and the clock over Wi-Fi if it is not set yet. The clock survives
  // deep sleep, so after a button wake this returns at once; the Wi-Fi join (up
  // to ~15 s) only happens on a cold boot. Wi-Fi must be off before BLE starts:
  // they share the radio.
  std::string cfg;
  if (storage.readFile("/config.txt", cfg)) settings = parseSettings(cfg);
  else Serial.println("No /config.txt: clock will not be set (see config.example.txt)");
  syncTime(settings);

  // Start looking for the keyboard now so the scan overlaps the display refresh below.
  ble.begin(KEYBOARD_NAME);
  ble.loop();

  epd.init();
  battery.begin();
  docs.setClock([] { return time(nullptr); });
  editor.begin();
  Serial.printf("Restored %d lines, document '%s', battery %s %d%%\n", (int)editor.text().lines().size(),
                editor.docName().c_str(), battery.present() ? "ok" : "not found", battery.percent());

  // Woken (or reset) with a nearly flat battery: show the message and sleep again.
  if (battery.present() && !battery.charging() && battery.percent() <= LOW_BATTERY_SHUTDOWN)
    powerDown("Battery low. Powered down");

  // One full refresh both clears whatever the panel still shows (the goodbye
  // screen) and draws the document, then switch to partial updates for typing.
  ui::renderDisplay(epd.frame(), editor, batteryInfo());
  epd.display();
  epd.initPartial();

  // If the wake press is still down, wait for release so it is not read as a long press.
  uint32_t t0 = millis();
  while (buttonDown() && millis() - t0 < 5000) delay(10);
  button.update(false, millis());
}

void loop() {
  ble.loop();
  if (ble.takeDisconnected()) decoder.releaseAll();

  std::vector<KeyEvent> events;
  uint8_t report[8];
  size_t len;
  while (ble.popReport(report, len)) {
    if (!decoder.onReport(report, len, millis(), events)) Serial.printf("bad report len %u\n", (unsigned)len);
  }
  decoder.tick(millis(), events);

  // Handle everything that arrived (e.g. while the last refresh was running),
  // then redraw once with the strongest redraw any key asked for.
  Redraw r = Redraw::None;
  for (const KeyEvent &e : events) r = maxRedraw(r, editor.onKey(e));
  r = maxRedraw(r, editor.tick());

  if (editor.powerDownRequested()) powerDown("CompuScribe Powered down");
  if (button.update(buttonDown(), millis()) == ButtonEvent::LongPress) powerDown("CompuScribe Powered down");

  if (millis() - lastBatteryPoll > BATTERY_POLL_MS) {
    lastBatteryPoll = millis();
    bool wasCharging = battery.charging();
    battery.poll();
    r = maxRedraw(r, checkBattery());
    if (battery.charging() != wasCharging) r = maxRedraw(r, Redraw::Display);  // plugged/unplugged: update the panel
  }

  if (!buildConfirmed && millis() > CONFIRM_BUILD_MS) {
    buildConfirmed = true;
    bootGuardConfirm();
  }

  redraw(r);
  if (r != Redraw::None) lastRedrawMs = millis();
  else if (epd.settlePending() && millis() - lastRedrawMs > SETTLE_IDLE_MS) epd.settle();
  if (editor.takeUpdateRequest()) redraw(runUpdate());
  if (editor.takeTransferRequest()) redraw(runTransfer());
  if (editor.takeBackupRequest()) redraw(runBackup());  // "[Syncing]" is already on screen
  delay(1);
}
