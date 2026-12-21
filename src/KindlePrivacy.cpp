#include "KindlePrivacy.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <strings.h>
#include <regex>
#include <utility>
#include <vector>

namespace kindle_privacy {
namespace {

// What a line contains, found by cheap scans before any regex runs. A rule
// runs only on a line with all of its `needs`; each one is something the
// rule cannot match without, so no line that needs scrubbing skips a rule.
enum Hint : unsigned {
  kWords = 1,   // one of the network words, "://", 3 dots or 5 colons
  kQuery = 2,   // '=' and one of ? & # (a query or fragment)
  kHex = 4,     // 32 hex digits in a row
  kNamed = 8,   // a message that ends in a book's name (kNamedWords)
  kQuote = 16,  // '"' (a JSON dump)
  kPath = 32,   // a '/' where a storage path can start
  kExt = 64,    // a book file extension
};

struct Rule {
  std::regex pattern;
  const char* replacement;
  unsigned needs;
};

// File extensions of books (FsHelpers, LibraryBuilder, WebDAV, OPDS), as a
// capture group.
constexpr const char* kBookExt = "(epub|kepub|xtch|xtc|txt|md|pdf|fb2|mobi|azw3|azw|kfx|cbz|cbr|djvu)";

// Where a storage path starts (group 1: the character before it), and the
// top-level names that are not books: hidden folders (/.crosspoint caches,
// keyed by a hash of the path), KOReader XPaths (/body/DocFragment[3]/...),
// the firmware's own folders and files, web routes and system folders.
// Everything else under the storage root can be a book or an author folder.
constexpr const char* kPathStart =
    R"((^|[\s'"(=:,\[])/(?!\.|(?:body|api|assets|js|usr|bin|sbin|etc|sys|proc|dev|var|run|lib)/|)"
    R"((?:fonts|dictionaries|plugins|plugins-run|plugin|download|upload|files|delete|mkdir|move|rename|settings|)"
    R"(events\.jsonl|My Clippings\.txt|Vocabulary\.txt|fonts_manifest\.tmp|sleep[\w.-]*)(?![^/?\s'"),:])))";

// One character of a storage path: none of FAT's reserved characters, and
// not the " -> " that separates two paths in a move or rename line.
constexpr const char* kPathRun = R"((?:(?! -> )[^:*?"<>|\\\r\n]))";

