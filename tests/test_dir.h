// A fresh folder for a host test's files: <base>/<prefix>-XXXXXX, where base
// is the environment variable `override` if set, else $TMPDIR, else /tmp.
// Removed when the test ends, unless `keep` is set (a failed run keeps it to
// look at and prints where). Never in the working folder, so a run from the
// repo leaves nothing behind.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

struct TestDir {
  std::string path;  // empty if the folder could not be made
  bool keep = false;

  TestDir(const char* prefix, const char* override) {
    const char* base = std::getenv(override);
    if (!base || !*base) base = std::getenv("TMPDIR");
    if (!base || !*base) base = "/tmp";
    std::string dir = std::string(base) + "/" + prefix + "-XXXXXX";
    if (mkdtemp(&dir[0]))
      path = dir;
    else
      std::perror("mkdtemp");
  }

  ~TestDir() {
    if (path.empty()) return;
    if (keep) {
      std::printf("kept %s\n", path.c_str());
      return;
    }
    std::error_code ec;  // remove_all removes symlinks, never what they name
    std::filesystem::remove_all(path, ec);
  }

  TestDir(const TestDir&) = delete;
  TestDir& operator=(const TestDir&) = delete;
};
