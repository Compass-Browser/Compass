// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/browser_import/dia_reader.h"

#include <string>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/string_number_conversions.h"
#include "sql/database.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::browser_import {
namespace {

constexpr size_t kPage = 4096;
constexpr size_t kReserve = 80;

// tabs.db's tables as Dia 1.55 has them (the columns read), and a sidebar:
// "Work" (blue) with a favorite, pinned tabs in a folder, and a window with
// a split; an older, unnamed space with one open tab. Deleted nodes, an
// empty folder, a blank tab and one of Dia's own pages
// (chrome-untrusted://*.dia-artifacts) are left out.
constexpr char kSchema[] = R"sql(
CREATE TABLE spaces(id TEXT PRIMARY KEY, title TEXT, creation_date TEXT,
                    theme TEXT);
CREATE TABLE nodes(id INTEGER PRIMARY KEY, kind TEXT, entity_id TEXT,
                   parent_id INTEGER, "order" INTEGER, deleted_at TEXT,
                   space_id TEXT);
CREATE TABLE tabs(id TEXT PRIMARY KEY, creation_date TEXT);
CREATE TABLE tab_groups(id TEXT PRIMARY KEY, title TEXT, icon TEXT);
CREATE TABLE content_panes(id TEXT PRIMARY KEY, custom_title TEXT,
                           variant TEXT);
CREATE TABLE web_contents(id TEXT PRIMARY KEY, content_pane_id TEXT,
                          url TEXT, title TEXT);
)sql";

constexpr char kSidebar[] = R"sql(
INSERT INTO spaces VALUES
  ('S1', 'Work', '2026-10-14 07:32:24.443', 'blue'),
  ('S2', '', '2026-09-01 10:00:00', 'neutral');
INSERT INTO nodes VALUES
  (1, 'favorites', NULL, NULL, 0, NULL, 'S1'),
  (10, 'tab', 'T-fav', 1, 0, NULL, 'S1'),
  (11, 'content_pane', 'P-fav', 10, 0, NULL, 'S1'),
  (2, 'pinned_container', NULL, NULL, 1, NULL, 'S1'),
  (20, 'group', 'G1', 2, 1, NULL, 'S1'),
  (21, 'tab', 'T-doc', 20, 0, NULL, 'S1'),
  (22, 'content_pane', 'P-doc', 21, 0, NULL, 'S1'),
  (23, 'tab', 'T-blank', 2, 0, NULL, 'S1'),
  (24, 'content_pane', 'P-blank', 23, 0, NULL, 'S1'),
  (25, 'group', 'G2', 2, 2, NULL, 'S1'),
  (3, 'window', NULL, NULL, 2, NULL, 'S1'),
  (30, 'tab', 'T-split', 3, 0, NULL, 'S1'),
  (31, 'content_pane', 'P-a', 30, 0, NULL, 'S1'),
  (32, 'content_pane', 'P-b', 30, 1, NULL, 'S1'),
  (33, 'tab', 'T-closed', 3, 1, '2026-10-20 08:00:00', 'S1'),
  (34, 'content_pane', 'P-closed', 33, 0, NULL, 'S1'),
  (4, 'window', NULL, NULL, 3, '2026-10-20 08:00:00', 'S1'),
  (40, 'tab', 'T-gone', 4, 0, NULL, 'S1'),
  (41, 'content_pane', 'P-gone', 40, 0, NULL, 'S1'),
  (5, 'window', NULL, NULL, 0, NULL, 'S2'),
  (50, 'tab', 'T-s2', 5, 0, NULL, 'S2'),
  (51, 'content_pane', 'P-s2', 50, 0, NULL, 'S2'),
  (52, 'tab', 'T-art', 5, 1, NULL, 'S2'),
  (53, 'content_pane', 'P-art', 52, 0, NULL, 'S2');
INSERT INTO tab_groups VALUES ('G1', 'Docs', NULL), ('G2', 'Empty', NULL);
INSERT INTO content_panes VALUES
  ('P-fav', 'Mail', 'web_content'), ('P-doc', '', 'web_content'),
  ('P-blank', '', 'new_tab_page'), ('P-a', '', 'web_content'),
  ('P-b', '', 'web_content'), ('P-closed', '', 'web_content'),
  ('P-gone', '', 'web_content'), ('P-s2', '', 'web_content'),
  ('P-art', '', 'web_content');