// Each rule matches a value the firmware logs (see the log calls in
// WifiSelectionActivity, CrossPointWebServer(Activity), WifiCredentialStore,
// main.cpp's sleep sync, KOReaderCredentialStore, LcpDevice, HttpDownloader,
// OpdsBookBrowserActivity, OpdsClient, OpdsServerStore).
const std::vector<Rule>& rules() {
  static const std::vector<Rule> r = [] {
    const auto e = std::regex::ECMAScript | std::regex::optimize;
    std::vector<Rule> v;
    v.push_back({std::regex(R"(\b(\d{1,3}\.){3}\d{1,3}\b)", e), "<ip>", kWords});
    v.push_back({std::regex(R"(([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2})", e), "<mac>", kWords});
    v.push_back({std::regex(R"(\(SSID: [^)]*\))", e), "(SSID: <network>)", kWords});
    v.push_back({std::regex(R"(\] SSID: .*$)", e), "] SSID: <network>", kWords});
    v.push_back({std::regex(R"((Added Wi-Fi network: |Attempting saved network: |Saved network failed: |)"
                            R"(Added credentials for: |Updated credentials for: |Removed credentials for: |)"
                            R"(\[SLP\] Joining ).*$)",
                            e),
                 "$1<network>", kWords});
    v.push_back({std::regex(R"(Join of .*( timed out))", e), "Join of <network>$1", kWords});
    v.push_back({std::regex(R"((Using saved password for (hidden network )?)[^,]*)", e), "$1<network>", kWords});
    v.push_back({std::regex(R"((password for )[^(]*( \())", e), "$1<network>$2", kWords});
    v.push_back({std::regex(R"((oversized password for )[^(]*$)", e), "$1<network>", kWords});
    v.push_back({std::regex(R"((https?://)[^ /]*(\.local))", e), "$1<host>$2", kWords});
    v.push_back({std::regex(R"((://)[^/@ ]*@)", e), "$1<user>@", kWords});
    // Logins and tokens in a query or fragment (OAuth: access_token,
    // refresh_token, id_token, code; Calibre-Web and others: api_key), and
    // book names in one (OPDS searches; the file transfer's path arguments).
    v.push_back({std::regex(R"(([?&#](token|access_token|refresh_token|id_token|code|key|apikey|api_key|password|)"
                            R"(pass|auth|user|username|email|q|query|search|term|title|author|path|paths|file|)"
                            R"(filename|name|dest)=)[^&# ]*)",
                            e),
                 "$1<redacted>", kQuery});
    v.push_back({std::regex(R"((credentials for user: ).*$)", e), "$1<user>", kWords});
    // KOReaderCredentialStore logs the sync server as typed (maybe no scheme).
    v.push_back({std::regex(R"((Set server URL: ).*$)", e), "$1<server>", kWords});
    v.push_back({std::regex(R"((Enrolled as ).*$)", e), "$1<id>", kWords});
    // OpdsBookBrowserActivity logs the catalogue URL as typed (maybe no
    // scheme) when its tokens cannot be saved; HttpDownloader a URL it
    // cannot parse.
    v.push_back({std::regex(R"((Failed to persist OPDS tokens for ).*$)", e), "$1<server>", kWords});
    v.push_back({std::regex(R"((bad URL: ).*$)", e), "$1<url>", kWords});
    // Host names in URLs (an OPDS catalogue or sync server can be a home
    // server); after the user and .local rules, so "<user>@" stays.
    v.push_back({std::regex(R"(([A-Za-z][A-Za-z0-9+.-]*://(<user>@)?)[^/?#\s<>]+)", e), "$1<host>", kWords});
    // OPDS catalog names are typed by the user ("Jane's library").
    v.push_back(
        {std::regex(R"(((Added|Updated|Removed) server: |Added new OPDS server: ).*$)", e), "$1<server>", kWords});

    // Books: no file name, folder, title, author or document hash of a book
    // (crosspoint.log goes into public bug reports). The firmware logs book
    // paths in many places (Epub, Txt, Xtc, ZipFile, BookKey, reader, file
    // browser, web and WebDAV transfer, OPDS and plugin downloads, library
    // index, clippings), so these rules work on the shape of a value, not on
    // one message each. Lines are cut at 255 bytes (logPrintf), so a path or
    // a JSON body can end without its extension or closing quote.
    const auto ei = e | std::regex::icase;
    // KOReader document ids: MD5 of the file name or of parts of the file
    // (KOReaderDocumentId), in sync URLs, request bodies and "doc=" lines.
    v.push_back({std::regex(R"(\b[0-9A-Fa-f]{32}\b)", e), "<doc>", kHex});
    // Values that run to the end of the line: XTC metadata, library rows,
    // upload and rename names (maybe without an extension), WebSocket
    // upload commands ("START:<name>:<size>:<folder>").
    v.push_back({std::regex(R"((\] (Title|Author): | title=|folder name: |unsafe filename: |file entry JSON for |)"
                            R"(rename target: |filename rejected: |invalid filename ').*$)",
                            e),
                 "$1<book>", kNamed});
    v.push_back({std::regex(R"((Text from client \d+: ).*$)", e), "$1<message>", kNamed});
    // KOReader sync request body: the whole metadata object (file name,
    // title, authors, ISBN, series and any extra keys), then the same keys
    // anywhere else in a JSON dump.
    v.push_back({std::regex(R"(("metadata":)\{(?:"(?:[^"\\]|\\.)*(?:"|$)|[^"}])*(?:\}|$))", e), "$1\"<book>\"",
                 kQuote});
    v.push_back(
        {std::regex(R"re(("(?:filename|title|authors?|series|isbn|asin|path)"\s*:\s*")(?:[^"\\]|\\.)*("|$))re", e),
         "$1<book>$2", kQuote});
    // A URL path to a book file (OPDS acquisition links can carry author
    // and title); after the host rule.
    v.push_back({std::regex(std::string(R"((://(?:<user>@)?<host>)/[^\s?#]*\.)") + kBookExt + R"((?![A-Za-z0-9_-]))",
                            ei),
                 "$1/<path>.$2", kWords | kExt});
    // Storage paths ("/Books/Wilde, Oscar/Dorian Gray.epub"). Folder names
    // can be personal too (an author), so the whole path goes. A path starts
    // after a space, quote, bracket, '=', ':' or ','; it cannot hold a FAT
    // reserved character (: * ? " < > | \), which ends it. Book files keep
    // their extension and sidecar suffix (".epub.key").
    v.push_back({std::regex(std::string(kPathStart) + kPathRun + R"(*?\.)" + kBookExt +
                                R"(((?:\.[A-Za-z0-9_-]+)*)(?![A-Za-z0-9_-]))",
                            ei),
                 "$1<path>.$2$3", kPath | kExt});
    // Any other storage path (a folder, or a book path cut at 255 bytes):
    // up to a reserved character, " -> ", or a known tail of the message.
    v.push_back({std::regex(std::string(kPathStart) + R"((?=[^:*?"<>|\\\s/]))" + kPathRun +
                                R"(*?(?= -> |[:*?"<>|\\]|(?: depth=\d+| \((?:overwrite=\d+|dummy|non-fatal)\)| at \d+|)"
                                R"(, using SD root)?$))",
                            ei),
                 "$1<path>", kPath});
    // A bare book file name ("Dorian Gray.epub") after ':' or a quote.
    v.push_back({std::regex(std::string(R"((: ?|['"])[^/:*?"<>|\\\r\n]+?\.)") + kBookExt +
                                R"(((?:\.[A-Za-z0-9_-]+)*)(?![A-Za-z0-9_-]))",
                            ei),
                 "$1<book>.$2$3", kExt});
    return v;
  }();
  return r;
}

