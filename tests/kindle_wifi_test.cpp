// Host test for the bare system's "Wi-Fi networks" helper (KindleWifi.h,
// CPK_WIFI_CMD): hex both ways, the line rules for list, scan, add and
// forget (valid lines, hostile ones: overlong lines, more than 64 lines,
// odd-length and non-hex names, NULs and control bytes, signal out of range,
// missing or malformed last line), merging and sorting (duplicates, more
// than 30 networks), the screen's row order, how names are shown (control
// characters, bidi overrides, invalid UTF-8), the passphrase rule, the stdin
// text, wiping, and real runs: the passphrase only on stdin (never in argv
// or the environment), stdin closed after it, a helper that does not read
// its stdin, the time limit, a flood of output.
// Runs /bin/sh scripts in a fresh folder under KWT_DIR (default: $TMPDIR or
// /tmp). Works on Linux and macOS.
//   g++ -std=c++17 -Isrc tests/kindle_wifi_test.cpp -o /tmp/kwt && /tmp/kwt
#include "KindleWifi.h"

#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace kindle_wifi;

static int failures = 0;
static void expect(bool ok, const std::string& what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

static void writeFile(const std::string& path, const std::string& text, mode_t mode) {
  FILE* f = std::fopen(path.c_str(), "w");
  if (!f) {
    std::perror(path.c_str());
    std::exit(2);
  }
  std::fputs(text.c_str(), f);
  std::fclose(f);
  chmod(path.c_str(), mode);
}

static std::string readFile(const std::string& path) {
  std::string out;
  if (FILE* f = std::fopen(path.c_str(), "r")) {
    char buf[512];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
  }
  return out;
}

static std::vector<std::string> L(std::initializer_list<std::string> l) { return std::vector<std::string>(l); }

static Result judgeText(Op op, const std::string& text, int exitStatus = 0) {
  LineReader r;
  r.feed(text.data(), text.size());
  r.finish();
  return judge(op, false, exitStatus, r.lines, r.overflow);
}

int main() {
  // As simulator_main.cpp does before anything runs.
  signal(SIGPIPE, SIG_IGN);

  // --- hex -------------------------------------------------------------------------
  {
    expect(hexEncode("Home") == "486f6d65", "hex of Home, lowercase");
    expect(hexEncode(std::string("\x00\xff\x7f", 3)) == "00ff7f", "hex of NUL, 0xff, DEL");
    std::string out;
    expect(decodeSsidHex("486f6d65", out) && out == "Home", "decode lowercase");
    expect(decodeSsidHex("486F6D65", out) && out == "Home", "decode uppercase");
    expect(decodeSsidHex("00", out) && out == std::string("\0", 1), "one NUL byte decodes (shown safely later)");
    expect(decodeSsidHex(std::string(64, 'a'), out) && out.size() == 32, "64 hex digits = 32 bytes");
    out = "keep";
    expect(!decodeSsidHex(std::string(66, 'a'), out) && out == "keep", "66 hex digits (33 bytes) refused");
    expect(!decodeSsidHex("", out), "empty refused");
    expect(!decodeSsidHex("a", out), "1 hex digit refused");
    expect(!decodeSsidHex("abc", out), "odd length refused");
    expect(!decodeSsidHex("zz", out), "non-hex refused");
    expect(!decodeSsidHex("0x41", out), "0x prefix refused");
    expect(!decodeSsidHex("4 41", out), "space inside refused");
    expect(!decodeSsidHex("-1", out), "sign refused");
  }

  // --- the passphrase -----------------------------------------------------------------
  {
    expect(!passphraseOk("1234567"), "7 characters refused");
    expect(passphraseOk("12345678"), "8 characters accepted");
    expect(passphraseOk(std::string(63, 'x')), "63 characters accepted");
    expect(!passphraseOk(std::string(64, 'x')), "64 characters refused (64 hex digits are a raw key)");
    expect(passphraseOk("pass word ~!@#$%^&*()"), "spaces and symbols accepted");
    expect(!passphraseOk("caf\xc3\xa9 1234"), "non-ASCII refused");
    expect(!passphraseOk(std::string("abcd\0efgh", 9)), "NUL refused");
    expect(!passphraseOk("abcdefgh\n"), "newline refused");
    expect(!passphraseOk("abcd\tefgh"), "tab refused");
    expect(!passphraseOk(""), "empty refused for a secured network");
  }

  // --- stdin text and wiping ---------------------------------------------------------------
  {
    std::string in;
    buildAddInput("Home", "secret12", in);
    expect(in == "486f6d65\n7365637265743132\n", "add: ssid hex, passphrase hex, two lines");
    buildAddInput("Cafe", "", in);
    expect(in == "43616665\n\n", "add for an open network: empty second line");
    buildForgetInput("Home", in);
    expect(in == "486f6d65\n", "forget: one line");
    std::string pw = "hunter2hunter2hunter2";  // on the heap
    pw.erase(10);                               // leaves bytes past the end
    const char* buf = pw.data();
    const size_t cap = pw.capacity();
    secureWipe(pw);
    bool clean = pw.empty() && pw.data() == buf;
    for (size_t i = 0; i < cap && clean; ++i) clean = buf[i] == '\0';
    expect(clean, "wipe zeroes the whole buffer in place, also past the end");
    std::string sso = "short123";
    secureWipe(sso);
    expect(sso.empty(), "wipe of a short (inline) string");
  }

  // --- names on screen ------------------------------------------------------------------
  {
    expect(displayName("Home") == "Home", "plain ASCII as is");
    expect(displayName("Caf\xc3\xa9 \xe2\x98\x95") == "Caf\xc3\xa9 \xe2\x98\x95", "printable UTF-8 as is");
    expect(displayName("\xe5\xae\xb6\xe3\x81\xae") == "\xe5\xae\xb6\xe3\x81\xae", "CJK as is");
    expect(displayName(std::string("ab\0cd", 5)) == "ab?cd", "NUL becomes ?");
    expect(displayName("a\nb\rc\x1b[2J") == "a?b?c?[2J", "newline, CR, escape become ?");
    expect(displayName("x\x7fy") == "x?y", "DEL becomes ?");
    expect(displayName("x\xc2\x85y") == "x?y", "C1 control (NEL) becomes ?");
    expect(displayName("evil\xe2\x80\xaegnp.exe") == "evil?gnp.exe", "U+202E right-to-left override becomes ?");
    expect(displayName("a\xe2\x80\xaa" "b\xe2\x80\xac") == "a?b?", "U+202A embedding, U+202C pop");
    expect(displayName("a\xe2\x81\xa6" "b\xe2\x81\xa9") == "a?b?", "U+2066 isolate, U+2069 pop isolate");
    expect(displayName("a\xe2\x80\x8b" "b\xe2\x80\x8f") == "a?b?", "U+200B zero width space, U+200F RLM");
    expect(displayName("a\xe2\x80\xa8" "b\xe2\x80\xa9") == "a?b?", "U+2028 line and U+2029 paragraph separator");
    expect(displayName("\xef\xbb\xbfHome") == "?Home", "BOM becomes ?");
    expect(displayName("Ho\xc2\xadme") == "Ho?me", "soft hyphen becomes ?");
    expect(displayName("Home\xf3\xa0\x80\x81") == "Home?", "tag character becomes ?");
    expect(displayName("ab\xff") == "ab?", "invalid byte becomes ?");
    expect(displayName("ab\xc3") == "ab?", "cut-off sequence becomes ?");
    expect(displayName("\xc0\xaf") == "??", "overlong '/' refused byte by byte");
    expect(displayName("\xe0\x80\xaf") == "???", "3-byte overlong refused");
    expect(displayName("\xed\xa0\x80") == "???", "UTF-16 surrogate refused");
    expect(displayName("\xf4\x90\x80\x80") == "????", "above U+10FFFF refused");
    expect(displayName("\xef\xbf\xbf") == "?", "noncharacter U+FFFF becomes ?");
    expect(displayName("   ") == "???", "spaces only: shown as ?, never a blank row");
    expect(displayName(" a ") == " a ", "spaces around text kept");
  }

  // --- lines ---------------------------------------------------------------------------------
  {
    LineReader r;
    const std::string text = "a\nbb\n\nlast";
    r.feed(text.data(), 3);
    r.feed(text.data() + 3, text.size() - 3);
    r.finish();
    expect(r.lines == L({"a", "bb", "", "last"}) && !r.overflow, "lines split across reads, last without newline");
    LineReader longLine;
    const std::string big = std::string(129, 'x') + "\nok\n";
    longLine.feed(big.data(), big.size());
    longLine.finish();
    expect(longLine.lines.size() == 2 && longLine.lines[0] == "\n" && longLine.lines[1] == "ok",
           "129-byte line kept as invalid, next line intact");
    LineReader exact;
    const std::string fit = std::string(128, 'x') + "\n";
    exact.feed(fit.data(), fit.size());
    expect(exact.lines.size() == 1 && exact.lines[0].size() == 128, "128-byte line accepted");
    LineReader many;
    for (int i = 0; i < 70; ++i) many.feed("x\n", 2);
    expect(many.lines.size() == kMaxLines && many.overflow, "more than 64 lines: 64 kept, overflow set");
  }

  // --- list ------------------------------------------------------------------------------------
  {
    Result r = judgeText(Op::List, "saved 486f6d65\nsaved 4f6666696365\nok\n");
    expect(r.ok && r.saved == L({"Home", "Office"}), "list: two saved networks");
    r = judgeText(Op::List, "ok\n");
    expect(r.ok && r.saved.empty(), "list: none saved");
    r = judgeText(Op::List, "saved 486f6d65\nsaved 486f6d65\nsaved 486F6D65\nok\n");
    expect(r.ok && r.saved == L({"Home"}), "list: duplicates once");
    r = judgeText(Op::List,
                  "saved 486\nsaved zz\nsaved\nsaved  486f6d65\nsaved 486f6d65 \nSAVED 486f6d65\n"
                  "saved " + std::string(66, 'a') + "\nnet 486f6d65 50 open new\nsaved 4f6666696365\nok\n");
    expect(r.ok && r.saved == L({"Office"}), "list: every malformed line dropped, the good one kept");
    r = judgeText(Op::List, "saved 486f6d65\n");
    expect(!r.ok && r.reason == "failed", "list: no last line = failed");
    r = judgeText(Op::List, "saved 486f6d65\nok \n");
    expect(!r.ok && r.reason == "failed", "list: 'ok ' is not ok");
    r = judgeText(Op::List, "saved 486f6d65\nok\n", 1);
    expect(!r.ok && r.reason == "failed", "list: ok with exit 1 = failed");
    r = judgeText(Op::List, "", 0);
    expect(!r.ok && r.reason == "failed", "list: no output = failed");
  }

  // --- scan ---------------------------------------------------------------------------------------
  {
    Result r = judgeText(Op::Scan, "net 486f6d65 80 secured saved\nnet 43616665 40 open new\nok\n");
    expect(r.ok && r.networks.size() == 2 && r.networks[0].ssid == "Home" && r.networks[0].signal == 80 &&
               r.networks[0].secured && r.networks[0].saved && r.networks[1].ssid == "Cafe" &&
               !r.networks[1].secured && !r.networks[1].saved,
           "scan: two networks with their fields");
    r = judgeText(Op::Scan, "net 41 0 open new\nnet 42 100 open new\nok\n");
    expect(r.ok && r.networks.size() == 2 && r.networks[0].ssid == "B" && r.networks[1].signal == 0,
           "scan: signal 0 and 100 accepted, sorted strongest first");
    for (const char* bad : {"net 41 101 open new", "net 41 -1 open new", "net 41 +5 open new", "net 41 050 open new",
                            "net 41 5a open new", "net 41  50 open new", "net 41 50 Open new", "net 41 50 wep new",
                            "net 41 50 open known", "net 41 50 open new extra", "net 41 50 open", "net 4 50 open new",
                            "net zz 50 open new", "net 41 50 open new ", " net 41 50 open new",
                            "net\t41 50 open new", "Net 41 50 open new", "net 41 1000 open new"}) {
      r = judgeText(Op::Scan, std::string(bad) + "\nnet 43 10 open new\nok\n");
      expect(r.ok && r.networks.size() == 1 && r.networks[0].ssid == "C", std::string("scan: dropped \"") + bad + "\"");
    }
    std::string nul = std::string("net 41 50 open new\0x\n", 21) + "ok\n";
    r = judgeText(Op::Scan, nul);
    expect(r.ok && r.networks.empty(), "scan: NUL inside a line drops it");
    r = judgeText(Op::Scan, "net 41 50 open new\r\nok\n");
    expect(r.ok && r.networks.empty(), "scan: CR at the end drops it");
    r = judgeText(Op::Scan, "net 41 50 open new\nok\r\n");
    expect(!r.ok, "scan: 'ok\\r' is not ok");
    // Duplicates: strongest kept; secured wins over an open twin; saved kept.
    r = judgeText(Op::Scan, "net 486f6d65 30 secured saved\nnet 486f6d65 90 open new\nnet 486f6d65 60 secured new\nok\n");
    expect(r.ok && r.networks.size() == 1 && r.networks[0].signal == 90 && r.networks[0].secured &&
               r.networks[0].saved,
           "scan: one Home, signal 90, still secured and saved");
    // 40 networks: the 30 strongest.
    std::string forty;
    for (int i = 0; i < 40; ++i) {
      char line[64];
      std::snprintf(line, sizeof(line), "net %02x %d open new\n", 0x41 + i, i * 2);
      forty += line;
    }
    r = judgeText(Op::Scan, forty + "ok\n");
    expect(r.ok && r.networks.size() == kMaxNetworks && r.networks.front().signal == 78 &&
               r.networks.back().signal == 20,
           "scan: 40 networks, the 30 strongest kept");
    // 63 lines + ok fit; 64 lines + ok do not.
    std::string full;
    for (int i = 0; i < 63; ++i) full += "net 41 50 open new\n";
    r = judgeText(Op::Scan, full + "ok\n");
    expect(r.ok && r.networks.size() == 1, "scan: 64 lines with ok last accepted");
    r = judgeText(Op::Scan, full + "net 41 50 open new\nok\n");
    expect(!r.ok && r.reason == "failed", "scan: 65 lines = failed");
    r = judgeText(Op::Scan, "net 41 50 open new\nnet 42 60 open new\n");
    expect(!r.ok && r.reason == "failed", "scan: missing ok = failed");
    r = judgeText(Op::Scan, std::string(200, 'n') + "\nok\n");
    expect(r.ok && r.networks.empty(), "scan: overlong line dropped, ok still counts");
    r = judgeText(Op::Scan, "net 41 50 open new\n" + std::string(200, 'o') + "\n");
    expect(!r.ok, "scan: overlong last line = failed");
  }

  // --- add and forget ---------------------------------------------------------------------------------
  {
    expect(judgeText(Op::Add, "ok\n").ok, "add: ok");
    Result r = judgeText(Op::Add, "error wrong password\n", 1);
    expect(!r.ok && r.reason == "wrong password", "add: error with its reason");
    r = judgeText(Op::Add, "error wrong password\n", 0);
    expect(!r.ok && r.reason == "failed", "add: error with exit 0 = plain failed");
    r = judgeText(Op::Add, "error " + std::string(100, 'r') + "\n", 2);
    expect(!r.ok && r.reason == std::string(kMaxReason, 'r'), "add: reason cut to 60");
    r = judgeText(Op::Add, "error \x1b[2Jbad\n", 2);
    expect(!r.ok && r.reason == "failed", "add: control bytes in the reason = failed");
    r = judgeText(Op::Add, "error caf\xc3\xa9\n", 2);
    expect(!r.ok && r.reason == "failed", "add: non-ASCII reason = failed");
    r = judgeText(Op::Add, "error    \n", 2);
    expect(!r.ok && r.reason == "failed", "add: blank reason = failed");
    r = judgeText(Op::Add, "error\n", 2);
    expect(!r.ok && r.reason == "failed", "add: 'error' alone = failed");
    r = judgeText(Op::Add, "joining\nok\n");
    expect(r.ok, "add: the last line counts");
    r = judgeText(Op::Add, "ok\njoined\n");
    expect(!r.ok, "add: ok not last = failed");
    expect(judgeText(Op::Forget, "ok\n").ok, "forget: ok");
    r = judgeText(Op::Forget, "error switch Maintenance access off first\n", 1);
    expect(!r.ok && r.reason == "switch Maintenance access off first", "forget: maintenance access refusal");
    r = judge(Op::Add, true, -1, L({"ok"}), false);
    expect(!r.ok && r.reason == "timed out", "timed out: failed whatever it printed");
    r = judge(Op::Add, false, -1, {}, false);
    expect(!r.ok && r.reason == "failed", "not started: failed");
  }

  // --- rows on screen ---------------------------------------------------------------------------------
  {
    std::vector<Network> scan;
    auto net = [](const char* ssid, int signal, bool secured, bool saved) {
      Network n;
      n.ssid = ssid;
      n.signal = signal;
      n.secured = secured;
      n.saved = saved;
      return n;
    };
    scan.push_back(net("Strong", 90, true, false));
    scan.push_back(net("Home", 40, true, true));
    scan.push_back(net("Cafe", 70, false, false));
    scan.push_back(net("Office", 60, true, false));  // saved per list only
    scan.push_back(net("Cafe", 20, true, false));    // twin: stays one, secured
    const std::vector<Row> rows = buildRows(L({"Away", "Home", "Office"}), scan);
    std::vector<std::string> names;
    for (const Row& r : rows) names.push_back(r.ssid);
    expect(names == L({"Office", "Home", "Away", "Strong", "Cafe"}),
           "rows: saved in range (strongest first), saved away, then others (strongest first)");
    expect(rows[0].kind == Row::Kind::SavedInRange && rows[1].kind == Row::Kind::SavedInRange &&
               rows[2].kind == Row::Kind::SavedAway && rows[3].kind == Row::Kind::New &&
               rows[4].kind == Row::Kind::New,
           "rows: kinds");
    expect(rows[4].secured && rows[4].signal == 70, "rows: Cafe twin merged, secured, strongest signal");
    expect(buildRows({}, {}).empty(), "rows: nothing saved, nothing found");
  }

  // --- real runs -----------------------------------------------------------------------------------------
  const char* base = std::getenv("KWT_DIR");
  if (!base || !*base) base = std::getenv("TMPDIR");
  if (!base || !*base) base = "/tmp";
  std::string templ = std::string(base) + "/kwt-XXXXXX";
  if (!mkdtemp(&templ[0])) {
    std::perror("mkdtemp");
    return 2;
  }
  const std::string dir = templ;
  {
    // Records argv, the environment and stdin, then answers per command.
    const std::string helper = dir + "/wifi.sh";
    writeFile(helper,
              "#!/bin/sh\n"
              "echo \"$#|$*\" > \"" + dir + "/argv-$1\"\n"
              "env > \"" + dir + "/env-$1\"\n"
              "cat > \"" + dir + "/stdin-$1\"\n"
              "echo 'secret 192.168.1.23 MyHomeWiFi' >&2\n"
              "case \"$1\" in\n"
              "  list) echo 'saved 486f6d65'; echo ok ;;\n"
              "  scan) echo 'net 486f6d65 70 secured saved'; echo 'net 43616665 50 open new'; echo ok ;;\n"
              "  add) if grep -q '^486f6d65$' \"" + dir + "/stdin-add\"; then echo ok; else echo 'error wrong password'; exit 3; fi ;;\n"
              "  forget) echo ok ;;\n"
              "esac\n",
              0755);
    setenv("KWT_SENTINEL", "leaked", 1);
    std::string none;
    Result r = run(helper.c_str(), Op::List, none, 5000);
    expect(r.ok && r.saved == L({"Home"}), "run list: Home saved");
    expect(readFile(dir + "/stdin-list").empty(), "run list: stdin empty (/dev/null)");
    r = run(helper.c_str(), Op::Scan, none, 5000);
    expect(r.ok && r.networks.size() == 2, "run scan: two networks");

    const std::string pw = "correct horse 8";
    std::string input;
    buildAddInput("Cafe", pw, input);
    r = run(helper.c_str(), Op::Add, input, 5000);
    expect(input.empty(), "run add: stdin text wiped after the write");
    const std::string seenIn = readFile(dir + "/stdin-add");
    expect(seenIn == "43616665\n" + hexEncode(pw) + "\n", "run add: stdin exactly ssid-hex, passphrase-hex, then EOF");
    const std::string argv = readFile(dir + "/argv-add");
    const std::string env = readFile(dir + "/env-add");
    expect(argv == "1|add\n", "run add: argv is just 'add'");
    expect(env.find(pw) == std::string::npos && env.find(hexEncode(pw)) == std::string::npos &&
               argv.find(hexEncode(pw)) == std::string::npos,
           "run add: passphrase in neither argv nor the environment");
    expect(env.find("KWT_SENTINEL") == std::string::npos && env.find("PATH=/usr/sbin:/usr/bin:/sbin:/bin") !=
                                                               std::string::npos,
           "run add: environment is PATH only (plus what sh adds)");
    expect(!r.ok && r.reason == "wrong password", "run add: the helper's refusal comes back");
    buildForgetInput("Home", input);
    r = run(helper.c_str(), Op::Forget, input, 5000);
    expect(r.ok && readFile(dir + "/stdin-forget") == "486f6d65\n", "run forget: one line on stdin");
    buildAddInput("Home", "", input);
    r = run(helper.c_str(), Op::Add, input, 5000);
    expect(r.ok && readFile(dir + "/stdin-add") == "486f6d65\n\n", "run add (open): empty second line");
  }
  {
    // Exits at once without reading stdin: no SIGPIPE death, its answer counts.
    const std::string quick = dir + "/quick.sh";
    writeFile(quick, "#!/bin/sh\nexec 0<&-\necho 'error busy'\nexit 4\n", 0755);
    for (int i = 0; i < 20; ++i) {
      std::string input;
      buildAddInput("Home", "password123", input);
      const Result r = run(quick.c_str(), Op::Add, input, 5000);
      if (!(!r.ok && r.reason == "busy")) {
        expect(false, "helper that never reads stdin");
        break;
      }
      if (i == 19) expect(true, "helper that never reads stdin (20 runs): its answer, no SIGPIPE death");
    }
  }
  {
    const std::string slow = dir + "/slow.sh";
    writeFile(slow, "#!/bin/sh\nsleep 30 &\necho $! > \"" + dir + "/slow.pid\"\nsleep 30\necho ok\n", 0755);
    std::string none;
    const long t0 = kindle_maint::nowMs();
    const Result r = run(slow.c_str(), Op::Scan, none, 800);
    const long took = kindle_maint::nowMs() - t0;
    expect(!r.ok && r.reason == "timed out", "scan past its limit: timed out");
    expect(took < 4000, "stopped soon after the limit (" + std::to_string(took) + " ms)");
    usleep(300 * 1000);
    const pid_t bg = static_cast<pid_t>(std::atol(readFile(dir + "/slow.pid").c_str()));
    bool gone = bg > 0 && kill(bg, 0) != 0;
    if (!gone && bg > 0) {
      const std::string cmd = "ps -o stat= -p " + std::to_string(bg) + " 2>/dev/null | grep -q Z";
      gone = std::system(cmd.c_str()) == 0;
    }
    expect(gone, "the helper's own children were killed with it");
  }
  {
    const std::string flood = dir + "/flood.sh";
    writeFile(flood,
              "#!/bin/sh\ni=0\nwhile [ $i -lt 5000 ]; do echo 'net 41 50 open new'; i=$((i+1)); done\necho ok\n",
              0755);
    std::string none;
    const long t0 = kindle_maint::nowMs();
    const Result r = run(flood.c_str(), Op::Scan, none, 20000);
    expect(!r.ok && r.reason == "failed" && kindle_maint::nowMs() - t0 < 15000,
           "5000 lines of output: failed, not stuck");
  }
  {
    std::string input = "486f6d65\n";
    const Result r = run((dir + "/missing").c_str(), Op::Forget, input, 5000);
    expect(!r.ok && input.empty(), "missing helper: failed, stdin text still wiped");
  }

  std::system(("rm -rf '" + dir + "'").c_str());
  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
