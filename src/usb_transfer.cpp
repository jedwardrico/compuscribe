#include "usb_transfer.h"

#include <algorithm>
#include <vector>

static const size_t MAX_LINE = 200;

bool UsbTransfer::validName(const std::string &name) {
  if (name.size() < 4 || name.compare(name.size() - 3, 3, ".md") != 0) return false;
  std::string base = name.substr(0, name.size() - 3);
  return !base.empty() && DocStore::sanitizeName(base) == base;
}

void UsbTransfer::feed(const uint8_t *data, size_t n, std::string &out) {
  size_t i = 0;
  while (i < n && !finished_) {
    if (inPut_) {
      size_t take = std::min(n - i, putSize_ - putData_.size());
      size_t before = putData_.size();
      putData_.append((const char *)data + i, take);
      i += take;
      out.append(putData_.size() / BLOCK - before / BLOCK, '+');
      if (putData_.size() == putSize_) {
        inPut_ = false;
        finishPut(out);
      }
      continue;
    }
    char c = (char)data[i++];
    if (c != '\n') {
      if (skipLine_) continue;
      if (line_.size() >= MAX_LINE) {
        skipLine_ = true;
        line_.clear();
      } else {
        line_ += c;
      }
      continue;
    }
    if (skipLine_) out += "ERR line too long\n";
    else command(line_, out);
    skipLine_ = false;
    line_.clear();
  }
}

void UsbTransfer::command(const std::string &raw, std::string &out) {
  std::string line = raw;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line.empty()) return;  // the PC sends a blank line first to resync
  size_t sp = line.find(' ');
  std::string cmd = line.substr(0, sp);
  std::string arg = sp == std::string::npos ? "" : line.substr(sp + 1);

  if (cmd == "HELLO") {
    out += "CSCRIBE 1\n";
  } else if (cmd == "LIST") {
    std::vector<std::pair<std::string, size_t>> files;
    for (auto &e : fs_.listDir("/documents")) {
      if (!validName(e.name)) continue;
      std::string data;
      fs_.readFile("/documents/" + e.name, data);
      files.push_back({e.name, data.size()});
    }
    std::sort(files.begin(), files.end());
    out += "OK " + std::to_string(files.size()) + "\n";
    for (auto &f : files) out += std::to_string(f.second) + "\t" + f.first + "\n";
  } else if (cmd == "GET") {
    std::string data;
    if (!validName(arg)) out += "ERR bad name\n";
    else if (!fs_.readFile("/documents/" + arg, data)) out += "ERR no such file\n";
    else if (data.size() > MAX_FILE) out += "ERR file too big\n";
    else out += "OK " + std::to_string(data.size()) + "\n" + data;
  } else if (cmd == "PUT") {
    size_t sp2 = arg.find(' ');
    std::string sizeStr = arg.substr(0, sp2);
    std::string name = sp2 == std::string::npos ? "" : arg.substr(sp2 + 1);
    bool digits = !sizeStr.empty() && sizeStr.size() <= 9 &&
                  std::all_of(sizeStr.begin(), sizeStr.end(), [](char ch) { return ch >= '0' && ch <= '9'; });
    if (!digits || !validName(name)) {
      out += "ERR bad command\n";
    } else if (std::stoul(sizeStr) > MAX_FILE) {
      out += "ERR file too big\n";
    } else {
      putSize_ = std::stoul(sizeStr);
      putName_ = name;
      putData_.clear();
      out += "GO\n";
      if (putSize_ == 0) finishPut(out);
      else inPut_ = true;
    }
  } else if (cmd == "DEL") {
    if (!validName(arg)) out += "ERR bad name\n";
    else if (!fs_.exists("/documents/" + arg)) out += "ERR no such file\n";
    else {
      docs_.removeDoc(arg.substr(0, arg.size() - 3));
      changed_ = true;
      out += "OK\n";
    }
  } else if (cmd == "BYE") {
    finished_ = true;
    out += "OK\n";
  } else {
    out += "ERR unknown command\n";
  }
}

void UsbTransfer::finishPut(std::string &out) {
  // Windows editors save CRLF; the board's documents use plain newlines.
  std::string clean;
  clean.reserve(putData_.size());
  for (size_t i = 0; i < putData_.size(); i++)
    if (!(putData_[i] == '\r' && i + 1 < putData_.size() && putData_[i + 1] == '\n')) clean += putData_[i];
  putData_.clear();
  if (docs_.importDoc(putName_.substr(0, putName_.size() - 3), clean)) {
    changed_ = true;
    out += "OK\n";
  } else {
    out += "ERR write failed (disk full?)\n";
  }
}
