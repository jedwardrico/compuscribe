// Stores the boot guard's state in NVS and performs the rollback. See boot_guard.h.
#pragma once

// First thing in setup(): counts this start, and if the new build keeps failing
// switches back to the previous firmware and restarts (does not return).
void bootGuardAtStart();
// The running build is healthy: stop counting.
void bootGuardConfirm();
// Called by the updater just before it switches to build newVersion.
void bootGuardMarkPending(int newVersion);
// Highest build that was rolled back (0 = none).
int bootGuardBadVersion();
