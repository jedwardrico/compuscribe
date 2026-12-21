// USB drive mode: copy the documents into a FAT disk image (fat_image.h) that the
// computer mounts as a drive, then apply what the computer changed. Pure C++ so it
// is tested on a PC; usb_drive_esp.cpp connects the image to the USB port.
//
// The image is a snapshot. Documents on the board are not touched while the drive is
// attached, and nothing is applied until afterwards (Eject in the Finder, or Esc on the
// keyboard): files added or changed on the drive become documents, files deleted from
// it are deleted. Only top-level *.md files count; folders, hidden files (".DS_Store",
// "._name") and other file types are ignored. Names are cleaned the way Save As does.
#pragma once

#include <stdint.h>

#include <map>
#include <string>

#include "doc_store.h"
#include "storage.h"

namespace usbdrive {

constexpr uint32_t DISK_SECTORS = 8192;  // 4 MB: more than the 3.4 MB documents partition

struct Snapshot {
  std::map<std::string, std::string> hashes;  // document name (with .md) -> hash when exported
};

// Put every saved document on the (freshly formatted) disk. False with a reason if they
// do not fit.
bool exportDocs(Storage &fs, uint8_t *disk, uint32_t sectors, Snapshot &snap, std::string &error);

struct Result {
  bool ok = false;
  int added = 0, updated = 0, removed = 0, skipped = 0;
  std::string error;
};

// Apply the differences between the disk and `snap`. If the disk cannot be read (the
// computer formatted it again), nothing is changed and ok is false.
Result importDocs(const uint8_t *disk, uint32_t sectors, const Snapshot &snap, Storage &fs, DocStore &docs);

}  // namespace usbdrive