bool isHex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool isWordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// A '/' where kPathStart can begin a path.
bool hasPathStart(const std::string& line) {
  static const char kBefore[] = " \t\r\n\v\f'\"(=:,[";
  for (size_t i = 0; i < line.size(); ++i)
    if (line[i] == '/' && (i == 0 || std::memchr(kBefore, line[i - 1], sizeof kBefore - 1))) return true;
  return false;
}

// 32 hex digits in a row (a KOReader document id).
bool hasHexRun(const std::string& line) {
  size_t run = 0;
  for (char c : line) {
    run = isHex(c) ? run + 1 : 0;
    if (run == 32) return true;
  }
  return false;
}

// ".<book extension>" not followed by a letter or digit (kBookExt).
bool hasBookExtension(const std::string& line) {
  static const char* const kExts[] = {"epub", "kepub", "xtch", "xtc", "txt", "md", "pdf", "fb2", "mobi", "azw3",
                                      "azw", "kfx", "cbz", "cbr", "djvu"};
  for (size_t dot = line.find('.'); dot != std::string::npos; dot = line.find('.', dot + 1)) {
    size_t end = dot + 1;
    while (end < line.size() && isWordChar(line[end])) ++end;
    const size_t len = end - dot - 1;
    for (const char* x : kExts)
      if (std::strlen(x) == len && strncasecmp(line.c_str() + dot + 1, x, len) == 0) return true;
  }
  return false;
}

// Message texts the named-value rules look for.
constexpr const char* kNamedWords[] = {"Title: ",           "Author: ",         "title=",
                                       "folder name: ",     "unsafe filename: ", "file entry JSON for ",
                                       "rename target: ",   "filename rejected: ", "invalid filename '",
                                       "Text from client "};

// Cheap scans first: most lines (rendering, layout) have no hint at all, so
// they skip the regexes; the others run only the rules they can match.
unsigned hints(const std::string& line) {
  static const char* const kWordList[] = {"SSID", "network", "password", "credentials", "Joining", "Join of",
                                          "Enrolled", "://", "server: ", "server URL: ", "tokens for ", "bad URL: "};
  unsigned h = 0;
  for (const char* w : kWordList)
    if (line.find(w) != std::string::npos) h |= kWords;
  if (std::count(line.begin(), line.end(), '.') >= 3) h |= kWords;  // an IPv4 address
  if (std::count(line.begin(), line.end(), ':') >= 5) h |= kWords;  // a MAC address
  if (line.find('=') != std::string::npos && line.find_first_of("?&#") != std::string::npos) h |= kQuery;
  if (hasHexRun(line)) h |= kHex;
  for (const char* w : kNamedWords)
    if (line.find(w) != std::string::npos) h |= kNamed;
  if (line.find('"') != std::string::npos) h |= kQuote;
  if (hasPathStart(line)) h |= kPath;
  if (hasBookExtension(line)) h |= kExt;
  return h;
}

}  // namespace

void scrubLogLine(std::string& line) {
  // Hints come from the line as logged: the rules only put tokens in place of
  // values, so a later rule never needs something an earlier one added
  // (the URL rule's "<host>" comes with the "://" it needs).
  const unsigned h = hints(line);
  if (h == 0) return;
  for (const Rule& rule : rules())
    if ((h & rule.needs) == rule.needs) line = std::regex_replace(line, rule.pattern, rule.replacement);
}

std::string scrub(const char* data, size_t size) {
  std::string out;
  out.reserve(size + 16);
  size_t start = 0;
  while (start < size) {
    const char* nl = static_cast<const char*>(std::memchr(data + start, '\n', size - start));
    const size_t end = nl ? static_cast<size_t>(nl - data) : size;
    std::string line(data + start, end - start);
    scrubLogLine(line);
    out += line;
    if (nl) out += '\n';
    start = end + (nl ? 1 : 0);
  }
  return out;
}

}  // namespace kindle_privacy
