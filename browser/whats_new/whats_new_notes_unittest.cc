// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/whats_new/whats_new_notes.h"

#include <optional>
#include <string>
#include <vector>

#include "base/json/json_reader.h"
#include "testing/gtest/include/gtest/gtest.h"

// docs/design/whats-new.md.

namespace compass::whats_new {
namespace {

constexpr char kNotes[] = R"({
  "platform": "mac",
  "releases": [
    {"version": "20261130.2026", "channel": "stable", "date": "2026-11-30",
     "chromium": "159.0.8154.34", "lead": "Picture in picture of a region.",
     "items": [{"title": "Picture in picture", "text": "Drag over a page.",
                "glyph": "pip"},
               {"title": "", "text": "On https pages."},
               {"title": "Empty", "text": ""}]},
    {"version": "20261201.0953", "channel": "stable", "lead": "Spotify.",
     "items": []},
    {"version": "20261130.2258", "channel": "canary", "lead": "",
     "items": []},
    {"version": "2026.1", "lead": "Malformed."},
    "not a release"
  ]
})";

std::vector<Release> Parse() {
  std::optional<base::Value> json =
      base::JSONReader::Read(kNotes, base::JSON_PARSE_RFC);
  EXPECT_TRUE(json);
  std::optional<std::vector<Release>> releases = ParseNotes(*json);
  EXPECT_TRUE(releases);
  return releases.value_or(std::vector<Release>());
}

std::vector<std::string> Versions(const std::vector<Release>& releases) {
  std::vector<std::string> versions;
  for (const Release& release : releases) {
    versions.push_back(release.version);
  }
  return versions;
}

TEST(WhatsNewNotesTest, IsCompassVersion) {
  EXPECT_TRUE(IsCompassVersion("20261201.0953"));
  EXPECT_FALSE(IsCompassVersion(""));
  EXPECT_FALSE(IsCompassVersion("20261201.953"));
  EXPECT_FALSE(IsCompassVersion("2026120a.0953"));
  EXPECT_FALSE(IsCompassVersion("20261201-0953"));
  EXPECT_FALSE(IsCompassVersion("159.0.8154.34"));
}

TEST(WhatsNewNotesTest, ParsesNewestFirstAndSkipsMalformed) {
  std::vector<Release> releases = Parse();
  EXPECT_EQ((std::vector<std::string>{"20261201.0953", "20261130.2258",
                                      "20261130.2026"}),
            Versions(releases));
  const Release& oldest = releases[2];
  EXPECT_EQ("stable", oldest.channel);
  EXPECT_EQ("2026-11-30", oldest.date);
  EXPECT_EQ("159.0.8154.34", oldest.chromium);
  EXPECT_EQ("Picture in picture of a region.", oldest.lead);
  // The item without text is left out.
  EXPECT_EQ((std::vector<Item>{{"Picture in picture", "Drag over a page.",
                                "pip"},
                               {"", "On https pages.", ""}}),
            oldest.items);
}

TEST(WhatsNewNotesTest, NotNotes) {
  EXPECT_FALSE(ParseNotes(base::Value(base::ListValue())));
  EXPECT_FALSE(ParseNotes(base::Value(base::DictValue())));
}

TEST(WhatsNewNotesTest, ReleasesBetween) {
  std::vector<Release> releases = Parse();
  EXPECT_EQ((std::vector<std::string>{"20261201.0953", "20261130.2258"}),
            Versions(ReleasesBetween(releases, "20261130.2026",
                                     "20261201.0953")));
  // Not past the running version.
  EXPECT_EQ((std::vector<std::string>{"20261130.2258"}),
            Versions(ReleasesBetween(releases, "20261130.2026",
                                     "20261130.2258")));
  // Nothing seen: the newest up to the running version.
  EXPECT_EQ((std::vector<std::string>{"20261130.2258"}),
            Versions(ReleasesBetween(releases, "", "20261130.2258")));
  // Dev builds: the newest of all.
  EXPECT_EQ((std::vector<std::string>{"20261201.0953"}),
            Versions(ReleasesBetween(releases, "", "")));
  EXPECT_TRUE(
      ReleasesBetween(releases, "20261201.0953", "20261201.0953").empty());
}

TEST(WhatsNewNotesTest, NewestWithLead) {
  std::vector<Release> releases = Parse();
  // The canary without a lead is passed over.
  std::vector<Release> since =
      ReleasesBetween(releases, "20261130.2026", "20261130.2258");
  EXPECT_EQ(nullptr, NewestWithLead(since));
  since = ReleasesBetween(releases, "20261130.2026", "20261201.0953");
  ASSERT_NE(nullptr, NewestWithLead(since));
  EXPECT_EQ("Spotify.", NewestWithLead(since)->lead);
}

TEST(WhatsNewNotesTest, Urls) {
  EXPECT_TRUE(NotesUrl().SchemeIs("https"));
  EXPECT_EQ("compassbrowser.org", NotesUrl().host());
  EXPECT_TRUE(NotesUrl().path().ends_with(".json"));
  EXPECT_EQ(NotesUrl().path(),
            std::string(ChangelogUrl().path()) + ".json");
}

}  // namespace
}  // namespace compass::whats_new
