// Documents -> disk image -> what the computer changed -> documents.
#include <stdio.h>

#include "doc_store.h"
#include "fat_image.h"
#include "host_storage.h"
#include "usb_drive.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static std::string rd(Storage &fs, const std::string &p) { std::string s; fs.readFile(p, s); return s; }

int main() {
  std::string root = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/compuscribe_drive_test";
  std::filesystem::remove_all(root);
  HostStorage fs(root);
  DocStore docs(fs);
  docs.begin();
  fs.writeFileAtomic("/documents/Alpha.md", "alpha\n");
  fs.writeFileAtomic("/documents/Beta 2.md", "beta\n");
  fs.writeFileAtomic("/documents/Gamma.md", "gamma\n");
  fs.writeFileAtomic("/documents/Gamma.md.tmp", "half-written");
  fs.writeFileAtomic("/config.txt", "wifi_password=secret");  // never exported

  const uint32_t N = usbdrive::DISK_SECTORS;
  std::vector<uint8_t> disk((size_t)N * fat::SECTOR);
  usbdrive::Snapshot snap;
  std::string err;
  CHECK(usbdrive::exportDocs(fs, disk.data(), N, snap, err));
  std::vector<fat::File> files;
  CHECK(fat::readRoot(disk.data(), N, files, err));
  CHECK(files.size() == 3);  // not the .tmp, not config.txt
  for (auto &f : files) CHECK(f.name != "config.txt" && f.name != "Gamma.md.tmp");

  // nothing changed on the drive: nothing changes
  auto r = usbdrive::importDocs(disk.data(), N, snap, fs, docs);
  CHECK(r.ok && r.added == 0 && r.updated == 0 && r.removed == 0);
  CHECK(docs.listDocuments().size() == 3);

  // the computer: edits Alpha, deletes Beta 2, adds two files plus junk
  std::vector<fat::File> after;
  after.push_back({"Alpha.md", "alpha edited\r\nwith CRLF\r\n", 0});
  after.push_back({"Gamma.md", "gamma\n", 0});
  after.push_back({"From Mac (1).md", "new\n", 0});     // name is cleaned like Save As
  after.push_back({"UPPER.MD", "upper-case extension\n", 0});
  after.push_back({"._Alpha.md", "appledouble", 0});
  after.push_back({".DS_Store", "junk", 0});
  after.push_back({"photo.jpg", "not a document", 0});
  std::vector<uint8_t> disk2((size_t)N * fat::SECTOR);
  CHECK(fat::build(disk2.data(), N, after, err));
  r = usbdrive::importDocs(disk2.data(), N, snap, fs, docs);
  CHECK(r.ok);
  CHECK(r.added == 2 && r.updated == 1 && r.removed == 1);
  CHECK(r.skipped == 3);
  CHECK(rd(fs, "/documents/Alpha.md") == "alpha edited\nwith CRLF\n");
  CHECK(!fs.exists("/documents/Beta 2.md"));
  CHECK(rd(fs, "/documents/Gamma.md") == "gamma\n");
  CHECK(rd(fs, "/documents/From Mac _1_.md") == "new\n");
  CHECK(rd(fs, "/documents/UPPER.md") == "upper-case extension\n");
  CHECK(!fs.exists("/documents/._Alpha.md") && !fs.exists("/documents/.DS_Store"));
  CHECK(rd(fs, "/config.txt") == "wifi_password=secret");
  auto list = docs.listDocuments();
  CHECK(list.size() == 4);
  CHECK(!list.empty() && list[0] == "UPPER");  // most recently saved first (touchRecent)

  // a disk the computer formatted again: nothing is applied, nothing deleted
  std::vector<uint8_t> blank((size_t)N * fat::SECTOR, 0);
  r = usbdrive::importDocs(blank.data(), N, snap, fs, docs);
  CHECK(!r.ok && !r.error.empty());
  CHECK(docs.listDocuments().size() == 4);

  // too many documents for the drive
  std::string big(1000000, 'x');
  for (int i = 0; i < 5; i++) fs.writeFileAtomic("/documents/big" + std::to_string(i) + ".md", big);
  CHECK(!usbdrive::exportDocs(fs, disk.data(), N, snap, err) && !err.empty());

  if (fails) { printf("%d failure(s)\n", fails); return 1; }
  printf("usb drive: OK\n");
  return 0;
}
