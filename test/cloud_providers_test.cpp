// The three uploaders against a scripted fake HTTP server.
#include "cloud_providers.h"
#include "settings.h"
#include <stdio.h>
#include <functional>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

struct FakeHttp : Http {
  bool online = true;
  int connects = 0, disconnects = 0;
  std::vector<HttpRequest> log;
  std::function<HttpResponse(const HttpRequest &)> handler;
  bool connect(const std::string &, std::string &e) override { connects++; if (!online) { e = "could not join Wi-Fi"; return false; } return true; }
  HttpResponse send(const HttpRequest &r) override { log.push_back(r); return handler(r); }
  void disconnect() override { disconnects++; }
  static HttpResponse reply(int code, const std::string &body = "") { HttpResponse r; r.code = code; r.body = body; return r; }
};
static bool has(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }
static std::string header(const HttpRequest &r, const std::string &name) {
  for (auto &h : r.headers) if (h.first == name) return h.second;
  return "<none>";
}

int main() {
  // ---- settings: provider selection ----
  Settings s = parseSettings("wifi_ssid=n\ncloud_url=https://x/dav\n");
  CHECK(s.provider() == "webdav" && s.hasCloud());
  s = parseSettings("wifi_ssid=n\ncloud_provider=Dropbox\ncloud_client_id=k\ncloud_refresh_token=r\n");
  CHECK(s.provider() == "dropbox" && s.hasCloud() && s.cloudFolder == "CompuScribe");
  s = parseSettings("wifi_ssid=n\ncloud_provider=dropbox\ncloud_client_id=k\n");
  CHECK(!s.hasCloud());  // no refresh token
  s = parseSettings("wifi_ssid=n\ncloud_provider=gdrive\ncloud_client_id=k\ncloud_refresh_token=r\n");
  CHECK(s.provider() == "gdrive" && !s.hasCloud());  // Google also needs the client secret
  s = parseSettings("wifi_ssid=n\ncloud_provider=google\ncloud_client_id=k\ncloud_client_secret=z\ncloud_refresh_token=r\ncloud_folder=My Notes\n");
  CHECK(s.provider() == "gdrive" && s.hasCloud() && s.cloudFolder == "My Notes");
  CHECK(parseSettings("wifi_ssid=n\ncloud_provider=bogus\ncloud_url=https://x\n").provider() == "" );
  CHECK(!parseSettings("cloud_url=https://x\n").hasCloud());  // no Wi-Fi
  { FakeHttp none; CHECK(makeUploader(parseSettings(""), none) == nullptr); }

  // ---- WebDAV ----
  {
    Settings w = parseSettings("wifi_ssid=n\ncloud_url=https://c.example/dav/files/me/CompuScribe\ncloud_user=me\ncloud_password=pw\n");
    FakeHttp h;
    h.handler = [](const HttpRequest &r) { return FakeHttp::reply(r.method == "MKCOL" ? 405 : 201); };  // folder exists
    WebDavUploader up(w, h);
    std::string err;
    CHECK(up.begin(err));
    CHECK(h.log.size() == 1 && h.log[0].method == "MKCOL" && h.log[0].url == "https://c.example/dav/files/me/CompuScribe/");
    CHECK(h.log[0].basicUser == "me" && h.log[0].basicPassword == "pw");
    CHECK(up.put("My Doc_.md", "hi\n", err));
    CHECK(h.log[1].method == "PUT" && h.log[1].url == "https://c.example/dav/files/me/CompuScribe/My%20Doc_.md" && h.log[1].body == "hi\n");
    up.end();
    CHECK(h.disconnects == 1);
    // bad login
    FakeHttp h2; h2.handler = [](const HttpRequest &) { return FakeHttp::reply(401); };
    WebDavUploader up2(w, h2);
    CHECK(!up2.begin(err) && has(err, "login refused") && h2.disconnects == 1);
    // a failing PUT reports the status
    FakeHttp h3; h3.handler = [](const HttpRequest &r) { return FakeHttp::reply(r.method == "PUT" ? 507 : 201); };
    WebDavUploader up3(w, h3);
    CHECK(up3.begin(err) && !up3.put("a.md", "x", err) && err == "HTTP 507");
    // offline
    FakeHttp h4; h4.online = false;
    WebDavUploader up4(w, h4);
    CHECK(!up4.begin(err) && err == "could not join Wi-Fi" && h4.log.empty());
    // not a URL
    Settings bad = parseSettings("wifi_ssid=n\ncloud_url=cloud.example.com/dav\n");
    FakeHttp h5; WebDavUploader up5(bad, h5);
    CHECK(!up5.begin(err) && has(err, "https://") && h5.connects == 0);
  }

  // ---- Dropbox ----
  {
    Settings d = parseSettings("wifi_ssid=n\ncloud_provider=dropbox\ncloud_client_id=APPKEY\ncloud_refresh_token=1//rt+x\ncloud_folder=Notes\n");
    FakeHttp h;
    h.handler = [](const HttpRequest &r) {
      if (has(r.url, "oauth2/token")) return FakeHttp::reply(200, "{\"access_token\": \"sl.TOKEN\", \"expires_in\": 14400}");
      return FakeHttp::reply(200, "{\"name\":\"x\"}");
    };
    DropboxUploader up(d, h);
    std::string err;
    CHECK(up.begin(err));
    CHECK(h.log[0].method == "POST" && h.log[0].url == "https://api.dropboxapi.com/oauth2/token");
    CHECK(h.log[0].body == "grant_type=refresh_token&refresh_token=1%2F%2Frt%2Bx&client_id=APPKEY");
    CHECK(up.put("caf\xc3\xa9 \"q\".md", "text", err));
    const HttpRequest &u = h.log[1];
    CHECK(u.url == "https://content.dropboxapi.com/2/files/upload" && u.body == "text");
    CHECK(header(u, "Authorization") == "Bearer sl.TOKEN");
    CHECK(header(u, "Content-Type") == "application/octet-stream");
    CHECK(header(u, "Dropbox-API-Arg") == "{\"path\":\"/Notes/caf\\u00e9 \\\"q\\\".md\",\"mode\":\"overwrite\",\"mute\":true}");
    // revoked token
    FakeHttp h2;
    h2.handler = [](const HttpRequest &) { return FakeHttp::reply(400, "{\"error\": \"invalid_grant\", \"error_description\": \"refresh token is invalid or revoked\"}"); };
    DropboxUploader up2(d, h2);
    CHECK(!up2.begin(err) && has(err, "invalid_grant") && has(err, "cloud_auth.py") && h2.disconnects == 1);
    // upload error from the API
    FakeHttp h3;
    h3.handler = [](const HttpRequest &r) {
      if (has(r.url, "oauth2")) return FakeHttp::reply(200, "{\"access_token\":\"t\"}");
      return FakeHttp::reply(409, "{\"error_summary\": \"path/insufficient_space/..\"}");
    };
    DropboxUploader up3(d, h3);
    CHECK(up3.begin(err) && !up3.put("a.md", "x", err) && has(err, "409") && has(err, "insufficient_space"));
  }

  // ---- Google Drive ----
  {
    Settings g = parseSettings("wifi_ssid=n\ncloud_provider=gdrive\ncloud_client_id=CID\ncloud_client_secret=SEC\ncloud_refresh_token=RT\ncloud_folder=O'Brien\n");
    // first run: no folder, no files
    FakeHttp h;
    h.handler = [](const HttpRequest &r) {
      if (has(r.url, "oauth2.googleapis.com/token")) return FakeHttp::reply(200, "{\"access_token\":\"ya29.T\"}");
      if (r.method == "GET") return FakeHttp::reply(200, "{\"files\": []}");
      if (r.method == "POST" && r.url == "https://www.googleapis.com/drive/v3/files?fields=id") return FakeHttp::reply(200, "{\"id\":\"FOLDER1\"}");
      return FakeHttp::reply(200, "{\"id\":\"FILE1\"}");
    };
    GoogleDriveUploader up(g, h);
    std::string err;
    CHECK(up.begin(err));
    CHECK(h.log[0].body == "grant_type=refresh_token&refresh_token=RT&client_id=CID&client_secret=SEC");
    CHECK(h.log[1].method == "GET" && header(h.log[1], "Authorization") == "Bearer ya29.T");
    CHECK(has(h.log[1].url, "q=name%3D%27O%5C%27Brien%27%20and%20mimeType%3D%27application%2Fvnd.google-apps.folder%27%20and%20%27root%27%20in%20parents%20and%20trashed%3Dfalse"));
    CHECK(h.log[2].method == "POST" && has(h.log[2].body, "\"name\":\"O'Brien\"") && has(h.log[2].body, "google-apps.folder"));
    CHECK(up.put("a b.md", "body\n", err));
    CHECK(h.log[3].method == "GET" && has(h.log[3].url, "name%3D%27a%20b.md%27%20and%20%27FOLDER1%27%20in%20parents"));
    const HttpRequest &c = h.log[4];
    CHECK(c.method == "POST" && has(c.url, "upload/drive/v3/files?uploadType=multipart"));
    CHECK(has(header(c, "Content-Type"), "multipart/related; boundary="));
    CHECK(has(c.body, "{\"name\":\"a b.md\",\"parents\":[\"FOLDER1\"]}") && has(c.body, "\r\n\r\nbody\n\r\n--"));

    // later run: folder and file exist -> existing file is updated in place
    FakeHttp h2;
    h2.handler = [](const HttpRequest &r) {
      if (has(r.url, "oauth2")) return FakeHttp::reply(200, "{\"access_token\":\"T\"}");
      if (r.method == "GET") return FakeHttp::reply(200, "{\"files\":[{\"id\":\"EXISTING\"}]}");
      return FakeHttp::reply(200, "{\"id\":\"EXISTING\"}");
    };
    GoogleDriveUploader up2(g, h2);
    CHECK(up2.begin(err) && up2.put("a.md", "new", err));
    CHECK(h2.log.size() == 4);  // token, folder lookup, file lookup, update (no folder create)
    const HttpRequest &p = h2.log[3];
    CHECK(p.method == "PATCH" && p.url == "https://www.googleapis.com/upload/drive/v3/files/EXISTING?uploadType=media&fields=id");
    CHECK(p.body == "new" && has(header(p, "Content-Type"), "text/markdown"));

    // quota error on upload
    FakeHttp h3;
    h3.handler = [](const HttpRequest &r) {
      if (has(r.url, "oauth2")) return FakeHttp::reply(200, "{\"access_token\":\"T\"}");
      if (r.method == "GET") return FakeHttp::reply(200, "{\"files\":[{\"id\":\"F\"}]}");
      return FakeHttp::reply(403, "{\"error\": {\"code\": 403}, \"error_description\": \"storage quota exceeded\"}");
    };
    GoogleDriveUploader up3(g, h3);
    CHECK(up3.begin(err) && !up3.put("a.md", "x", err) && has(err, "403"));
    // API disabled / folder lookup fails -> begin fails and Wi-Fi goes off
    FakeHttp h4;
    h4.handler = [](const HttpRequest &r) {
      if (has(r.url, "oauth2")) return FakeHttp::reply(200, "{\"access_token\":\"T\"}");
      return FakeHttp::reply(403, "{\"error\":\"accessNotConfigured\"}");
    };
    GoogleDriveUploader up4(g, h4);
    CHECK(!up4.begin(err) && has(err, "403") && h4.disconnects == 1);
    // no network reply at all
    FakeHttp h5;
    h5.handler = [](const HttpRequest &) { HttpResponse r; r.error = "connection refused"; return r; };
    GoogleDriveUploader up5(g, h5);
    CHECK(!up5.begin(err) && has(err, "connection refused"));
  }

  if (fails) { printf("%d failure(s)\n", fails); return 1; }
  printf("cloud providers: OK\n");
  return 0;
}
