// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_BROWSER_IMPORT_DIA_READER_H_
#define COMPASS_BROWSER_BROWSER_IMPORT_DIA_READER_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "compass/browser/browser_import/source.h"

namespace sql {
class Database;
}

// Reading Dia's sidebar (docs/design/browser-import.md, "Dia"). Since Dia
// 1.55 its spaces, their favorites, pinned tabs and folders, and open tabs
// are in <profile>/tabs.db, a SQLCipher 4 database (4096-byte pages, each
// ending in an IV and an HMAC-SHA512, 80 bytes; a raw key): AES-256-CBC
// with a key derived from Chromium's Safe Storage key ("Dia Safe Storage"
// in the Keychain). Recent edits are often only in its -wal. macOS only.
namespace compass::browser_import {

// |profile|'s tabs.db.
base::FilePath DiaTabsDatabasePath(const SourceProfile& profile);

// The key of the database |name| ("tabs") of the Dia profile in the folder
// |profile_dir|: HKDF-SHA256 of Chromium's key (PBKDF2 of the Keychain
// password), salted with an HMAC-SHA256 of the label
// "profile/<profile_dir>/<name>" under a key in Dia's binary.
std::array<uint8_t, 32> DiaDatabaseKey(std::string_view keychain_password,
                                       std::string_view profile_dir,
                                       std::string_view name);

// The database |file| decrypted to plain SQLite, with the committed frames
// of its |wal| (may be empty) folded in, and journaled as rollback, not
// WAL. nullopt for a wrong key or a damaged file.
std::optional<std::string> DecryptDiaDatabase(
    std::string_view file,
    std::string_view wal,
    base::span<const uint8_t, 32> key);

// The inverse of DecryptDiaDatabase() without a WAL, for tests: |plain| is
// SQLite with 4096-byte pages and 80 reserved bytes at the end of each.
std::string EncryptDiaDatabaseForTesting(std::string_view plain,
                                         base::span<const uint8_t, 32> key);

// The sidebar tabs.db (|db|, decrypted) gives |profile|: a space per Dia
// space, in the order they were made, with its name and color. A space's
// favorites come first in its Pinned, then its pinned tabs and folders; its
// windows' open tabs go to Today. A tab split into several panes comes as a
// split. |bookmarks| (Chromium's Bookmarks) come as one more space
// (AddBookmarksSpace()). nullopt if |db| isn't a Dia sidebar.
std::optional<ImportedSidebar> DiaSidebar(const SourceProfile& profile,
                                          sql::Database& db,
                                          std::vector<arc::Item> bookmarks);

// Reads |profile|'s tabs.db with the Keychain password, as DiaSidebar().
// nullopt if there's none or it doesn't decrypt (a Dia before 1.55, or a
// key that changed): its Chromium session files are read instead. Blocking.
std::optional<ImportedSidebar> ReadDiaSidebar(
    const SourceProfile& profile,
    std::string_view keychain_password,
    std::vector<arc::Item> bookmarks);

}  // namespace compass::browser_import

#endif  // COMPASS_BROWSER_BROWSER_IMPORT_DIA_READER_H_
