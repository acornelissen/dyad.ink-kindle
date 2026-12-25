// Compile the patched Library against CrossPoint's in-memory storage.
#include <cassert>
#include <cstdio>
#include "LibraryBuilder.h"
#include "HalStorage.h"

int main() {
  using library::isLibraryBookFile;
  assert(!isLibraryBookFile("/My Clippings.txt"));
  assert(!isLibraryBookFile("./CRASH_REPORT.txt"));
  assert(!isLibraryBookFile("/extensions/book.epub"));
  assert(!isLibraryBookFile("/system/book.epub"));
  assert(isLibraryBookFile("/documents/My Clippings.txt"));
  assert(isLibraryBookFile("/documents/crash_report.txt"));
  fake::reset();
  fake::add("/My Clippings.txt");
  fake::add("/crash_report.txt");
  fake::add("/documents/My Clippings.txt");
  fake::add("/documents/crash_report.txt");
  fake::add("/extensions/manual.txt");
  library::BuildStats stats{};
  assert(library::buildLibraryIndex("/", stats, false));
  assert(stats.books == 2);
  std::puts("Kindle library checks passed");
}
