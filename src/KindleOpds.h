#pragma once
// Kindle, bare system: the OPDS catalogue list and the OPDS OAuth tokens
// without leaking them.
//
// The firmware keeps both on the storage (a FAT partition any computer can
// read over USB): /.crosspoint/opds.json (per catalogue: name, URL, user
// name, password and custom header values, the last three XOR-"obfuscated"
// with the device MAC, which this port fakes as a constant, so in the clear
// in effect) and /.crosspoint/opds_tokens.json (access and refresh tokens per
// server, the same). On a bare system both live in the credential folder by
// the rules of KindlePrivateFile.h. opds.json moves whole: the catalogue
// names and URLs are not secret, but a URL can name a home server, and
// nothing outside the store reads the file. Copies left on the storage are
// wiped (zeros, then removed) at start, never read; the catalogue logins
// are entered again. Framework: the firmware's files, unchanged.
//
// Host-tested in tests/kindle_opds_test.cpp.

#include "KindlePrivateFile.h"

namespace kindle_opds {

// 8 catalogues with two custom headers each, or 8 servers' tokens (up to
// 2048 characters each, base64 on disk), fit with room to spare.
constexpr size_t kMaxFileBytes = 64 * 1024;

constexpr kindle_private_file::Store kServers{"opds.json", "/.crosspoint/opds.json", kMaxFileBytes};
constexpr kindle_private_file::Store kTokens{"opds_tokens.json", "/.crosspoint/opds_tokens.json", kMaxFileBytes};

}  // namespace kindle_opds
