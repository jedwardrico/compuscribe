"""End to end: tools/usb_transfer.py against the board's protocol code (test/usb_transfer_server)."""
import os, subprocess, sys, tempfile, importlib.util

server, root = sys.argv[1], sys.argv[2]
spec = importlib.util.spec_from_file_location("usb_transfer", os.path.join(os.path.dirname(__file__), "..", "tools", "usb_transfer.py"))
ut = importlib.util.module_from_spec(spec); spec.loader.exec_module(ut)

class Pipe:
    def __init__(self):
        self.p = subprocess.Popen([server, root], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    def write(self, b): self.p.stdin.write(b); self.p.stdin.flush()
    def read(self, n): return self.p.stdout.read1(n) if n else b""

fails = 0
def check(c, what):
    global fails
    if not c: print("FAIL:", what); fails += 1

pipe = Pipe()
c = ut.Client(pipe)
c.hello()
check(c.list() == [], "starts empty")
for size in (0, 1, 255, 256, 257, 512, 70000):
    data = (b"line one\n" * 9000)[:size]
    c.put("t %d.md" % size, data)
    check(c.get("t %d.md" % size) == data, "round trip %d bytes" % size)
c.put("crlf.md", b"a\r\nb\r\n")
check(c.get("crlf.md") == b"a\nb\n", "CRLF becomes LF")
names = [n for n, _ in c.list()]
check(names == sorted(names) and len(names) == 8, "list sorted: %r" % names)
check(dict(c.list())["t 257.md"] == 257, "list sizes")
for bad in ("../x.md", "a/b.md", "x.txt", ".md", "a" * 40 + ".md", "bad*.md"):
    try: c.put(bad, b"x"); check(False, "accepted " + bad)
    except ut.TransferError: pass
try: c.get("nothere.md"); check(False, "get missing")
except ut.TransferError: pass
c.put("t 1.md", b"replaced\n")
check(c.get("t 1.md") == b"replaced\n", "overwrite")
c.delete("t 1.md")
check("t 1.md" not in [n for n, _ in c.list()], "delete")
try: c.delete("t 1.md"); check(False, "delete missing")
except ut.TransferError: pass
c.bye()
pipe.p.wait(timeout=5)
check(pipe.p.returncode == 0, "server exits after BYE")
# the CLI wrapper: put a file, pull everything
pipe = Pipe()
d = tempfile.mkdtemp()
open(os.path.join(d, "cli.md"), "wb").write(b"hello\n")
ut.main(["put", os.path.join(d, "cli.md")], port=pipe)
out = os.path.join(d, "out")
ut.main(["pull", out], port=pipe)
check(open(os.path.join(out, "cli.md"), "rb").read() == b"hello\n", "CLI put then pull")
ut.main(["done"], port=pipe)
print("usb transfer: %s" % ("OK" if not fails else "FAILED"))
sys.exit(1 if fails else 0)