INSERT INTO web_contents VALUES
  ('W1', 'P-fav', 'https://mail.example.com/inbox', 'Inbox (3)'),
  ('W2', 'P-doc', 'https://docs.example.com/d/1', 'Plan'),
  ('W3', 'P-blank', 'about:blank', ''),
  ('W4', 'P-a', 'https://a.example.com/', 'A'),
  ('W5', 'P-b', 'https://b.example.com/', 'B'),
  ('W6', 'P-closed', 'https://closed.example.com/', 'Closed'),
  ('W7', 'P-gone', 'https://gone.example.com/', 'Gone'),
  ('W8', 'P-s2', 'https://news.example.com/', 'News'),
  ('W9', 'P-art', 'chrome-untrusted://receipt.1234.dia-artifacts/',
   'Receipt');
)sql";

SourceProfile Profile(const base::FilePath& path) {
  SourceProfile profile;
  profile.browser = Browser::kDia;
  profile.path = path;
  profile.root = path.DirName();
  profile.id = "dia:" + path.BaseName().AsUTF8Unsafe();
  return profile;
}

std::array<uint8_t, 32> TestKey() {
  return DiaDatabaseKey("dia secret", "Default", "tabs");
}

// Page 1 of an empty SQLite database whose pages end in 80 reserved bytes,
// as SQLCipher's do; SQLite keeps the reserve it finds.
std::string EmptyDatabaseWithReserve() {
  std::string page(kPage, '\0');
  page.replace(0, 16, std::string("SQLite format 3\0", 16));
  page[16] = 0x10;  // page size 4096
  page[18] = 1;     // rollback journal
  page[19] = 1;
  page[20] = kReserve;
  page[21] = 64;
  page[22] = 32;
  page[23] = 32;
  page[27] = 1;  // file change counter
  page[31] = 1;  // pages
  page[47] = 4;  // schema format
  page[59] = 1;  // UTF-8
  page[95] = 1;  // version-valid-for
  // The schema's b-tree: an empty leaf table page, its content area at the
  // end of the usable space.
  page[100] = 0x0d;
  const size_t usable = kPage - kReserve;
  page[105] = static_cast<char>(usable >> 8);
  page[106] = static_cast<char>(usable & 0xff);
  return page;
}

// Plain pages whose page 1 passes for SQLite's header.
std::string SyntheticPlainPages(size_t count, char fill) {
  std::string plain(count * kPage, fill);
  plain.replace(0, 16, std::string("SQLite format 3\0", 16));
  plain[16] = 0x10;
  plain[17] = 0;
  plain[18] = 2;  // WAL
  plain[19] = 2;
  plain[20] = kReserve;
  plain[21] = 64;
  plain[22] = 32;
  plain[23] = 32;
  for (size_t i = 0; i < count; ++i) {
    plain.replace((i + 1) * kPage - kReserve, kReserve,
                  std::string(kReserve, '\0'));
  }
  return plain;
}

void AppendBigEndian32(std::string& out, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) {
    out.push_back(static_cast<char>((value >> shift) & 0xff));
  }
}

std::string WalFrame(uint32_t page,
                     uint32_t commit,
                     std::string_view salt,
                     std::string_view data) {
  std::string frame;
  AppendBigEndian32(frame, page);
  AppendBigEndian32(frame, commit);
  frame.append(salt);
  frame.append(8, '\0');  // checksum, not checked
  frame.append(data);
  return frame;
}

TEST(DiaReaderTest, KeyFollowsDiasDerivation) {
  // Computed independently: PBKDF2-SHA1 of the password ("saltysalt", 1003
  // rounds, 16 bytes), then HKDF-SHA256 with the label as info and its
  // HMAC-SHA256 under Dia's key as salt.
  EXPECT_EQ(base::HexEncode(DiaDatabaseKey("dia secret", "Profile 7", "tabs")),
            "4BFF649125701CFEFA542736EF6982B5E0C1745D91895DD82BD544377987B8B0");
  EXPECT_NE(TestKey(), DiaDatabaseKey("dia secret", "Profile 7", "tabs"));
}

