#include "fat_image.h"

#include <string.h>
#include <time.h>

#include <algorithm>
#include <set>

namespace fat {
namespace {

void put16(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; }
void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }
uint32_t get16(const uint8_t *p) { return p[0] | (p[1] << 8); }
uint32_t get32(const uint8_t *p) { return get16(p) | (get16(p + 2) << 16); }

struct Geometry {
  uint32_t sectors, reserved = 1, fats = 2, rootEntries = 512, fatSectors = 0, rootSectors = 0;
  uint32_t rootStart = 0, dataStart = 0, clusters = 0;
  void compute() {
    rootSectors = rootEntries * 32 / SECTOR;
    fatSectors = 1;
    for (int i = 0; i < 4; i++) {  // the FAT size depends on the cluster count and vice versa
      dataStart = reserved + fats * fatSectors + rootSectors;
      clusters = sectors - dataStart;
      fatSectors = ((clusters + 2) * 2 + SECTOR - 1) / SECTOR;
    }
    rootStart = reserved + fats * fatSectors;
    dataStart = rootStart + rootSectors;
    clusters = sectors - dataStart;
  }
};

uint8_t lfnChecksum(const uint8_t *name11) {
  uint8_t sum = 0;
  for (int i = 0; i < 11; i++) sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + name11[i]);
  return sum;
}

void fatDateTime(uint32_t mtime, uint16_t &date, uint16_t &time_) {
  time_t t = mtime > 1700000000u ? (time_t)mtime : 1735689600;  // 2025-01-01 when unknown
  struct tm tmv;
  localtime_r(&t, &tmv);
  date = (uint16_t)(((tmv.tm_year - 80) << 9) | ((tmv.tm_mon + 1) << 5) | tmv.tm_mday);
  time_ = (uint16_t)((tmv.tm_hour << 11) | (tmv.tm_min << 5) | (tmv.tm_sec / 2));
}

// 8.3 alias such as CHAPTE~1.MD, unique among `used`.
void makeAlias(const std::string &name, std::set<std::string> &used, uint8_t out[11]) {
  size_t dot = name.rfind('.');
  std::string stem = dot == std::string::npos ? name : name.substr(0, dot);
  std::string ext = dot == std::string::npos ? "" : name.substr(dot + 1);
  auto clean = [](const std::string &s, size_t max) {
    std::string r;
    for (char c : s)
      if (isalnum((unsigned char)c) || c == '_' || c == '-') r += (char)toupper((unsigned char)c);
    return r.substr(0, max);
  };
  std::string base = clean(stem, 6), e = clean(ext, 3);
  if (base.empty()) base = "DOC";
  for (int n = 1;; n++) {
    std::string cand = base + "~" + std::to_string(n);
    if (cand.size() > 8) cand = base.substr(0, 8 - 1 - std::to_string(n).size()) + "~" + std::to_string(n);
    if (used.insert(cand + "." + e).second) {
      memset(out, ' ', 11);
      memcpy(out, cand.data(), cand.size());
      memcpy(out + 8, e.data(), e.size());
      return;
    }
  }
}

}  // namespace

