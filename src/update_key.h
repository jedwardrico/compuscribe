// Public key that firmware updates must be signed with (ECDSA P-256, PEM).
// Empty until you run `python3 tools/make_release.py keygen`, which writes this file;
// with no key the updater (Ctrl+G) refuses every update. Commit the public key;
// never commit keys/update_private.pem.
#pragma once

static const char UPDATE_PUBLIC_KEY_PEM[] = "";