TEST(DiaReaderTest, DecryptsPagesAndJournalsAsRollback) {
  const std::string plain = SyntheticPlainPages(3, 'x');
  const std::string file = EncryptDiaDatabaseForTesting(plain, TestKey());
  ASSERT_EQ(file.size(), plain.size());
  EXPECT_NE(file.substr(0, 16), plain.substr(0, 16));

  std::optional<std::string> decrypted =
      DecryptDiaDatabase(file, /*wal=*/"", TestKey());
  ASSERT_TRUE(decrypted);
  std::string expected = plain;
  expected[18] = 1;
  expected[19] = 1;
  EXPECT_EQ(*decrypted, expected);

  EXPECT_FALSE(DecryptDiaDatabase(
      file, "", DiaDatabaseKey("other secret", "Default", "tabs")));
  EXPECT_FALSE(DecryptDiaDatabase(file.substr(0, kPage + 10), "", TestKey()));
}

TEST(DiaReaderTest, FoldsInTheWalsCommittedFrames) {
  const std::string plain = SyntheticPlainPages(2, 'o');
  const std::string file = EncryptDiaDatabaseForTesting(plain, TestKey());
  // Encrypted pages 2 and 3 as they'd be after an edit, from a database of
  // three pages.
  const std::string edited = EncryptDiaDatabaseForTesting(
      SyntheticPlainPages(3, 'n'), TestKey());
  const std::string_view page2 = std::string_view(edited).substr(kPage, kPage);
  const std::string_view page3 =
      std::string_view(edited).substr(2 * kPage, kPage);

  const std::string salt = "SALTSALT";
  std::string wal;
  AppendBigEndian32(wal, 0x377f0682);  // magic
  AppendBigEndian32(wal, 3007000);     // version
  AppendBigEndian32(wal, kPage);
  AppendBigEndian32(wal, 0);  // checkpoint sequence
  wal.append(salt);
  wal.append(8, '\0');
  // A committed transaction that rewrites page 2 and grows the database to
  // three pages, then one that never committed.
  wal += WalFrame(2, 0, salt, page2);
  wal += WalFrame(3, 3, salt, page3);
  wal += WalFrame(2, 0, salt, std::string(kPage, 'z'));

  std::optional<std::string> decrypted =
      DecryptDiaDatabase(file, wal, TestKey());
  ASSERT_TRUE(decrypted);
  ASSERT_EQ(decrypted->size(), 3 * kPage);
  EXPECT_EQ(decrypted->substr(kPage, 10), std::string(10, 'n'));
  EXPECT_EQ(decrypted->substr(2 * kPage, 10), std::string(10, 'n'));
  EXPECT_EQ(decrypted->substr(100, 10), std::string(10, 'o'));

  // Frames of an older log generation (another salt) don't count.
  std::string stale = wal.substr(0, 32);
  stale += WalFrame(2, 3, "OLDSALT!", page2);
  decrypted = DecryptDiaDatabase(file, stale, TestKey());
  ASSERT_TRUE(decrypted);
  EXPECT_EQ(decrypted->size(), 2 * kPage);
  EXPECT_EQ(decrypted->substr(kPage, 10), std::string(10, 'o'));
}

