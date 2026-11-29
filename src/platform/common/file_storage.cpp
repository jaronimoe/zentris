#include "platform/common/file_storage.h"

#include <cstdio>
#include <utility>

#include <unistd.h>

namespace zentris {

FileStorage::FileStorage(std::string path) : path_(std::move(path)) {
  std::FILE* f = std::fopen(path_.c_str(), "r");
  if (!f) return;
  char line[128];
  for (int m = 0; m < kModeCount && std::fgets(line, sizeof(line), f); ++m) {
    unsigned long v[4] = {};
    std::sscanf(line, "%lu %lu %lu %lu", &v[0], &v[1], &v[2], &v[3]);
    records_[m] = {static_cast<uint32_t>(v[0]), static_cast<uint32_t>(v[1]),
                   static_cast<uint32_t>(v[2]), static_cast<uint32_t>(v[3])};
  }
  std::fclose(f);
}

Records FileStorage::load_records(int mode) {
  return mode >= 0 && mode < kModeCount ? records_[mode] : Records{};
}

void FileStorage::save_records(int mode, const Records& records) {
  if (mode < 0 || mode >= kModeCount) return;
  records_[mode] = records;

  const std::string tmp = path_ + ".tmp";
  std::FILE* f = std::fopen(tmp.c_str(), "w");
  if (!f) return;
  for (const Records& r : records_)
    std::fprintf(f, "%u %u %u %u\n", r.score, r.lines, r.level, r.streak);
  const bool ok = std::fflush(f) == 0 && fsync(fileno(f)) == 0;
  std::fclose(f);
  if (ok) std::rename(tmp.c_str(), path_.c_str());
}

}  // namespace zentris
