// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/browser_import/dia_reader.h"

#include <algorithm>
#include <map>
#include <utility>

#include "base/base64.h"
#include "base/check.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/strcat.h"
#include "compass/browser/browser_import/app_sidebar.h"
#include "compass/strings/grit/compass_strings.h"
#include "crypto/hash.h"
#include "crypto/hmac.h"
#include "crypto/kdf.h"
#include "crypto/random.h"
#include "crypto/subtle_passkey.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "third_party/boringssl/src/include/openssl/aes.h"
#include "ui/base/l10n/l10n_util.h"

namespace compass::browser_import {

namespace {

// The HMAC key of Dia's DatabaseEncryptionKeyDerivationFunction, from its
// binary (as Cra's DiaSidebar.swift reads it).
constexpr char kSaltKeyBase64[] =
    "iOe1Ue/XtonbieE/5m1nAgewvWQlePHRcKnoU10EyOM=";

// Chromium's macOS Safe Storage derivation (arc::ChromiumMacCipher).
constexpr char kChromiumSalt[] = "saltysalt";
constexpr uint32_t kChromiumIterations = 1003;

// SQLCipher 4's defaults.
constexpr size_t kPageSize = 4096;
constexpr size_t kReserve = 80;  // IV, then HMAC-SHA512
constexpr size_t kIvSize = 16;
// Page 1 begins with the KDF salt instead of SQLite's magic string.
constexpr size_t kSaltSize = 16;
constexpr char kSqliteMagic[] = "SQLite format 3";  // and its NUL: 16 bytes

// The WAL's header and each frame's.
constexpr size_t kWalHeaderSize = 32;
constexpr size_t kWalFrameHeaderSize = 24;

// Folders nest at most this deep (a guard against a malformed tree).
constexpr int kMaxDepth = 32;

uint32_t BigEndian32(std::string_view data, size_t at) {
  return static_cast<uint32_t>(static_cast<uint8_t>(data[at])) << 24 |
         static_cast<uint32_t>(static_cast<uint8_t>(data[at + 1])) << 16 |
         static_cast<uint32_t>(static_cast<uint8_t>(data[at + 2])) << 8 |
         static_cast<uint32_t>(static_cast<uint8_t>(data[at + 3]));
}

// AES-256-CBC without padding, over whole blocks.
std::string Cbc(std::string_view input,
                base::span<const uint8_t, 32> key,
                std::string_view iv,
                bool encrypt) {
  CHECK_EQ(input.size() % AES_BLOCK_SIZE, 0u);
  CHECK_EQ(iv.size(), kIvSize);
  AES_KEY aes;
  if (encrypt) {
    AES_set_encrypt_key(key.data(), 256, &aes);
  } else {
    AES_set_decrypt_key(key.data(), 256, &aes);
  }
  uint8_t ivec[kIvSize];
  std::ranges::copy(iv, ivec);
  std::string out(input.size(), '\0');
  AES_cbc_encrypt(reinterpret_cast<const uint8_t*>(input.data()),
                  reinterpret_cast<uint8_t*>(out.data()), input.size(), &aes,
                  ivec, encrypt ? AES_ENCRYPT : AES_DECRYPT);
  return out;
}

// One page decrypted, its reserved bytes zeroed.
std::string DecryptPage(std::string_view page,
                        bool first,
                        base::span<const uint8_t, 32> key) {
  const size_t start = first ? kSaltSize : 0;
  const std::string_view body =
      page.substr(start, kPageSize - kReserve - start);
  const std::string_view iv = page.substr(kPageSize - kReserve, kIvSize);
  std::string out;
  out.reserve(kPageSize);
  if (first) {
    out.append(kSqliteMagic, sizeof(kSqliteMagic));
  }
  out.append(Cbc(body, key, iv, /*encrypt=*/false));
  out.append(kReserve, '\0');
  return out;
}

// What tabs.db's nodes say, read once.
struct Node {
  int64_t id = 0;
  std::string kind;
  std::string entity_id;
  std::string space_id;
};

struct Pane {
  std::u16string custom_title;
  GURL url;
  std::u16string title;
};

class DiaTree {
 public:
  DiaTree(sql::Database& db, std::string prefix) : prefix_(std::move(prefix)) {
    sql::Statement nodes(db.GetUniqueStatement(
        "SELECT id, kind, entity_id, parent_id, space_id FROM nodes "
        "WHERE deleted_at IS NULL ORDER BY \"order\""));
    while (nodes.Step()) {
      Node node;
      node.id = nodes.ColumnInt64(0);
      node.kind = nodes.ColumnString(1);
      node.entity_id = nodes.ColumnString(2);
      node.space_id = nodes.ColumnString(4);
      if (nodes.GetColumnType(3) != sql::ColumnType::kNull) {
        children_[nodes.ColumnInt64(3)].push_back(node);
      }
      nodes_.push_back(std::move(node));
    }
    sql::Statement groups(
        db.GetUniqueStatement("SELECT id, title FROM tab_groups"));
    while (groups.Step()) {
      groups_.emplace(groups.ColumnString(0), groups.ColumnString16(1));
    }
    sql::Statement panes(db.GetUniqueStatement(
        "SELECT p.id, p.custom_title, w.url, w.title FROM content_panes p "
        "JOIN web_contents w ON w.content_pane_id = p.id"));
    while (panes.Step()) {
      panes_.emplace(panes.ColumnString(0),
                     Pane{panes.ColumnString16(1),
                          GURL(panes.ColumnStringView(2)),
                          panes.ColumnString16(3)});
    }
  }

