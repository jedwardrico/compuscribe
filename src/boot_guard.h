// Automatic rollback of a bad firmware update, without bootloader support (the
// Arduino-ESP32 bootloader is built without app rollback).
//
// The build that installs an update calls markPending(newVersion) just before it
// switches the boot slot. Each start of the new build counts a try; once it has run
// healthily for a while (or been powered down cleanly) it calls confirm(). If it
// has started BOOT_MAX_TRIES times without confirming (crash loop), the next start
// switches back to the previous slot and remembers the build as bad.
// Pure logic so it can be tested on a PC; storage is in boot_guard_esp.cpp.
#pragma once

static const int BOOT_MAX_TRIES = 3;

struct BootState {
  int pendingVersion = 0;  // build being tried, 0 = none
  int tries = 0;           // starts of that build without a confirm
  int badVersion = 0;      // highest build that was rolled back
};

enum class BootAction { Run, RollBack };

inline void bootMarkPending(BootState &s, int newVersion) {
  s.pendingVersion = newVersion;
  s.tries = 0;
}

// Call first thing at start. RollBack: switch to the previous slot and restart.
inline BootAction bootCheck(BootState &s, int runningVersion) {
  if (s.pendingVersion == 0) return BootAction::Run;
  if (s.pendingVersion != runningVersion) {  // the update never took effect
    s.pendingVersion = 0;
    s.tries = 0;
    return BootAction::Run;
  }
  if (s.tries >= BOOT_MAX_TRIES) {
    if (s.pendingVersion > s.badVersion) s.badVersion = s.pendingVersion;
    s.pendingVersion = 0;
    s.tries = 0;
    return BootAction::RollBack;
  }
  s.tries++;
  return BootAction::Run;
}

// Call once the build has proved itself. Returns true if the state changed.
inline bool bootConfirm(BootState &s, int runningVersion) {
  if (s.pendingVersion == 0 || s.pendingVersion != runningVersion) return false;
  s.pendingVersion = 0;
  s.tries = 0;
  return true;
}
