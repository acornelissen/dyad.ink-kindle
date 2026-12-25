#pragma once

#include <cstddef>
#include <cstdint>

struct CatalogDownloadProgress {
  size_t value = 0, total = 0;
  size_t fileCount, completed = 0;

  explicit CatalogDownloadProgress(size_t files = 1) : fileCount(files) {
    if (isBundle()) total = 100;
  }

  bool isBundle() const { return fileCount > 1; }
  size_t fileNumber() const { return completed < fileCount ? completed + 1 : fileCount; }

  void startFile() {
    if (!isBundle()) value = total = 0;
  }

  // The catalog supplies paths, not sizes. Each file owns one interval of
  // the bar. Without Content-Length it advances only after a successful GET.
  int update(size_t downloaded, size_t length) {
    if (!isBundle()) {
      value = downloaded;
      total = length;
      return total > 0 ? static_cast<int>(static_cast<uint64_t>(value) * 100 / total) : 0;
    }
    if (length == 0) return static_cast<int>(value);
    const uint64_t within = downloaded >= length ? 100 : static_cast<uint64_t>(downloaded) * 100 / length;
    const size_t percent = (static_cast<uint64_t>(completed) * 100 + within) / fileCount;
    // Retries must not rewind the bar. Reserve 100 for the final staged file.
    if (percent > value) value = percent >= 100 ? 99 : percent;
    return static_cast<int>(value);
  }

  void fileStaged() {
    if (!isBundle() || completed >= fileCount) return;
    ++completed;
    value = static_cast<uint64_t>(completed) * 100 / fileCount;
  }
};