  // The items in the containers of |kind| ("favorites", "pinned_container",
  // "window") of the space |space_id|, in order.
  std::vector<arc::Item> Contents(std::string_view kind,
                                  std::string_view space_id) const {
    std::vector<arc::Item> out;
    for (const Node& container : nodes_) {
      if (container.kind != kind || container.space_id != space_id) {
        continue;
      }
      AppendChildren(container.id, 0, out);
    }
    return out;
  }

 private:
  void AppendChildren(int64_t parent,
                      int depth,
                      std::vector<arc::Item>& out) const {
    const auto it = children_.find(parent);
    if (it == children_.end() || depth > kMaxDepth) {
      return;
    }
    for (const Node& child : it->second) {
      if (std::optional<arc::Item> item = Convert(child, depth + 1)) {
        out.push_back(std::move(*item));
      }
    }
  }

  std::optional<arc::Item> PaneItem(const Node& node) const {
    const auto it = panes_.find(node.entity_id);
    if (it == panes_.end() || !IsImportableTabURL(it->second.url)) {
      return std::nullopt;
    }
    arc::Item tab =
        MakeTab(base::StrCat({prefix_, "item:", node.entity_id}),
                it->second.url, it->second.title);
    tab.title = it->second.custom_title;
    return tab;
  }

  std::optional<arc::Item> Convert(const Node& node, int depth) const {
    if (node.kind == "tab") {
      // One content pane, or two or more in a split.
      std::vector<arc::Item> panes;
      if (const auto it = children_.find(node.id); it != children_.end()) {
        for (const Node& child : it->second) {
          if (child.kind != "content_pane") {
            continue;
          }
          if (std::optional<arc::Item> pane = PaneItem(child)) {
            panes.push_back(std::move(*pane));
          }
        }
      }
      if (panes.empty()) {
        return std::nullopt;
      }
      if (panes.size() == 1) {
        panes[0].id = base::StrCat({prefix_, "item:", node.entity_id});
        return std::move(panes[0]);
      }
      arc::Item split =
          MakeFolder(base::StrCat({prefix_, "item:", node.entity_id}),
                     std::u16string(), std::move(panes));
      split.kind = arc::Item::Kind::kSplit;
      return split;
    }
    if (node.kind == "content_pane") {
      return PaneItem(node);
    }
    if (node.kind == "group") {
      std::vector<arc::Item> children;
      AppendChildren(node.id, depth, children);
      if (children.empty()) {
        return std::nullopt;
      }
      const auto it = groups_.find(node.entity_id);
      std::u16string title = it == groups_.end() ? u"" : it->second;
      return MakeFolder(
          base::StrCat({prefix_, "folder:", node.entity_id}),
          title.empty() ? l10n_util::GetStringUTF16(IDS_COMPASS_IMPORT_FOLDER)
                        : std::move(title),
          std::move(children));
    }
    return std::nullopt;
  }

