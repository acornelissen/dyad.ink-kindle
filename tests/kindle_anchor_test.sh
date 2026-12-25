#!/bin/sh
set -eu
fw=${1:?usage: sh tests/kindle_anchor_test.sh <firmware checkout>}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for c in xmlparse xmlrole xmltok; do
  cc -c -funsigned-char -DXML_CONTEXT_BYTES=1024 -DXML_GE=0 -I"$fw/lib/expat" "$fw/lib/expat/$c.c" -o "$out/$c.o"
done
g++ -std=c++17 -funsigned-char -DXML_CONTEXT_BYTES=1024 -DXML_GE=0 -Isrc -Itests/serve_stub \
  -I"$fw/lib/Epub" -I"$fw/lib/XmlParserUtils" -I"$fw/lib/Utf8" -I"$fw/lib/expat" \
  tests/kindle_anchor_test.cpp src/KindleAnchorTextOffset.cpp src/HalStorage.cpp src/KindlePrivacy.cpp \
  "$fw/lib/Epub/Epub/htmlEntities.cpp" "$fw/lib/Utf8/Utf8.cpp" "$out"/*.o -o "$out/anchor"
"$out/anchor"
