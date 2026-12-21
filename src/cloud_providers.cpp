#include "cloud_providers.h"

#include "cloud_util.h"

using cloudutil::Form;
using cloudutil::driveQuote;
using cloudutil::jsonEscape;
using cloudutil::jsonString;
using cloudutil::urlEncode;

static std::string httpError(const HttpResponse &r) {
  if (r.code < 0) return r.error.empty() ? "no reply" : r.error;
  return "HTTP " + std::to_string(r.code);
}

// An error message from an API reply, if it has one ("invalid_grant: Token has been revoked").
static std::string apiError(const HttpResponse &r) {
  std::string e = jsonString(r.body, "error");
  if (e.empty()) e = jsonString(r.body, "error_summary");
  std::string d = jsonString(r.body, "error_description");
  if (!d.empty()) e += (e.empty() ? "" : ": ") + d;
  return e.empty() ? httpError(r) : httpError(r) + " " + e;
}

// Exchange a refresh token for a short-lived access token.
static bool refreshToken(Http &http, const std::string &url, const Form &form, std::string &token, std::string &error) {
  HttpRequest q;
  q.method = "POST";
  q.url = url;
  q.headers = {{"Content-Type", "application/x-www-form-urlencoded"}};
  q.body = form.str();
  HttpResponse r = http.send(q);
  if (r.code == 200) {
    token = jsonString(r.body, "access_token");
    if (!token.empty()) return true;
    error = "no access token in the reply";
    return false;
  }
  error = "sign-in failed, " + apiError(r) + " (run tools/cloud_auth.py again?)";
  return false;
}

// --- WebDAV ----------------------------------------------------------------

bool WebDavUploader::begin(std::string &error) {
  base_ = s_.cloudUrl;
  if (base_.compare(0, 7, "http://") != 0 && base_.compare(0, 8, "https://") != 0) {
    error = "cloud_url must start with https://";
    return false;
  }
  if (base_.back() != '/') base_ += '/';
  if (!http_.connect(base_, error)) return false;

  // Make sure the folder exists. 201 = created; 405 (or 301/302/200) = already there.
  // A missing parent folder (409) shows up on the first upload.
  HttpRequest q;
  q.method = "MKCOL";
  q.url = base_;
  q.basicUser = s_.cloudUser;
  q.basicPassword = s_.cloudPassword;
  HttpResponse r = http_.send(q);
  if (r.code < 0) {
    error = "server unreachable: " + r.error;
    http_.disconnect();
    return false;
  }
  if (r.code == 401 || r.code == 403) {
    error = "login refused (HTTP " + std::to_string(r.code) + "), check cloud_user / cloud_password";
    http_.disconnect();
    return false;
  }
  return true;
}

bool WebDavUploader::put(const std::string &name, const std::string &data, std::string &error) {
  HttpRequest q;
  q.method = "PUT";
  q.url = base_ + urlEncode(name);
  q.headers = {{"Content-Type", "text/markdown; charset=utf-8"}};
  q.body = data;
  q.basicUser = s_.cloudUser;
  q.basicPassword = s_.cloudPassword;
  HttpResponse r = http_.send(q);
  if (r.code == 200 || r.code == 201 || r.code == 204) return true;
  error = httpError(r);
  return false;
}

// --- Dropbox ---------------------------------------------------------------

bool DropboxUploader::begin(std::string &error) {
  if (!http_.connect("https://api.dropboxapi.com/", error)) return false;
  // Dropbox apps using the PKCE flow have no secret, so none is sent.
  Form f;
  f.add("grant_type", "refresh_token").add("refresh_token", s_.cloudRefreshToken).add("client_id", s_.cloudClientId);
  if (!refreshToken(http_, "https://api.dropboxapi.com/oauth2/token", f, token_, error)) {
    http_.disconnect();
    return false;
  }
  return true;  // the folder is created by the first upload
}

bool DropboxUploader::put(const std::string &name, const std::string &data, std::string &error) {
  std::string folder = s_.cloudFolder;
  while (!folder.empty() && folder.front() == '/') folder.erase(0, 1);
  std::string path = "/" + (folder.empty() ? "" : folder + "/") + name;
  HttpRequest q;
  q.method = "POST";
  q.url = "https://content.dropboxapi.com/2/files/upload";
  q.headers = {{"Authorization", "Bearer " + token_},
               {"Dropbox-API-Arg", "{\"path\":\"" + jsonEscape(path) + "\",\"mode\":\"overwrite\",\"mute\":true}"},
               {"Content-Type", "application/octet-stream"}};
  q.body = data;
  HttpResponse r = http_.send(q);
  if (r.code == 200) return true;
  error = apiError(r);
  return false;
}

