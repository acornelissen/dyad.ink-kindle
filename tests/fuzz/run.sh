#!/bin/sh
# Runs the four fuzz harnesses at once, each for <seconds>, on a working copy
# of its seed corpus (tests/fuzz/README.md). Exit status 1 if any of them
# found something (crash, sanitizer report, leak, timeout, out-of-memory,
# broken property); the input is in <work>/<name>/.
#   tests/fuzz/run.sh <built harnesses> <work dir> <seconds> [workers per harness]
set -eu
BIN=$1
WORK=$2
SECONDS_EACH=$3
WORKERS=${4:-1}
HERE=$(dirname "$0")
# libFuzzer runs each input in this process: 100 MB uploads are refused by
# Content-Length before a byte is read, so 2 GB is ample.
export ASAN_OPTIONS=quarantine_size_mb=64:detect_leaks=1
export UBSAN_OPTIONS=print_stacktrace=1
run() {
  name=$1
  dict=$2
  max=$3
  mkdir -p "$WORK/$name/corpus"
  cp "$HERE/corpus/$name/"* "$WORK/$name/corpus/"
  set -- -max_total_time="$SECONDS_EACH" -timeout=1 -rss_limit_mb=2048 -max_len="$max" \
    -dict="$HERE/$dict" -artifact_prefix="$WORK/$name/"
  [ "$WORKERS" -gt 1 ] && set -- "$@" -fork="$WORKERS"
  if "$BIN/fuzz_$name" "$@" "$WORK/$name/corpus" > "$WORK/$name/log.txt" 2>&1; then
    echo "$name: $(grep -E '^#[0-9]+.*(DONE|cov:)' "$WORK/$name/log.txt" | tail -1)"
  else
    echo "$name: FOUND SOMETHING (see $WORK/$name/log.txt)"
    tail -n 40 "$WORK/$name/log.txt"
    return 1
  fi
}
status=0
run http_request http.dict 65536 & p1=$!
run multipart http.dict 65536 & p2=$!
run ws_frames ws.dict 65536 & p3=$!
run serve_rules rules.dict 4096 & p4=$!
for p in $p1 $p2 $p3 $p4; do wait "$p" || status=1; done
exit $status
