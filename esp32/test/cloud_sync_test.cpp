// Cloud backup logic against a fake uploader, on a real folder.
#include "cloud_sync.h"
#include "host_storage.h"
#include <stdio.h>
#include <map>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

struct FakeUploader : Uploader {
  bool online = true;
  std::string failName;       // put() of this name fails
  std::map<std::string, std::string> remote;
  int begins = 0, ends = 0;
  bool begin(std::string &e) override { begins++; if (!online) { e = "no wifi"; return false; } return true; }
  bool put(const std::string &n, const std::string &d, std::string &e) override {
    if (n == failName) { e = "HTTP 500"; return false; }
    remote[n] = d; return true;
  }
  void end() override { ends++; }
};

int main() {
  std::string root = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/compuscribe_cloud_test";
  std::filesystem::remove_all(root);
  HostStorage fs(root);
  fs.makeDir("/documents");
  fs.writeFileAtomic("/documents/a.md", "alpha\n");
  fs.writeFileAtomic("/documents/b b.md", "beta\n");
  fs.writeFileAtomic("/documents/notes.txt", "not a document\n");
  fs.writeFileAtomic("/cache.txt", "working copy\n");

  // hash: known FNV-1a vectors
  CHECK(contentHash("") == "cbf29ce484222325");
  CHECK(contentHash("a") == "af63dc4c8601ec8c");

  // first backup uploads the .md files only
  FakeUploader up;
  CloudResult r = cloudBackup(fs, up);
  CHECK(r.ok && r.uploaded == 2 && r.failed == 0 && r.message == "[Synced]");
  CHECK(up.remote.size() == 2 && up.remote["a.md"] == "alpha\n" && up.remote["b b.md"] == "beta\n");
  CHECK(up.begins == 1 && up.ends == 1);

  // nothing changed: succeeds without touching the network
  FakeUploader up2;
  r = cloudBackup(fs, up2);
  CHECK(r.ok && r.uploaded == 0 && r.unchanged == 2 && up2.begins == 0);
  CHECK(r.message == "[Synced]");

  // only the edited document is sent; a new one too
  fs.writeFileAtomic("/documents/a.md", "alpha edited\n");
  fs.writeFileAtomic("/documents/c.md", "gamma\n");
  FakeUploader up3;
  r = cloudBackup(fs, up3);
  CHECK(r.ok && r.uploaded == 2 && r.unchanged == 1);
  CHECK(up3.remote.size() == 2 && up3.remote.count("b b.md") == 0);

  // deleting on the board never deletes remotely (the uploader has no delete at all)
  fs.removeFile("/documents/c.md");
  FakeUploader up4;
  r = cloudBackup(fs, up4);
  CHECK(r.ok && r.uploaded == 0 && up4.begins == 0);

  // offline: reported, nothing recorded, so the next try sends it
  fs.writeFileAtomic("/documents/d.md", "delta\n");
  FakeUploader off; off.online = false;
  r = cloudBackup(fs, off);
  CHECK(!r.ok && r.message == "[Offline]" && r.failed == 1 && off.ends == 0);
  FakeUploader on;
  r = cloudBackup(fs, on);
  CHECK(r.ok && r.uploaded == 1 && on.remote["d.md"] == "delta\n");

  // one failing file: the others still go; the failure is retried next time
  fs.writeFileAtomic("/documents/e.md", "e\n");
  fs.writeFileAtomic("/documents/f.md", "f\n");
  FakeUploader part; part.failName = "e.md";
  r = cloudBackup(fs, part);
  CHECK(!r.ok && r.message == "[Partial]" && r.uploaded == 1 && r.failed == 1);
  CHECK(r.detail.find("e.md: HTTP 500") != std::string::npos);
  FakeUploader retry;
  r = cloudBackup(fs, retry);
  CHECK(r.ok && r.uploaded == 1 && retry.remote.count("e.md") == 1 && retry.remote.count("f.md") == 0);

  // everything failing
  fs.writeFileAtomic("/documents/g.md", "g\n");
  FakeUploader bad; bad.failName = "g.md";
  r = cloudBackup(fs, bad);
  CHECK(!r.ok && r.message == "[Failed]");

  // empty documents folder
  HostStorage empty(root + "_empty");
  FakeUploader up5;
  r = cloudBackup(empty, up5);
  CHECK(r.ok && r.uploaded == 0 && up5.begins == 0);

  if (fails) { printf("%d failure(s)\n", fails); return 1; }
  printf("cloud sync: OK\n");
  return 0;
}
