#include "boot_guard_esp.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_ota_ops.h>

#include "boot_guard.h"
#include "version.h"

static BootState load() {
  Preferences p;
  BootState s;
  if (p.begin("ota", true)) {
    s.pendingVersion = p.getInt("pend", 0);
    s.tries = p.getInt("tries", 0);
    s.badVersion = p.getInt("bad", 0);
    p.end();
  }
  return s;
}

static void save(const BootState &s) {
  Preferences p;
  if (!p.begin("ota", false)) return;
  p.putInt("pend", s.pendingVersion);
  p.putInt("tries", s.tries);
  p.putInt("bad", s.badVersion);
  p.end();
}

void bootGuardAtStart() {
  BootState s = load();
  BootAction a = bootCheck(s, FIRMWARE_VERSION);
  save(s);
  if (a == BootAction::Run) {
    if (s.pendingVersion) Serial.printf("Boot guard: new build %d on trial, start %d of %d\n", s.pendingVersion, s.tries, BOOT_MAX_TRIES);
    return;
  }
  // The other slot holds the build that installed this one. esp_ota_set_boot_partition
  // refuses an image that does not validate, in which case we just keep running.
  const esp_partition_t *prev = esp_ota_get_next_update_partition(nullptr);
  if (prev && esp_ota_set_boot_partition(prev) == ESP_OK) {
    Serial.printf("Boot guard: build %d failed to start, rolling back\n", FIRMWARE_VERSION);
    delay(100);
    ESP.restart();
  }
  Serial.println("Boot guard: build failed to start, but the previous firmware is not usable; staying");
}

void bootGuardConfirm() {
  BootState s = load();
  if (bootConfirm(s, FIRMWARE_VERSION)) {
    save(s);
    Serial.printf("Boot guard: build %d confirmed\n", FIRMWARE_VERSION);
  }
}

void bootGuardMarkPending(int newVersion) {
  BootState s = load();
  bootMarkPending(s, newVersion);
  save(s);
}

int bootGuardBadVersion() { return load().badVersion; }
