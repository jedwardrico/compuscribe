#!/usr/bin/env python3
"""Make signing keys and signed firmware releases (needs the openssl command).

One-time setup:
    python3 tools/make_release.py keygen
  makes keys/update_private.pem (keep it secret and backed up; it is git-ignored) and
  writes the matching public key into src/update_key.h. Commit that header, then
  flash a build that contains it over USB: boards only trust updates signed by the
  key they were flashed with.

For each release:
    python3 tools/make_release.py release 2 jedwardrico/compuscribe
  First set FIRMWARE_VERSION in src/version.h to the same number and commit. It
  builds the typing app and writes into release/:
    firmware.bin   the image the board downloads
    manifest.txt   version, url, sha256, size and the signature
  then upload both:
    gh release create v2 release/firmware.bin release/manifest.txt --title "Build 2"

The board reads .../releases/latest/download/manifest.txt, so the newest release is
the one it installs. (Add `--image path/to/firmware.bin` to sign an existing image
instead of building one; version.h is then not checked.)

The GitHub workflow (.github/workflows/release.yml) does all of this on every push
to main; see docs/FIRMWARE_UPDATES.md.
"""
import hashlib
import os
import re
import subprocess
import sys
import tempfile

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PRIVATE = os.path.join(root, "keys", "update_private.pem")
HEADER = os.path.join(root, "src", "update_key.h")

HEADER_TEMPLATE = """// Public key that firmware updates must be signed with (ECDSA P-256, PEM).
// Empty until you run `python3 tools/make_release.py keygen`, which writes this file;
// with no key the updater (Ctrl+G) refuses every update. Commit the public key;
// never commit keys/update_private.pem.
#pragma once

static const char UPDATE_PUBLIC_KEY_PEM[] =
%s;
"""


def openssl(*args, data=None):
    try:
        return subprocess.run(["openssl", *args], input=data, check=True, capture_output=True).stdout
    except FileNotFoundError:
        sys.exit("openssl is not installed")
    except subprocess.CalledProcessError as e:
        sys.exit("openssl failed: " + e.stderr.decode(errors="replace"))


def public_pem():
    return openssl("ec", "-in", PRIVATE, "-pubout").decode()


def header_text(pem):
    lines = "\n".join('    "%s\\n"' % l for l in pem.strip().splitlines())
    return HEADER_TEMPLATE % lines


def keygen():
    if os.path.exists(PRIVATE):
        sys.exit("%s already exists. Replacing it would make boards already in use refuse "
                 "every new release; delete it yourself if that is what you want." % PRIVATE)
    os.makedirs(os.path.dirname(PRIVATE), exist_ok=True)
    key = openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout")
    fd = os.open(PRIVATE, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "wb") as f:
        f.write(key)
    with open(HEADER, "w") as f:
        f.write(header_text(public_pem()))
    print("wrote %s (keep it secret and back it up)" % PRIVATE)
    print("wrote %s: commit it, then flash a build with it over USB" % HEADER)


def sign(message):
    if not os.path.exists(PRIVATE):
        sys.exit("no signing key: run `python3 tools/make_release.py keygen` first")
    # the header in the firmware must hold this key's public half
    with open(HEADER) as f:
        if f.read() != header_text(public_pem()):
            sys.exit("src/update_key.h does not match %s: boards built from it would reject this release" % PRIVATE)
    with tempfile.NamedTemporaryFile() as m:
        m.write(message)
        m.flush()
        der = openssl("dgst", "-sha256", "-sign", PRIVATE, m.name)  # ASN.1 DER ECDSA signature
    return der.hex()


def release(version, repo, image):
    with open(os.path.join(root, "src", "version.h")) as f:
        m = re.search(r"#define\s+FIRMWARE_VERSION\s+(\d+)", f.read())
    # With --image the build number was set some other way (the GitHub workflow passes
    # -DFIRMWARE_VERSION), so version.h is not checked.
    if image is None and (not m or int(m.group(1)) != version):
        sys.exit("src/version.h says build %s, not %d: set FIRMWARE_VERSION first"
                 % (m.group(1) if m else "?", version))
    if image is None:
        subprocess.run(["pio", "run", "-e", "typing"], cwd=root, check=True)
        image = os.path.join(root, ".pio", "build", "typing", "firmware.bin")
    with open(image, "rb") as f:
        data = f.read()
    digest = hashlib.sha256(data).hexdigest()
    # must match signedMessage() in src/ota_manifest.cpp byte for byte
    message = ("compuscribe-firmware-v1\nversion=%d\nsize=%d\nsha256=%s\n" % (version, len(data), digest)).encode()
    signature = sign(message)
    out = os.path.join(root, "release")
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "firmware.bin"), "wb") as f:
        f.write(data)
    url = "https://github.com/%s/releases/download/v%d/firmware.bin" % (repo, version)
    with open(os.path.join(out, "manifest.txt"), "w") as f:
        f.write("version=%d\nurl=%s\nsha256=%s\nsize=%d\nsignature=%s\n" % (version, url, digest, len(data), signature))
    print("wrote release/firmware.bin (%d bytes) and release/manifest.txt (signed)" % len(data))


def main():
    args = sys.argv[1:]
    image = None
    if "--image" in args:
        i = args.index("--image")
        image = args[i + 1]
        del args[i:i + 2]
    if args == ["keygen"]:
        keygen()
    elif len(args) == 3 and args[0] == "release" and args[1].isdigit() and "/" in args[2]:
        release(int(args[1]), args[2], image)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
