#!/usr/bin/env python3
"""Copy documents to and from a CompuScribe over USB.

On the board press Ctrl+T (typing pauses, the screen says "USB transfer"), run a
command here, and press Esc on the keyboard (or run `done`) when finished.

  python3 tools/usb_transfer.py list
  python3 tools/usb_transfer.py get "Chapter 1.md" [folder-or-file]
  python3 tools/usb_transfer.py pull backup/            # every document
  python3 tools/usb_transfer.py put notes.md more.md    # upload (the file's name is kept)
  python3 tools/usb_transfer.py push folder/            # every .md in a folder
  python3 tools/usb_transfer.py rm "Chapter 1.md"
  python3 tools/usb_transfer.py done                    # tell the board to leave transfer mode

The port is found automatically (ESP32-S3 USB); give --port /dev/ttyACM0 (or COM5) to choose.
Needs pyserial:  pip install pyserial.  File names on the board are limited to letters, digits,
space, underscore, dot and dash, 32 characters before ".md".
"""
import argparse
import os
import sys
import time

BLOCK = 256  # must match UsbTransfer::BLOCK in src/usb_transfer.h


class TransferError(Exception):
    pass


class Client:
    """Speaks the protocol over any object with read(n) / write(bytes) (a pyserial Serial)."""

    def __init__(self, port):
        self.port = port

    def _read_exact(self, n):
        buf = b""
        while len(buf) < n:
            chunk = self.port.read(n - len(buf))
            if not chunk:
                raise TransferError("timed out waiting for the board")
            buf += chunk
        return buf

    def _read_line(self):
        line = b""
        while True:
            c = self._read_exact(1)
            if c == b"\n":
                return line.decode("utf-8", "replace").rstrip("\r")
            line += c

    def _reply(self, *expect):
        """Next reply line starting with one of `expect`; log lines the board prints are skipped."""
        while True:
            line = self._read_line()
            if line.startswith("ERR"):
                raise TransferError(line[4:] or "error")
            if any(line == e or line.startswith(e + " ") for e in expect):
                return line

    def _send(self, text):
        self.port.write(text.encode("utf-8"))

    def hello(self, tries=5):
        for _ in range(tries):
            try:
                self._send("\nHELLO\n")
                self._reply("CSCRIBE")
                return
            except TransferError:
                time.sleep(0.3)
        raise TransferError("no answer: press Ctrl+T on the board first")

    def list(self):
        self._send("LIST\n")
        n = int(self._reply("OK").split()[1])
        files = []
        for _ in range(n):
            size, name = self._read_line().split("\t", 1)
            files.append((name, int(size)))
        return files

    def get(self, name):
        self._send("GET %s\n" % name)
        size = int(self._reply("OK").split()[1])
        return self._read_exact(size)

    def put(self, name, data):
        self._send("PUT %d %s\n" % (len(data), name))
        self._reply("GO")
        for off in range(0, len(data), BLOCK):
            block = data[off:off + BLOCK]
            self.port.write(block)
            if len(block) == BLOCK and self._read_exact(1) != b"+":
                raise TransferError("lost sync during upload")
        self._reply("OK")

    def delete(self, name):
        self._send("DEL %s\n" % name)
        self._reply("OK")

    def bye(self):
        self._send("BYE\n")
        self._reply("OK")


def open_port(name):
    try:
        import serial
        from serial.tools import list_ports
    except ImportError:
        sys.exit("This needs pyserial: pip install pyserial")
    if not name:
        # 0x303A is Espressif's USB vendor id (the FeatherS3's native USB)
        ports = list_ports.comports()
        found = [p.device for p in ports if p.vid == 0x303A]
        if not found:  # fall back to any USB serial port (macOS: /dev/cu.usbmodem*, Linux: ttyACM*)
            found = [p.device for p in ports if "usbmodem" in p.device or "ttyACM" in p.device]
        if len(found) != 1:
            sys.exit("Could not pick the board's port (%d candidates; all ports: %s).\n"
                     "Use --port, e.g. --port /dev/cu.usbmodem1101"
                     % (len(found), ", ".join(p.device for p in ports) or "none"))
        name = found[0]
    return serial.Serial(name, 115200, timeout=5)


def main(argv=None, port=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port")
    ap.add_argument("command", choices=["list", "get", "pull", "put", "push", "rm", "done"])
    ap.add_argument("args", nargs="*")
    a = ap.parse_args(argv)
    c = Client(port or open_port(a.port))
    try:
        c.hello()
        if a.command == "list":
            for name, size in c.list():
                print("%8d  %s" % (size, name))
        elif a.command == "get":
            if not a.args:
                sys.exit("get needs a file name")
            dest = a.args[1] if len(a.args) > 1 else "."
            if os.path.isdir(dest):
                dest = os.path.join(dest, a.args[0])
            with open(dest, "wb") as f:
                f.write(c.get(a.args[0]))
            print("saved", dest)
        elif a.command == "pull":
            folder = a.args[0] if a.args else "."
            os.makedirs(folder, exist_ok=True)
            for name, _ in c.list():
                with open(os.path.join(folder, name), "wb") as f:
                    f.write(c.get(name))
                print("saved", os.path.join(folder, name))
        elif a.command in ("put", "push"):
            paths = a.args
            if a.command == "push":
                paths = [os.path.join(a.args[0], n) for n in sorted(os.listdir(a.args[0])) if n.endswith(".md")] if a.args else []
            if not paths:
                sys.exit("nothing to send")
            for p in paths:
                with open(p, "rb") as f:
                    c.put(os.path.basename(p), f.read())
                print("sent", p)
        elif a.command == "rm":
            for n in a.args:
                c.delete(n)
                print("deleted", n)
        elif a.command == "done":
            c.bye()
    except TransferError as e:
        sys.exit("Error: %s" % e)


if __name__ == "__main__":
    main()
