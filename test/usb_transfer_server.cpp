// Runs the board side of the USB protocol on a PC: raw bytes in on stdin, replies out
// on stdout. test/usb_transfer_test.py talks to it with tools/usb_transfer.py.
#include <stdio.h>
#include <unistd.h>

#include "doc_store.h"
#include "host_storage.h"
#include "usb_transfer.h"

int main(int argc, char **argv) {
  HostStorage fs(argc > 1 ? argv[1] : "/tmp/compuscribe_usb");
  DocStore docs(fs);
  docs.begin();
  UsbTransfer x(fs, docs);
  uint8_t buf[100];  // small reads, like a real serial port
  ssize_t n;
  while ((n = read(0, buf, sizeof buf)) > 0) {
    std::string out;
    x.feed(buf, n, out);
    if (!out.empty()) { fwrite(out.data(), 1, out.size(), stdout); fflush(stdout); }
    if (x.finished()) break;
  }
  return 0;
}
