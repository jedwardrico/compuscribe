// PC helper for test/fat_test.py: build a FAT image from a folder, or list/extract one.
//   fat_tool build <image> <folder>      every regular file in the folder, sorted by name
//   fat_tool read  <image> <folder>      the root-folder files of the image into the folder
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "fat_image.h"

namespace fs = std::filesystem;

int main(int argc, char **argv) {
  if (argc != 4) return 2;
  const uint32_t sectors = 8192;
  std::vector<uint8_t> disk((size_t)sectors * fat::SECTOR);
  std::string err;
  if (!strcmp(argv[1], "build")) {
    std::vector<fat::File> files;
    for (auto &e : fs::directory_iterator(argv[3])) {
      if (!e.is_regular_file()) continue;
      fat::File f;
      f.name = e.path().filename().string();
      std::ifstream in(e.path(), std::ios::binary);
      std::stringstream ss; ss << in.rdbuf(); f.data = ss.str();
      files.push_back(std::move(f));
    }
    std::sort(files.begin(), files.end(), [](auto &a, auto &b) { return a.name < b.name; });
    if (!fat::build(disk.data(), sectors, files, err)) { printf("ERR %s\n", err.c_str()); return 1; }
    std::ofstream(argv[2], std::ios::binary).write((const char *)disk.data(), disk.size());
    return 0;
  }
  std::ifstream in(argv[2], std::ios::binary);
  in.read((char *)disk.data(), disk.size());
  std::vector<fat::File> files;
  if (!fat::readRoot(disk.data(), sectors, files, err)) { printf("ERR %s\n", err.c_str()); return 1; }
  fs::create_directories(argv[3]);
  for (auto &f : files) std::ofstream(fs::path(argv[3]) / f.name, std::ios::binary) << f.data;
  return 0;
}
