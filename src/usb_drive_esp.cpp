#include "usb_drive_esp.h"

#include <Arduino.h>
#include <USBMSC.h>
#include <esp_heap_caps.h>
#include <string.h>

#include "fat_image.h"

// A global on purpose: creating a USBMSC adds the mass-storage interface to the USB
// descriptors, which must happen before the USB stack starts (before setup()). Until
// usbDriveStart() marks media present, the computer sees an empty card reader, i.e. no drive.
static USBMSC msc;
static uint8_t *disk = nullptr;
static const size_t DISK_BYTES = (size_t)usbdrive::DISK_SECTORS * fat::SECTOR;
static volatile bool ejected = false;
static usbdrive::Snapshot snapshot;

static int32_t onRead(uint32_t lba, uint32_t offset, void *buffer, uint32_t size) {
  size_t pos = (size_t)lba * fat::SECTOR + offset;
  if (!disk || pos + size > DISK_BYTES) return -1;
  memcpy(buffer, disk + pos, size);
  return (int32_t)size;
}

static int32_t onWrite(uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t size) {
  size_t pos = (size_t)lba * fat::SECTOR + offset;
  if (!disk || pos + size > DISK_BYTES) return -1;
  memcpy(disk + pos, buffer, size);
  return (int32_t)size;
}

static bool onStartStop(uint8_t, bool start, bool load_eject) {
  if (load_eject && !start) ejected = true;  // the computer ejected the drive
  return true;
}

bool usbDriveStart(Storage &fs, std::string &error) {
  if (!disk) disk = (uint8_t *)heap_caps_malloc(DISK_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!disk) { error = "no memory for the drive"; return false; }
  if (!usbdrive::exportDocs(fs, disk, usbdrive::DISK_SECTORS, snapshot, error)) return false;
  ejected = false;
  msc.vendorID("CompuScr");
  msc.productID("Documents");
  msc.productRevision("1.0");
  msc.onRead(onRead);
  msc.onWrite(onWrite);
  msc.onStartStop(onStartStop);
  msc.isWritable(true);
  if (!msc.begin(usbdrive::DISK_SECTORS, fat::SECTOR)) { error = "USB drive setup failed"; return false; }
  msc.mediaPresent(true);
  return true;
}

bool usbDriveEjected() { return ejected; }

usbdrive::Result usbDriveStop(Storage &fs, DocStore &docs) {
  msc.mediaPresent(false);
  delay(200);  // let a write that is still arriving finish
  usbdrive::Result r;
  if (disk) {
    r = usbdrive::importDocs(disk, usbdrive::DISK_SECTORS, snapshot, fs, docs);
    free(disk);
    disk = nullptr;
  }
  return r;
}
