"""fat_image.cpp against an independent FAT implementation (pyfatfs):
images the board builds must be readable by it, and images it edits (the way a computer
would: long names, lower-case short names, folders, hidden files, deletes) must read back."""
import os, subprocess, sys, tempfile, shutil
try:
        from pyfatfs.PyFatFS import PyFatFS
except ImportError:
    print("fat image: SKIPPED (needs: pip install pyfatfs)"); sys.exit(0)

tool = sys.argv[1]
d = tempfile.mkdtemp()
fails = 0
def check(c, what):
    global fails
    if not c: print("FAIL:", what); fails += 1

def build(files):
    src = os.path.join(d, "src"); shutil.rmtree(src, ignore_errors=True); os.makedirs(src)
    for n, data in files.items(): open(os.path.join(src, n), "wb").write(data)
    img = os.path.join(d, "disk.img")
    r = subprocess.run([tool, "build", img, src], capture_output=True, text=True)
    return img, r
def read(img):
    out = os.path.join(d, "out"); shutil.rmtree(out, ignore_errors=True)
    r = subprocess.run([tool, "read", img, out], capture_output=True, text=True)
    if r.returncode: return None, r.stdout
    return {n: open(os.path.join(out, n), "rb").read() for n in os.listdir(out)}, ""

files = {"Chapter 1.md": b"hello\n" * 300, "a.md": b"", "notes_2.md": b"x" * 512, "Long name with spaces and more.md": b"y" * 513,
         "UPPER.md": b"z" * 5000}
img, r = build(files)
check(r.returncode == 0, "build ok: " + r.stdout)
fs = PyFatFS(img)
check(sorted(fs.listdir("/")) == sorted(files), "pyfatfs sees the names: %r" % fs.listdir("/"))
for n, data in files.items():
    check(fs.readbytes("/" + n) == data, "pyfatfs reads " + n)
check(fs.getinfo("/Chapter 1.md", namespaces=["details"]).size == 1800, "size")
fs.close()
got, err = read(img)
check(got == files, "own reader round trip")

# the computer edits the drive
fs = PyFatFS(img)
fs.writebytes("/From Mac.md", b"new file\n")
fs.writebytes("/lower.md", b"short lower-case name\n")          # fits 8.3: stored with case flags
fs.writebytes("/a.md", b"replaced\n")
fs.remove("/notes_2.md")
fs.makedir("/.Spotlight-V100"); fs.writebytes("/.Spotlight-V100/store", b"junk")
fs.writebytes("/._Chapter 1.md", b"appledouble")
fs.writebytes("/.DS_Store", b"junk")
fs.writebytes("/readme.txt", b"not a document")
fs.close()
got, err = read(img)
check(got is not None, "reads edited image: " + err)
if got is not None:
    check(got["From Mac.md"] == b"new file\n", "added long name")
    check(got["lower.md"] == b"short lower-case name\n", "lower-case short name keeps its case: %r" % sorted(got))
    check(got["a.md"] == b"replaced\n", "replaced")
    check("notes_2.md" not in got, "deleted")
    check(got["Chapter 1.md"] == files["Chapter 1.md"], "untouched file intact")
    check("readme.txt" in got and ".DS_Store" in got, "reader returns other files too (the importer filters): %r" % sorted(got))
    check(not any("Spotlight" in n for n in got), "folders skipped")

# formatted again by the computer (new volume serial): refused
raw = bytearray(open(img, "rb").read()); raw[39:43] = b"\x01\x02\x03\x04"
open(os.path.join(d, "fresh.img"), "wb").write(raw)
got, err = read(os.path.join(d, "fresh.img"))
check(got is None, "reformatted disk is refused: %r" % err)

# too much data
img, r = build({"big.md": b"x" * (5 * 1024 * 1024)})
check(r.returncode != 0 and "fit" in r.stdout, "oversized is refused: " + r.stdout)
print("fat image: %s" % ("OK" if not fails else "FAILED"))
sys.exit(1 if fails else 0)
