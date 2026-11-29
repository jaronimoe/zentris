#pragma once

#include <string>

#include "core/game.h"
#include "core/storage.h"

namespace zentris {

// Keeps the records in a text file, one line per game mode: score lines level streak.
// Older files with just a score per line still load; the other records start at 0.
// Saves go to "<path>.tmp" first and replace the file once flushed to disk, so a power cut
// mid-save keeps the old records (the Miyoo Mini can be switched off at any moment).
class FileStorage : public Storage {
 public:
  explicit FileStorage(std::string path);

  Records load_records(int mode) override;
  void save_records(int mode, const Records& records) override;

 private:
  std::string path_;
  Records records_[kModeCount];
};

}  // namespace zentris