// --- Google Drive ----------------------------------------------------------

std::string GoogleDriveUploader::findId(const std::string &query, bool &ok, std::string &error) {
  HttpRequest q;
  q.method = "GET";
  q.url = "https://www.googleapis.com/drive/v3/files?spaces=drive&fields=files(id)&pageSize=1&q=" + urlEncode(query);
  q.headers = {{"Authorization", "Bearer " + token_}};
  HttpResponse r = http_.send(q);
  ok = r.code == 200;
  if (!ok) {
    error = apiError(r);
    return "";
  }
  return jsonString(r.body, "id");
}

bool GoogleDriveUploader::begin(std::string &error) {
  if (!http_.connect("https://oauth2.googleapis.com/", error)) return false;
  Form f;
  f.add("grant_type", "refresh_token")
      .add("refresh_token", s_.cloudRefreshToken)
      .add("client_id", s_.cloudClientId)
      .add("client_secret", s_.cloudClientSecret);
  if (!refreshToken(http_, "https://oauth2.googleapis.com/token", f, token_, error)) {
    http_.disconnect();
    return false;
  }

  // Find the backup folder in My Drive (one this app created), or make it.
  bool ok;
  folderId_ = findId("name='" + driveQuote(s_.cloudFolder) +
                         "' and mimeType='application/vnd.google-apps.folder' and 'root' in parents and trashed=false",
                     ok, error);
  if (!ok) {
    http_.disconnect();
    return false;
  }
  if (folderId_.empty()) {
    HttpRequest q;
    q.method = "POST";
    q.url = "https://www.googleapis.com/drive/v3/files?fields=id";
    q.headers = {{"Authorization", "Bearer " + token_}, {"Content-Type", "application/json; charset=UTF-8"}};
    q.body = "{\"name\":\"" + jsonEscape(s_.cloudFolder) + "\",\"mimeType\":\"application/vnd.google-apps.folder\"}";
    HttpResponse r = http_.send(q);
    folderId_ = r.code == 200 ? jsonString(r.body, "id") : "";
    if (folderId_.empty()) {
      error = "could not create the folder, " + apiError(r);
      http_.disconnect();
      return false;
    }
  }
  return true;
}

bool GoogleDriveUploader::put(const std::string &name, const std::string &data, std::string &error) {
  // Drive files are addressed by id, so look for an existing copy by name first.
  bool ok;
  std::string id = findId("name='" + driveQuote(name) + "' and '" + driveQuote(folderId_) +
                              "' in parents and trashed=false",
                          ok, error);
  if (!ok) return false;

  HttpRequest q;
  q.headers = {{"Authorization", "Bearer " + token_}};
  if (!id.empty()) {  // replace the content of the existing file
    q.method = "PATCH";
    q.url = "https://www.googleapis.com/upload/drive/v3/files/" + urlEncode(id) + "?uploadType=media&fields=id";
    q.headers.push_back({"Content-Type", "text/markdown; charset=utf-8"});
    q.body = data;
  } else {  // create it in the folder: metadata and content in one request
    const std::string boundary = "compuscribe-boundary-7f3a9c";
    q.method = "POST";
    q.url = "https://www.googleapis.com/upload/drive/v3/files?uploadType=multipart&fields=id";
    q.headers.push_back({"Content-Type", "multipart/related; boundary=" + boundary});
    q.body = cloudutil::driveMultipart(boundary,
                                       "{\"name\":\"" + jsonEscape(name) + "\",\"parents\":[\"" + jsonEscape(folderId_) +
                                           "\"]}",
                                       "text/markdown; charset=utf-8", data);
  }
  HttpResponse r = http_.send(q);
  if (r.code == 200) return true;
  error = apiError(r);
  return false;
}

// ---------------------------------------------------------------------------

std::unique_ptr<Uploader> makeUploader(const Settings &s, Http &h) {
  std::string p = s.provider();
  if (p == "webdav") return std::unique_ptr<Uploader>(new WebDavUploader(s, h));
  if (p == "dropbox") return std::unique_ptr<Uploader>(new DropboxUploader(s, h));
  if (p == "gdrive") return std::unique_ptr<Uploader>(new GoogleDriveUploader(s, h));
  return nullptr;
}
