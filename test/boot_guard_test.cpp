#include "boot_guard.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main() {
  // no update pending: nothing happens
  BootState s;
  CHECK(bootCheck(s, 1) == BootAction::Run && s.tries == 0);
  CHECK(!bootConfirm(s, 1));

  // a good update: starts, runs, confirms
  bootMarkPending(s, 2);
  CHECK(bootCheck(s, 2) == BootAction::Run && s.tries == 1);
  CHECK(bootConfirm(s, 2) && s.pendingVersion == 0 && s.tries == 0);
  CHECK(bootCheck(s, 2) == BootAction::Run && s.tries == 0);   // later starts are not counted

  // a crash loop: three starts without a confirm, the fourth rolls back
  s = BootState();
  bootMarkPending(s, 3);
  for (int i = 0; i < BOOT_MAX_TRIES; i++) CHECK(bootCheck(s, 3) == BootAction::Run);
  CHECK(bootCheck(s, 3) == BootAction::RollBack);
  CHECK(s.badVersion == 3 && s.pendingVersion == 0);
  CHECK(bootCheck(s, 2) == BootAction::Run);                    // the old build starts normally

  // confirming on the last try still counts as good
  s = BootState();
  bootMarkPending(s, 4);
  for (int i = 0; i < BOOT_MAX_TRIES; i++) bootCheck(s, 4);
  CHECK(bootConfirm(s, 4));
  CHECK(bootCheck(s, 4) == BootAction::Run);

  // the update never took effect (power failed before the slot switch): old build clears it
  s = BootState();
  bootMarkPending(s, 5);
  CHECK(bootCheck(s, 4) == BootAction::Run && s.pendingVersion == 0 && s.tries == 0);
  CHECK(s.badVersion == 0);

  // an old build must not confirm a newer pending build
  s = BootState();
  bootMarkPending(s, 6);
  CHECK(!bootConfirm(s, 5) && s.pendingVersion == 6);

  // badVersion only ever rises
  s = BootState();
  s.badVersion = 9;
  bootMarkPending(s, 7);
  for (int i = 0; i <= BOOT_MAX_TRIES; i++) bootCheck(s, 7);
  CHECK(s.badVersion == 9);

  if (fails) { printf("boot guard: %d FAILED\n", fails); return 1; }
  printf("boot guard: OK\n");
  return 0;
}
