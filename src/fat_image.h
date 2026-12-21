// A tiny FAT16 disk image in memory: build one from a list of files, or read the files
// in the root folder back out of one. Used by the USB drive mode (usb_drive.h): the
// board's documents are copied into a RAM disk the computer mounts as a drive, and
// whatever the computer did to it is read back afterwards. Pure C++, tested on a PC.
//
// Layout: 512-byte sectors, one sector per cluster, two FATs, 512 root entries, all
// files in the root folder. Long file names (so "Chapter 1.md" keeps its case and
// space) are written and read.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

namespace fat {

constexpr uint32_t SECTOR = 512;
constexpr uint32_t MIN_SECTORS = 8192;             // FAT16 needs at least 4085 clusters
constexpr uint32_t VOLUME_SERIAL = 0x43534352;            // volume serial: a reformat changes it

struct File {
  std::string name;   // long name, UTF-8
  std::string data;
  uint32_t mtime = 0; // seconds since 1970; 0 = unknown
};

// Format `disk` (sectors * SECTOR bytes, sectors >= MIN_SECTORS) and store `files` in it.
// Returns false (and a reason) if they do not fit or a name is unusable.
bool build(uint8_t *disk, uint32_t sectors, const std::vector<File> &files, std::string &error);

// The ordinary files in the root folder (not folders, hidden or system files, deleted
// entries or the volume label). Returns false with a reason if the image is not the
// FAT16 volume that build() made: unreadable, or formatted again by the computer.
bool readRoot(const uint8_t *disk, uint32_t sectors, std::vector<File> &out, std::string &error);

}  // namespace fat
