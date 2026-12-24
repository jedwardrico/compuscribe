// Uploaders for the supported cloud services. All pure C++ on top of the Http
// interface (cloud_http.h), tested on a PC against a fake server.
//
//   webdav   Nextcloud, ownCloud, Synology, Box, pCloud ... (user + app password)
//   dropbox  Dropbox API, OAuth refresh token (scope files.content.write)
//   gdrive   Google Drive API, OAuth refresh token (scope drive.file: the app only
//            sees files it created itself)
//
// For dropbox and gdrive, get the refresh token once on a PC with tools/cloud_auth.py.
#pragma once

#include <memory>

#include "cloud_http.h"
#include "cloud_sync.h"
#include "settings.h"

class WebDavUploader : public Uploader {
 public:
  WebDavUploader(const Settings &s, Http &h) : s_(s), http_(h) {}
  bool begin(std::string &error) override;
  bool put(const std::string &name, const std::string &data, std::string &error) override;
  void end() override { http_.disconnect(); }
 private:
  const Settings &s_;
  Http &http_;
  std::string base_;
};

class DropboxUploader : public Uploader {
 public:
  DropboxUploader(const Settings &s, Http &h) : s_(s), http_(h) {}
  bool begin(std::string &error) override;
  bool put(const std::string &name, const std::string &data, std::string &error) override;
  void end() override { http_.disconnect(); }
 private:
  const Settings &s_;
  Http &http_;
  std::string token_;
};

class GoogleDriveUploader : public Uploader {
 public:
  GoogleDriveUploader(const Settings &s, Http &h) : s_(s), http_(h) {}
  bool begin(std::string &error) override;
  bool put(const std::string &name, const std::string &data, std::string &error) override;
  void end() override { http_.disconnect(); }
 private:
  // GET a files query; returns the first id, "" if none; sets ok=false on a failed request
  std::string findId(const std::string &query, bool &ok, std::string &error);
  const Settings &s_;
  Http &http_;
  std::string token_, folderId_;
};

// The uploader for settings.provider(), or null if none is set up.
std::unique_ptr<Uploader> makeUploader(const Settings &s, Http &h);