bool build(uint8_t *disk, uint32_t sectors, const std::vector<File> &files, std::string &error) {
  if (sectors < MIN_SECTORS || sectors > 60000) { error = "bad disk size"; return false; }
  Geometry g;
  g.sectors = sectors;
  g.compute();
  memset(disk, 0, (size_t)sectors * SECTOR);

  uint8_t *b = disk;  // boot sector
  b[0] = 0xEB; b[1] = 0x3C; b[2] = 0x90;
  memcpy(b + 3, "MSDOS5.0", 8);
  put16(b + 11, SECTOR);
  b[13] = 1;                       // sectors per cluster
  put16(b + 14, g.reserved);
  b[16] = g.fats;
  put16(b + 17, g.rootEntries);
  put16(b + 19, sectors);
  b[21] = 0xF8;                    // fixed disk
  put16(b + 22, g.fatSectors);
  put16(b + 24, 32);               // sectors per track, heads: unused but expected
  put16(b + 26, 2);
  b[36] = 0x80;
  b[38] = 0x29;
  put32(b + 39, VOLUME_SERIAL);
  memcpy(b + 43, "COMPUSCRIBE", 11);
  memcpy(b + 54, "FAT16   ", 8);
  b[510] = 0x55; b[511] = 0xAA;

  auto fatAt = [&](uint32_t copy, uint32_t cluster) {
    return disk + (size_t)(g.reserved + copy * g.fatSectors) * SECTOR + cluster * 2;
  };
  auto setFat = [&](uint32_t cluster, uint32_t v) {
    for (uint32_t c = 0; c < g.fats; c++) put16(fatAt(c, cluster), v);
  };
  setFat(0, 0xFFF8);
  setFat(1, 0xFFFF);

  uint8_t *root = disk + (size_t)g.rootStart * SECTOR;
  uint32_t entry = 0, nextCluster = 2;
  auto room = [&](uint32_t n) { return entry + n <= g.rootEntries; };

  memset(root, ' ', 11);  // volume label
  memcpy(root, "COMPUSCRIBE", 11);
  root[11] = 0x08;
  entry = 1;

  std::set<std::string> used;
  for (const File &f : files) {
    if (f.name.empty() || f.name.size() > 200) { error = "bad file name"; return false; }
    uint32_t lfnCount = (uint32_t)((f.name.size() + 12) / 13);
    if (!room(lfnCount + 1)) { error = "too many files"; return false; }
    uint32_t need = (uint32_t)((f.data.size() + SECTOR - 1) / SECTOR);
    if (nextCluster + need > g.clusters + 2) { error = "documents do not fit on the drive"; return false; }

    uint8_t alias[11];
    makeAlias(f.name, used, alias);
    uint8_t sum = lfnChecksum(alias);
    // long-name entries, last part first
    for (uint32_t i = lfnCount; i >= 1; i--) {
      uint8_t *e = root + (size_t)entry++ * 32;
      memset(e, 0xFF, 32);
      e[0] = (uint8_t)(i | (i == lfnCount ? 0x40 : 0));
      e[11] = 0x0F; e[12] = 0; e[13] = sum; put16(e + 26, 0);
      static const int pos[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
      for (uint32_t k = 0; k < 13; k++) {
        size_t idx = (size_t)(i - 1) * 13 + k;
        uint16_t ch = idx < f.name.size() ? (uint8_t)f.name[idx] : (idx == f.name.size() ? 0x0000 : 0xFFFF);
        put16(e + pos[k], ch);
      }
    }
    uint8_t *e = root + (size_t)entry++ * 32;
    memcpy(e, alias, 11);
    e[11] = 0x20;  // archive
    uint16_t d, t;
    fatDateTime(f.mtime, d, t);
    put16(e + 14, t); put16(e + 16, d); put16(e + 18, d); put16(e + 22, t); put16(e + 24, d);
    put32(e + 28, (uint32_t)f.data.size());
    if (need) {
      put16(e + 26, nextCluster);
      for (uint32_t c = 0; c < need; c++) setFat(nextCluster + c, c + 1 == need ? 0xFFFF : nextCluster + c + 1);
      memcpy(disk + (size_t)(g.dataStart + nextCluster - 2) * SECTOR, f.data.data(), f.data.size());
      nextCluster += need;
    }
  }
  return true;
}

bool readRoot(const uint8_t *disk, uint32_t sectors, std::vector<File> &out, std::string &error) {
  out.clear();
  if (sectors < MIN_SECTORS || disk[510] != 0x55 || disk[511] != 0xAA) { error = "no FAT volume"; return false; }
  if (get16(disk + 11) != SECTOR || disk[13] != 1 || get32(disk + 39) != VOLUME_SERIAL) {
    error = "the drive was formatted again";
    return false;
  }
  Geometry g;
  g.sectors = sectors;
  g.reserved = get16(disk + 14);
  g.fats = disk[16];
  g.rootEntries = get16(disk + 17);
  g.fatSectors = get16(disk + 22);
  if (g.fats == 0 || g.fatSectors == 0 || g.rootEntries == 0 || g.rootEntries % 16) { error = "unreadable volume"; return false; }
  g.rootSectors = g.rootEntries * 32 / SECTOR;
  g.rootStart = g.reserved + g.fats * g.fatSectors;
  g.dataStart = g.rootStart + g.rootSectors;
  if (g.dataStart >= sectors) { error = "unreadable volume"; return false; }
  g.clusters = sectors - g.dataStart;
  const uint8_t *fat1 = disk + (size_t)g.reserved * SECTOR;
  const uint8_t *root = disk + (size_t)g.rootStart * SECTOR;

  std::u16string lfn;
  uint8_t lfnSum = 0;
  int lfnNext = 0;  // sequence number expected next (counting down); 0 = no long name in progress
  for (uint32_t i = 0; i < g.rootEntries; i++) {
    const uint8_t *e = root + (size_t)i * 32;
    if (e[0] == 0x00) break;
    if (e[0] == 0xE5) { lfnNext = 0; continue; }
    uint8_t attr = e[11];
    if ((attr & 0x3F) == 0x0F) {  // long-name part
      int seq = e[0] & 0x1F;
      if (e[0] & 0x40) { lfn.assign((size_t)seq * 13, u'\0'); lfnSum = e[13]; lfnNext = seq; }
      else if (seq != lfnNext || e[13] != lfnSum) { lfnNext = 0; continue; }
      if (lfnNext == 0) continue;
      static const int pos[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
      for (int k = 0; k < 13; k++) lfn[(size_t)(seq - 1) * 13 + k] = (char16_t)get16(e + pos[k]);
      lfnNext = seq - 1;
      continue;
    }
    // a short entry: use the long name if it was complete and matches this entry
    std::string name;
    if (lfn.size() && lfnNext == 0 && lfnSum == lfnChecksum(e)) {
      for (char16_t c : lfn) {
        if (c == 0) break;
        if (c < 0x80) name += (char)c;
        else if (c < 0x800) { name += (char)(0xC0 | (c >> 6)); name += (char)(0x80 | (c & 0x3F)); }
        else { name += (char)(0xE0 | (c >> 12)); name += (char)(0x80 | ((c >> 6) & 0x3F)); name += (char)(0x80 | (c & 0x3F)); }
      }
    } else {
      std::string base((const char *)e, 8), ext((const char *)e + 8, 3);
      while (!base.empty() && base.back() == ' ') base.pop_back();
      while (!ext.empty() && ext.back() == ' ') ext.pop_back();
      if (e[12] & 0x08) for (char &c : base) c = (char)tolower((unsigned char)c);  // lower-case flags
      if (e[12] & 0x10) for (char &c : ext) c = (char)tolower((unsigned char)c);
      name = ext.empty() ? base : base + "." + ext;
    }
    lfn.clear();
    lfnNext = 0;
    if (attr & (0x08 | 0x10 | 0x02 | 0x04)) continue;  // label, folder, hidden, system
    uint32_t size = get32(e + 28), cluster = get16(e + 26);
    if (size > (uint32_t)g.clusters * SECTOR) continue;  // corrupt entry
    File f;
    f.name = name;
    f.data.reserve(size);
    uint32_t guard = 0;
    while (f.data.size() < size && cluster >= 2 && cluster < g.clusters + 2 && guard++ <= g.clusters) {
      size_t take = std::min<size_t>(SECTOR, size - f.data.size());
      f.data.append((const char *)disk + (size_t)(g.dataStart + cluster - 2) * SECTOR, take);
      cluster = get16(fat1 + cluster * 2);
    }
    if (f.data.size() != size) continue;  // broken chain: skip rather than import a truncated file
    out.push_back(std::move(f));
  }
  return true;
}

}  // namespace fat
