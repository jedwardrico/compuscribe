// Presents the documents to a computer as a USB drive (ESP32-S3 native USB, TinyUSB
// mass storage). UNTESTED on hardware: written against the Arduino-ESP32 3.x USBMSC API.
// Needs ARDUINO_USB_MODE=0 (see platformio.ini). The disk is a 4 MB RAM image in PSRAM
// built by usb_drive.h; nothing is written to flash until usbDriveStop().
#pragma once

#include <string>

#include "doc_store.h"
#include "storage.h"
#include "usb_drive.h"

// Build the disk from the saved documents and show it to the computer. False if there
// is no memory or the documents do not fit (the reason is in `error`).
bool usbDriveStart(Storage &fs, std::string &error);
// True once the computer has ejected the drive (Eject in the Finder).
bool usbDriveEjected();
// Take the drive away, apply what the computer changed to the documents, free the memory.
usbdrive::Result usbDriveStop(Storage &fs, DocStore &docs);
