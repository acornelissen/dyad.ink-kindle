#!/bin/sh
# Builds the fuzz harnesses (tests/fuzz/README.md) with clang's libFuzzer,
# AddressSanitizer and UndefinedBehaviorSanitizer. Run from the repo root on
# Linux (Apple clang has no libFuzzer).
#   tests/fuzz/build.sh <firmware checkout> <ArduinoJson checkout> <out dir>
set -eu
FW=$1
AJ=$2
OUT=$3
CXX=${CXX:-clang++}
mkdir -p "$OUT"
FLAGS="-std=c++17 -g -O1 -fno-omit-frame-pointer -pthread
       -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all
       -Wno-deprecated-declarations"
# tests/fuzz first: its Logging.h stands in for the firmware's.
INC="-Itests/fuzz -Isrc -I$FW/lib/FsHelpers -I$FW/lib/Utf8 -I$AJ/src"
LIBS="src/NetworkClient.cpp $FW/lib/FsHelpers/FsHelpers.cpp $FW/lib/Utf8/Utf8.cpp"
for h in http_request multipart ws_frames serve_rules; do
  # shellcheck disable=SC2086
  $CXX $FLAGS $INC "tests/fuzz/fuzz_$h.cpp" $LIBS -o "$OUT/fuzz_$h"
  echo "built $OUT/fuzz_$h"
done
