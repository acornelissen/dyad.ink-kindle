#!/bin/sh
# The tests copied unchanged from dyad.ink, run through tests/gtest/gtest.h.
# sh tests/dyadink/run.sh <firmware checkout>   (e.g. ../crosspoint-reader)
# The search tests build against the firmware's expat, Utf8 and HTML
# entities, and its stub headers for host tests. -funsigned-char matches
# the Kindle's ARM ABI.
set -eu
fw=${1:?usage: sh tests/dyadink/run.sh <firmware checkout>}
here=$(cd "$(dirname "$0")/../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cd "$here"

cxx="g++ -std=c++17 -Wall -funsigned-char -Itests -DMINI_GTEST_MAIN"
defs="-DXML_CONTEXT_BYTES=0 -DXML_GE=0"
inc="-I$fw/test/koreader_xpath_resolver/stubs -Idyadink/lib/Epub -Idyadink/lib/Epub/Epub -I$fw/lib/Epub \
-I$fw/lib/Epub/Epub -I$fw/lib/Utf8 -I$fw/lib/XmlParserUtils -I$fw/lib/expat"

$cxx -Isrc tests/dyadink/JumpBackTest.cpp -o "$out/jump_back"
$cxx -Isrc tests/dyadink/BookSearchTest.cpp -o "$out/book_search"
$cxx -Isrc/dyadink tests/dyadink/PageTurnTest.cpp -o "$out/page_turn"
$cxx -Isrc tests/dyadink/ReadingPaceTest.cpp -o "$out/reading_pace"
$cxx -Isrc tests/dyadink/SpreadStatusTest.cpp -o "$out/spread_status"
$cxx -Idyadink/src -I"$fw/src" -I"$fw/src/util" -I"$fw/lib/Epub" -I"$fw/lib/Utf8" tests/dyadink/NoteTextTest.cpp \
  dyadink/src/dyadink/NoteText.cpp "$fw/src/util/HtmlToPlainText.cpp" "$fw/lib/Epub/Epub/htmlEntities.cpp" \
  -o "$out/note_text"
$cxx $defs $inc tests/dyadink/PhraseMatcherTest.cpp dyadink/lib/Epub/Epub/PhraseMatcher.cpp \
  "$fw/lib/Utf8/Utf8.cpp" -o "$out/phrase_matcher"
for c in xmlparse xmlrole xmltok; do
  cc -c -funsigned-char $defs -I"$fw/lib/expat" "$fw/lib/expat/$c.c" -o "$out/$c.o"
done
$cxx $defs $inc tests/dyadink/VisibleTextScannerTest.cpp dyadink/lib/Epub/Epub/VisibleTextScanner.cpp \
  dyadink/lib/Epub/Epub/PhraseMatcher.cpp "$fw/lib/Epub/Epub/htmlEntities.cpp" "$fw/lib/Utf8/Utf8.cpp" \
  "$out/xmlparse.o" "$out/xmlrole.o" "$out/xmltok.o" -o "$out/visible_text_scanner"

# Home (src/KindleHome*): the last line, the reading log and the pet. The pet
# tests include "../../ulp/pet.h" (dyad.ink's layout): they are compiled
# from $out/t/p/, with $out/ulp linked to src/dyadink, where pet.h is here.
$cxx -Isrc tests/dyadink/LastLineTest.cpp src/dyadink/LastLine.cpp -o "$out/last_line"
$cxx -Isrc tests/dyadink/ReadingLogTest.cpp -o "$out/reading_log"
mkdir -p "$out/t/p"
ln -s "$here/src/dyadink" "$out/ulp"
cc -c -Wall -funsigned-char src/dyadink/pet.c -o "$out/pet.o"
for p in pet pet_stats pet_facing pet_floor home_pet; do
  src=$(echo "$p" | awk -F_ '{for (i = 1; i <= NF; i++) printf "%s%s", toupper(substr($i, 1, 1)), substr($i, 2)}')Test
  cp "tests/dyadink/$src.cpp" "$out/t/p/$src.cpp"
  $cxx -I"$here/tests" -Isrc "$out/t/p/$src.cpp" "$out/pet.o" -o "$out/$p"
done

$cxx -Idyadink/src/activities tests/dyadink/BundleProgressTest.cpp -o "$out/bundle_progress"

for t in bundle_progress jump_back book_search page_turn reading_pace spread_status note_text phrase_matcher visible_text_scanner \
  last_line reading_log pet pet_stats pet_facing pet_floor home_pet; do
  printf '%s: ' "$t"
  "$out/$t"
done
