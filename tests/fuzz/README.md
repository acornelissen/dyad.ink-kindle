# Fuzz harnesses

libFuzzer harnesses for the code that reads network input on the Kindle
(as root): the port's HTTP and WebSocket servers and the bare system's
request rules. Each harness compiles the real source file into itself (its
parsers sit in an anonymous namespace) and feeds it the fuzz input, over a
socketpair where the code reads a socket.

| Harness | What it drives | Checks besides the sanitizers |
| --- | --- | --- |
| `fuzz_http_request` | `WebServer::readClient()` then `handleClient()`: request line, headers, the rules' head check, Content-Length, body, query/urlencoded/multipart arguments, the argument check, the handlers (registered as the firmware's `RouteHandler` and WebDAV). Byte 0: bare (3 in 4) or framework. | Bare: no route outside the allowlist runs; every path a handler opens is safe (below); uploads stay inside the body; queue and body budget empty afterwards; the connection is closed (else timeout). |
| `fuzz_multipart` | `parseMultipart` (first line = Content-Type), `parseArgs`, `urlDecodeStd`. | Every part inside the body. |
| `fuzz_ws_frames` | `WebSocketsServer::serveClient()` then `loop()`: handshake, Host/Origin, frames (mask, 7/16/64-bit lengths, 1 MB cap, text, binary, ping, close, others). Byte 0: bare, and bit 2 adds a valid handshake. | Bare: every upload START the firmware would act on (its own parsing, `String::toInt` included) names a safe file in a safe folder, at most 100 MB. |
| `fuzz_serve_rules` | `KindleServeRules.h`: `pathAllowed` after the server's decoding, the delete list (`parseStringArray` against the firmware's ArduinoJson), `checkWsText`, `checkHead`, `checkArgs`, Host/Origin. Byte 0 picks which. | Whatever the rules allow is safe in the firmware's view. |

"Safe" (`fuzz::requireSafe` in `fuzz_common.h`): after the firmware's
`normalizeWebPath` (its own `FsHelpers::normalisePath`), no segment starts
with `.` (so no `.`, `..` or hidden name), no control character, and
normalising changed nothing but slashes, so nothing climbs out of the root
or the checked folder.

## Build and run

Linux with clang (Apple clang has no libFuzzer); Docker on a Mac works:

```sh
docker run --rm -v "$PWD:/src:ro" -v "$PWD/../crosspoint-reader:/fw:ro" \
  -v "$PWD/../deps/ArduinoJson:/aj:ro" -w /src silkeh/clang:19 sh -c \
  'tests/fuzz/build.sh /fw /aj /tmp/fz && tests/fuzz/run.sh /tmp/fz /tmp/fuzz-work 1200 3'
```

`build.sh <firmware> <ArduinoJson> <out>` builds the four binaries;
`run.sh <binaries> <work> <seconds> [workers]` runs them at once on a copy
of `corpus/<name>/` with its `*.dict`, `-timeout=1` (a hang is an input
that takes over a second) and `-rss_limit_mb=2048`, and exits 1 if any
found something; the input and log are in `<work>/<name>/`. Reproduce one
with `<out>/fuzz_<name> <input>`. A finding becomes a unit test in the
repo's own tests (`kindle_serve_rules_test`, `kindle_serve_server_test`)
before the fix.

CI runs each harness for 30 s (`.github/workflows/build.yml`, pinned image);
long runs stay manual.

Not covered: timing (the 10 s header deadline, a slow body dribbled into
the single accept thread, many connections at once), and the firmware's
handlers themselves beyond the paths they open.