  const std::string prefix_;
  std::vector<Node> nodes_;
  std::map<int64_t, std::vector<Node>> children_;
  std::map<std::string, std::u16string> groups_;
  std::map<std::string, Pane> panes_;
};

// Dia's space colors are names: neutral (no color), then Compass's
// palette's.
SpaceColor DiaColor(std::string_view name) {
  for (const NamedSpaceColor& named : kSpaceColorPalette) {
    if (named.name == name) {
      return named.color;
    }
  }
  return SpaceColor::kGrey;
}

}  // namespace

base::FilePath DiaTabsDatabasePath(const SourceProfile& profile) {
  return profile.path.AppendASCII("tabs.db");
}

std::array<uint8_t, 32> DiaDatabaseKey(std::string_view keychain_password,
                                       std::string_view profile_dir,
                                       std::string_view name) {
  std::array<uint8_t, 16> root;
  crypto::kdf::Pbkdf2HmacSha1({.iterations = kChromiumIterations},
                              base::as_byte_span(keychain_password),
                              base::as_byte_span(std::string_view(
                                  kChromiumSalt)),
                              root, arc::MakeCryptoPassKey());
  const std::string label =
      base::StrCat({"profile/", profile_dir, "/", name});
  std::string salt_key;
  CHECK(base::Base64Decode(kSaltKeyBase64, &salt_key));
  const std::array<uint8_t, crypto::hash::kSha256Size> salt =
      crypto::hmac::SignSha256(base::as_byte_span(salt_key),
                               base::as_byte_span(label));
  return crypto::kdf::Hkdf<32>(crypto::hash::HashKind::kSha256, root, salt,
                               base::as_byte_span(label));
}

std::optional<std::string> DecryptDiaDatabase(
    std::string_view file,
    std::string_view wal,
    base::span<const uint8_t, 32> key) {
  if (file.size() < kPageSize || file.size() % kPageSize != 0) {
    return std::nullopt;
  }
  std::map<uint32_t, std::string_view> pages;
  size_t count = file.size() / kPageSize;
  for (size_t i = 0; i < count; ++i) {
    pages[i + 1] = file.substr(i * kPageSize, kPageSize);
  }
  if (wal.size() > kWalHeaderSize && BigEndian32(wal, 8) == kPageSize) {
    // Frames from an older generation of the log carry another salt; frames
    // after the last commit belong to an unfinished transaction.
    const std::string_view salt = wal.substr(16, 8);
    std::map<uint32_t, std::string_view> pending;
    size_t at = kWalHeaderSize;
    while (at + kWalFrameHeaderSize + kPageSize <= wal.size() &&
           wal.substr(at + 8, 8) == salt) {
      pending[BigEndian32(wal, at)] =
          wal.substr(at + kWalFrameHeaderSize, kPageSize);
      if (const uint32_t commit = BigEndian32(wal, at + 4); commit > 0) {
        for (auto& [number, page] : pending) {
          pages[number] = page;
        }
        pending.clear();
        count = commit;
      }
      at += kWalFrameHeaderSize + kPageSize;
    }
  }
  // A damaged log can claim more pages than there are.
  if (count < 1 || count > pages.size()) {
    return std::nullopt;
  }
  std::string out;
  out.reserve(count * kPageSize);
  for (uint32_t n = 1; n <= count; ++n) {
    const auto it = pages.find(n);
    if (it == pages.end()) {
      return std::nullopt;
    }
    out.append(DecryptPage(it->second, n == 1, key));
  }
  // The right key turns page 1 into SQLite's header: page size 4096, and
  // the payload fractions 64/32/32.
  if (out[16] != 0x10 || out[17] != 0 || out[21] != 64 || out[22] != 32 ||
      out[23] != 32) {
    return std::nullopt;
  }
  // Read and write versions: rollback, as there's no -wal beside the copy.
  out[18] = 1;
  out[19] = 1;
  return out;
}

std::string EncryptDiaDatabaseForTesting(std::string_view plain,
                                         base::span<const uint8_t, 32> key) {
  CHECK_EQ(plain.size() % kPageSize, 0u);
  std::string out;
  for (size_t at = 0; at < plain.size(); at += kPageSize) {
    const bool first = at == 0;
    const size_t start = first ? kSaltSize : 0;
    std::string iv(kIvSize, '\0');
    crypto::RandBytes(base::as_writable_byte_span(iv));
    if (first) {
      std::string salt(kSaltSize, '\0');
      crypto::RandBytes(base::as_writable_byte_span(salt));
      out.append(salt);
    }
    out.append(Cbc(plain.substr(at + start, kPageSize - kReserve - start),
                   key, iv, /*encrypt=*/true));
    out.append(iv);
    out.append(kReserve - kIvSize, '\0');  // the HMAC, which isn't checked
  }
  return out;
}

std::optional<ImportedSidebar> DiaSidebar(const SourceProfile& profile,
                                          sql::Database& db,
                                          std::vector<arc::Item> bookmarks) {
  for (const char* table : {"spaces", "nodes", "tab_groups", "content_panes",
                            "web_contents"}) {
    if (!db.DoesTableExist(table)) {
      return std::nullopt;
    }
  }
  ImportedSidebar sidebar;
  const std::string prefix = base::StrCat({profile.id, ":"});
  const DiaTree tree(db, prefix);
  sql::Statement spaces(db.GetUniqueStatement(
      "SELECT id, title, theme FROM spaces ORDER BY creation_date"));
  while (spaces.Step()) {
    const std::string id = spaces.ColumnString(0);
    arc::Space space;
    space.id = base::StrCat({prefix, "space:", id});
    std::u16string name = spaces.ColumnString16(1);
    space.name = name.empty()
                     ? l10n_util::GetStringUTF16(IDS_COMPASS_IMPORT_SPACE)
                     : std::move(name);
    space.color = DiaColor(spaces.ColumnStringView(2));
    space.pinned = tree.Contents("favorites", id);
    std::vector<arc::Item> pinned = tree.Contents("pinned_container", id);
    space.pinned.insert(space.pinned.end(),
                        std::make_move_iterator(pinned.begin()),
                        std::make_move_iterator(pinned.end()));
    space.today = tree.Contents("window", id);
    sidebar.spaces.push_back(std::move(space));
  }
  if (!spaces.Succeeded()) {
    return std::nullopt;
  }
  AddBookmarksSpace(profile, std::move(bookmarks), sidebar);
  return sidebar;
}

std::optional<ImportedSidebar> ReadDiaSidebar(
    const SourceProfile& profile,
    std::string_view keychain_password,
    std::vector<arc::Item> bookmarks) {
  const base::FilePath path = DiaTabsDatabasePath(profile);
  std::string file;
  if (!base::ReadFileToString(path, &file)) {
    return std::nullopt;
  }
  std::string wal;
  base::ReadFileToString(base::FilePath(path.value() + FILE_PATH_LITERAL("-wal")),
                         &wal);
  const std::array<uint8_t, 32> key = DiaDatabaseKey(
      keychain_password, profile.path.BaseName().AsUTF8Unsafe(), "tabs");
  std::optional<std::string> plain = DecryptDiaDatabase(file, wal, key);
  if (!plain) {
    return std::nullopt;
  }
  // Only this user may read the temporary folder, which holds the
  // decrypted tab list while it's read.
  base::ScopedTempDir temp;
  if (!temp.CreateUniqueTempDir()) {
    return std::nullopt;
  }
  const base::FilePath copy = temp.GetPath().AppendASCII("tabs.db");
  if (!base::WriteFile(copy, *plain)) {
    return std::nullopt;
  }
  sql::Database db(sql::DatabaseOptions(), "FirefoxImporter");
  if (!db.Open(copy)) {
    return std::nullopt;
  }
  return DiaSidebar(profile, db, std::move(bookmarks));
}

}  // namespace compass::browser_import
