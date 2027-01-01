// SPDX-License-Identifier: AGPL-3.0-only
#include "files.h"

#include <dirent.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <memory>

namespace openpcomm::dos {

namespace {

/// Closes a file at the end of its use.
struct Closer {
  void operator()(std::FILE* file) const { std::fclose(file); }
  void operator()(DIR* directory) const { closedir(directory); }
};

}  // namespace

std::optional<std::string> read_file(const std::string& path) {
  const std::unique_ptr<std::FILE, Closer> file(std::fopen(path.c_str(), "rb"));
  if (!file) {
    return std::nullopt;
  }
  std::string out;
  char buffer[4096];
  while (const std::size_t count = std::fread(buffer, 1, sizeof buffer, file.get())) {
    out.append(buffer, count);
  }
  return std::ferror(file.get()) != 0 ? std::nullopt : std::optional(std::move(out));
}

bool write_file(const std::string& path, const std::string& content) {
  std::FILE* file = std::fopen(path.c_str(), "wb");
  if (file == nullptr) {
    return false;
  }
  const bool written = std::fwrite(content.data(), 1, content.size(), file) == content.size();
  // A full disk can show only when the file closes.
  return std::fclose(file) == 0 && written;
}

bool has_extension(const std::string& name, const std::string& extension) {
  return name.size() >= extension.size() &&
         std::equal(extension.rbegin(), extension.rend(), name.rbegin(), [](unsigned char a, unsigned char b) {
           return std::toupper(a) == std::toupper(b);
         });
}

std::vector<std::string> list_files(const std::string& folder, const std::string& extension) {
  std::vector<std::string> out;
  const std::unique_ptr<DIR, Closer> directory(opendir(folder.c_str()));
  while (const dirent* entry = directory ? readdir(directory.get()) : nullptr) {
    if (has_extension(entry->d_name, extension)) {
      out.emplace_back(entry->d_name);
    }
  }
  std::ranges::sort(out);
  return out;
}

std::string file_title(const std::string& path) {
  const std::size_t separator = path.find_last_of("\\/:");
  const std::string name = separator == std::string::npos ? path : path.substr(separator + 1);
  const std::size_t dot = name.rfind('.');
  return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

}  // namespace openpcomm::dos
