#!/bin/sh
set -eu
fw=${1:?usage: sh tests/kindle_library_test.sh <firmware checkout>}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
lib=build/fw/lib
g++ -std=c++20 -I"$fw/test/library_builder/stubs" -I"$lib/FsHelpers" -I"$lib/LibraryIndex" \
  -I"$lib/Serialization" -I"$lib/Utf8" tests/kindle_library_test.cpp "$lib/LibraryIndex/LibraryBuilder.cpp" \
  "$lib/LibraryIndex/LibraryIndexFile.cpp" "$lib/LibraryIndex/LibraryFormat.cpp" "$lib/LibraryIndex/LibraryText.cpp" \
  "$lib/Utf8/Utf8.cpp" -o "$out/library"
"$out/library"
