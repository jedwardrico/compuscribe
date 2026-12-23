#include "usb_drive.h"

#include <algorithm>
#include <set>

#include "cloud_sync.h"  // contentHash
#include "fat_image.h"

namespace usbdrive {

static bool endsWithMd(const std::string &n) { return n.size() > 3 && n.compare(n.size() - 3, 3, ".md") == 0; }

bool exportDocs(Storage &fs, uint8_t *disk, uint32_t sectors, Snapshot &snap, std::string &error) {
  snap.hashes.clear();
  std::vector<fat::File> files;
  for (const FileEntry &e : fs.listDir("/documents")) {
    if (!endsWithMd(e.name)) continue;
    fat::File f;
    f.name = e.name;
    f.mtime = e.mtime;
    if (!fs.readFile("/documents/" + e.name, f.data)) continue;
    snap.hashes[e.name] = contentHash(f.data);
    files.push_back(std::move(f));
  }
  std::sort(files.begin(), files.end(), [](const fat::File &a, const fat::File &b) { return a.name < b.name; });
  return fat::build(disk, sectors, files, error);
}

Result importDocs(const uint8_t *disk, uint32_t sectors, const Snapshot &snap, Storage &fs, DocStore &docs) {
  Result r;
  std::vector<fat::File> files;
  if (!fat::readRoot(disk, sectors, files, r.error)) return r;  // nothing is changed
  r.ok = true;

  std::set<std::string> seen;  // document names (with .md) present on the drive
  for (const fat::File &f : files) {
    std::string lower = f.name;
    for (char &c : lower) c = (char)tolower((unsigned char)c);
    if (f.name[0] == '.' || !endsWithMd(lower)) { r.skipped++; continue; }  // hidden / other types
    std::string base = DocStore::sanitizeName(f.name.substr(0, f.name.size() - 3));
    if (base.empty()) { r.skipped++; continue; }
    std::string docName = base + ".md";
    seen.insert(docName);
    std::string data;
    data.reserve(f.data.size());
    for (size_t i = 0; i < f.data.size(); i++)  // CRLF from Windows editors becomes LF
      if (!(f.data[i] == '\r' && i + 1 < f.data.size() && f.data[i + 1] == '\n')) data += f.data[i];
    auto before = snap.hashes.find(docName);
    // unchanged since export (hash of the raw bytes, which is how it was taken)
    if (before != snap.hashes.end() && before->second == contentHash(f.data)) continue;
    if (!docs.importDoc(base, data)) { r.skipped++; continue; }
    if (before == snap.hashes.end()) r.added++; else r.updated++;
  }
  for (const auto &kv : snap.hashes) {
    if (seen.count(kv.first)) continue;
    docs.removeDoc(kv.first.substr(0, kv.first.size() - 3));
    r.removed++;
  }
  return r;
}

}  // namespace usbdrive
