#!/usr/bin/env python3
"""Build the firmware and write the files for a GitHub release.

    python3 tools/make_release.py 2 jedwardrico/compuscribe

Bumps nothing by itself: first set FIRMWARE_VERSION in src/version.h to the same
number (the build number the board compares), commit, then run this. It builds the
typing app with that number, and writes into release/:
  firmware.bin   the image the board downloads
  manifest.txt   version, url, sha256 and size of firmware.bin

Upload both to a GitHub release (the URL in the manifest points at the release the
board will fetch it from):
    gh release create v2 release/firmware.bin release/manifest.txt --title "Build 2"

The board reads .../releases/latest/download/manifest.txt, so the newest release is
the one it installs.
"""
import hashlib
import os
import re
import subprocess
import sys

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    if len(sys.argv) != 3 or not sys.argv[1].isdigit() or "/" not in sys.argv[2]:
        sys.exit(__doc__)
    version, repo = int(sys.argv[1]), sys.argv[2]
    with open(os.path.join(root, "src", "version.h")) as f:
        m = re.search(r"#define\s+FIRMWARE_VERSION\s+(\d+)", f.read())
    if not m or int(m.group(1)) != version:
        sys.exit("src/version.h says build %s, not %d: set FIRMWARE_VERSION first"
                 % (m.group(1) if m else "?", version))
    subprocess.run(["pio", "run", "-e", "typing"], cwd=root, check=True)
    image = os.path.join(root, ".pio", "build", "typing", "firmware.bin")
    with open(image, "rb") as f:
        data = f.read()
    out = os.path.join(root, "release")
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "firmware.bin"), "wb") as f:
        f.write(data)
    url = "https://github.com/%s/releases/download/v%d/firmware.bin" % (repo, version)
    with open(os.path.join(out, "manifest.txt"), "w") as f:
        f.write("version=%d\nurl=%s\nsha256=%s\nsize=%d\n" % (version, url, hashlib.sha256(data).hexdigest(), len(data)))
    print("wrote release/firmware.bin (%d bytes) and release/manifest.txt" % len(data))


if __name__ == "__main__":
    main()
