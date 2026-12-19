#include "cloud_sync.h"

#include <map>

static const char *MANIFEST = "/cloud_synced.txt";  // lines of "<hash><TAB><name>"

std::string contentHash(const std::string &data) {
  uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : data) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  static const char *hex = "0123456789abcdef";
  std::string s(16, '0');
  for (int i = 15; i >= 0; i--, h >>= 4) s[i] = hex[h & 15];
  return s;
}

static std::map<std::string, std::string> loadManifest(Storage &fs) {
  std::map<std::string, std::string> m;
  std::string text;
  if (!fs.readFile(MANIFEST, text)) return m;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t nl = text.find('\n', pos);
    if (nl == std::string::npos) nl = text.size();
    std::string line = text.substr(pos, nl - pos);
    pos = nl + 1;
    size_t tab = line.find('\t');
    if (tab == std::string::npos || tab == 0 || tab + 1 >= line.size()) continue;
    m[line.substr(tab + 1)] = line.substr(0, tab);
  }
  return m;
}

static bool saveManifest(Storage &fs, const std::map<std::string, std::string> &m) {
  std::string text;
  for (const auto &kv : m) text += kv.second + "\t" + kv.first + "\n";
  return fs.writeFileAtomic(MANIFEST, text);
}

static bool endsWith(const std::string &s, const char *suffix) {
  size_t n = std::string(suffix).size();
  return s.size() > n && s.compare(s.size() - n, n, suffix) == 0;
}

CloudResult cloudBackup(Storage &fs, Uploader &up) {
  CloudResult r;
  std::map<std::string, std::string> synced = loadManifest(fs);

  // Work out what needs sending before touching the network, so a backup with
  // nothing new does not switch Wi-Fi on at all.
  struct Pending { std::string name, data, hash; };
  std::vector<Pending> todo;
  for (const FileEntry &e : fs.listDir("/documents")) {
    if (!endsWith(e.name, ".md")) continue;
    std::string data;
    if (!fs.readFile("/documents/" + e.name, data)) continue;
    std::string hash = contentHash(data);
    auto it = synced.find(e.name);
    if (it != synced.end() && it->second == hash) {
      r.unchanged++;
    } else {
      todo.push_back({e.name, std::move(data), hash});
    }
  }
  if (todo.empty()) {
    r.ok = true;
    r.message = "[Synced]";
    r.detail = "nothing new to upload (" + std::to_string(r.unchanged) + " up to date)";
    return r;
  }

  std::string err;
  if (!up.begin(err)) {
    r.failed = (int)todo.size();
    r.message = "[Offline]";
    r.detail = "could not connect: " + err;
    return r;
  }
  for (const Pending &p : todo) {
    err.clear();
    if (up.put(p.name, p.data, err)) {
      synced[p.name] = p.hash;
      r.uploaded++;
      // Record each success at once so a power cut or crash mid-backup does not
      // make the next one resend everything.
      saveManifest(fs, synced);
    } else {
      r.failed++;
      r.detail += (r.detail.empty() ? "" : "; ") + p.name + ": " + err;
    }
  }
  up.end();

  r.ok = r.failed == 0;
  r.message = r.ok ? "[Synced]" : (r.uploaded > 0 ? "[Partial]" : "[Failed]");
  if (r.ok) r.detail = "uploaded " + std::to_string(r.uploaded) + ", " + std::to_string(r.unchanged) + " up to date";
  return r;
}
