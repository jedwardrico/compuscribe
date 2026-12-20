// Public key that firmware updates must be signed with (ECDSA P-256, PEM).
// Empty until you run `python3 tools/make_release.py keygen`, which writes this file;
// with no key the updater (Ctrl+G) refuses every update. Commit the public key;
// never commit keys/update_private.pem.
#pragma once

static const char UPDATE_PUBLIC_KEY_PEM[] =
    "-----BEGIN PUBLIC KEY-----\n"
    "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAELNgmccm+LA8Om0RSuQp+iyJhL38r\n"
    "yn8zY2OFK2FclPQ1eFq0Jy8ma7loP5hNkYOyb6hy9CMS6Oyy+3bFbcf8cQ==\n"
    "-----END PUBLIC KEY-----\n";