TEST(DiaReaderTest, SpacesFavoritesPinsAndWindows) {
  sql::Database db(sql::DatabaseOptions(), "Test");
  ASSERT_TRUE(db.OpenInMemory());
  ASSERT_TRUE(db.ExecuteScriptForTesting(kSchema));
  ASSERT_TRUE(db.ExecuteScriptForTesting(kSidebar));

  std::optional<ImportedSidebar> sidebar = DiaSidebar(
      Profile(base::FilePath(FILE_PATH_LITERAL("/dia/User Data/Default"))),
      db, {});
  ASSERT_TRUE(sidebar);
  ASSERT_EQ(sidebar->spaces.size(), 2u);
  EXPECT_TRUE(sidebar->favorites.empty());

  // The older space first, named as Compass names one without a name.
  const arc::Space& old = sidebar->spaces[0];
  EXPECT_EQ(old.id, "dia:Default:space:S2");
  EXPECT_EQ(old.name, u"Space");
  EXPECT_EQ(old.color, SpaceColor::kGrey);
  EXPECT_TRUE(old.pinned.empty());
  ASSERT_EQ(old.today.size(), 1u);
  EXPECT_EQ(old.today[0].url, GURL("https://news.example.com/"));

  const arc::Space& work = sidebar->spaces[1];
  EXPECT_EQ(work.id, "dia:Default:space:S1");
  EXPECT_EQ(work.name, u"Work");
  EXPECT_EQ(work.color, SpaceColor::kBlue);
  // The favorite, then the folder (the blank tab and the empty folder left
  // out).
  ASSERT_EQ(work.pinned.size(), 2u);
  EXPECT_EQ(work.pinned[0].id, "dia:Default:item:T-fav");
  EXPECT_EQ(work.pinned[0].title, u"Mail");
  EXPECT_EQ(work.pinned[0].saved_title, u"Inbox (3)");
  EXPECT_EQ(work.pinned[0].url, GURL("https://mail.example.com/inbox"));
  EXPECT_EQ(work.pinned[1].kind, arc::Item::Kind::kFolder);
  EXPECT_EQ(work.pinned[1].title, u"Docs");
  ASSERT_EQ(work.pinned[1].children.size(), 1u);
  EXPECT_EQ(work.pinned[1].children[0].url,
            GURL("https://docs.example.com/d/1"));
  EXPECT_TRUE(work.pinned[1].children[0].title.empty());
  // The open window's split; the closed tab and the closed window's left out.
  ASSERT_EQ(work.today.size(), 1u);
  EXPECT_EQ(work.today[0].kind, arc::Item::Kind::kSplit);
  ASSERT_EQ(work.today[0].children.size(), 2u);
  EXPECT_EQ(work.today[0].children[0].url, GURL("https://a.example.com/"));
  EXPECT_EQ(work.today[0].children[1].url, GURL("https://b.example.com/"));
}

TEST(DiaReaderTest, NotADiaSidebar) {
  sql::Database db(sql::DatabaseOptions(), "Test");
  ASSERT_TRUE(db.OpenInMemory());
  ASSERT_TRUE(db.Execute("CREATE TABLE spaces(id TEXT)"));
  EXPECT_FALSE(DiaSidebar(
      Profile(base::FilePath(FILE_PATH_LITERAL("/dia/User Data/Default"))),
      db, {}));
}

TEST(DiaReaderTest, ReadsAnEncryptedTabsDatabase) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath profile_dir = dir.GetPath().AppendASCII("Default");
  ASSERT_TRUE(base::CreateDirectory(profile_dir));
  const base::FilePath plain_path = dir.GetPath().AppendASCII("plain.db");
  ASSERT_TRUE(base::WriteFile(plain_path, EmptyDatabaseWithReserve()));
  {
    sql::Database db(sql::DatabaseOptions(), "Test");
    ASSERT_TRUE(db.Open(plain_path));
    ASSERT_TRUE(db.ExecuteScriptForTesting(kSchema));
    ASSERT_TRUE(db.ExecuteScriptForTesting(kSidebar));
  }
  std::string plain;
  ASSERT_TRUE(base::ReadFileToString(plain_path, &plain));
  ASSERT_EQ(plain[20], static_cast<char>(kReserve));
  ASSERT_TRUE(base::WriteFile(profile_dir.AppendASCII("tabs.db"),
                              EncryptDiaDatabaseForTesting(plain, TestKey())));

  std::optional<ImportedSidebar> sidebar =
      ReadDiaSidebar(Profile(profile_dir), "dia secret", {});
  ASSERT_TRUE(sidebar);
  ASSERT_EQ(sidebar->spaces.size(), 2u);
  EXPECT_EQ(sidebar->spaces[1].name, u"Work");
  EXPECT_EQ(sidebar->spaces[1].pinned.size(), 2u);

  EXPECT_FALSE(ReadDiaSidebar(Profile(profile_dir), "wrong secret", {}));
}

}  // namespace
}  // namespace compass::browser_import
