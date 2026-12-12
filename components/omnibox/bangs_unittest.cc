// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/omnibox/bangs.h"

#include <string>

#include "base/containers/span.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass::bangs {
namespace {

TEST(BangsTest, SortedAndUnique) {
  base::span<const Bang> bangs = GetBangs();
  ASSERT_FALSE(bangs.empty());
  for (size_t i = 1; i < bangs.size(); ++i) {
    EXPECT_LT(bangs[i - 1].trigger, bangs[i].trigger);
  }
  for (const Bang& bang : bangs) {
    SCOPED_TRACE(bang.trigger);
    EXPECT_EQ(FindBang(bang.trigger), &bang);
    EXPECT_NE(std::string_view(bang.url).find("{q}"), std::string_view::npos);
    EXPECT_TRUE(GetBangURL(bang, u"a b").is_valid());
    EXPECT_TRUE(GetBangURL(bang, u"a b").SchemeIs("https"));
    EXPECT_TRUE(GetBangURL(bang, u"").is_valid());
  }
}

TEST(BangsTest, Find) {
  ASSERT_TRUE(FindBang("yt"));
  EXPECT_EQ(FindBang("yt")->name, "YouTube");
  EXPECT_EQ(FindBang("YT"), FindBang("yt"));
  EXPECT_FALSE(FindBang("nope"));
  EXPECT_FALSE(FindBang(""));
}

TEST(BangsTest, Parse) {
  auto parsed = ParseBang(u"!yt cute cats");
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed->trigger, "yt");
  EXPECT_EQ(parsed->query, u"cute cats");

  parsed = ParseBang(u"  cute   cats !YT ");
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed->trigger, "yt");
  EXPECT_EQ(parsed->query, u"cute cats");

  parsed = ParseBang(u"!w");
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed->trigger, "w");
  EXPECT_EQ(parsed->query, u"");

  // The first word wins.
  parsed = ParseBang(u"!w a !yt");
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed->trigger, "w");
  EXPECT_EQ(parsed->query, u"a !yt");

  EXPECT_FALSE(ParseBang(u"cats"));
  EXPECT_FALSE(ParseBang(u"! cats"));
  EXPECT_FALSE(ParseBang(u"cats ! dogs"));
  EXPECT_FALSE(ParseBang(u"wow! cats"));
  EXPECT_FALSE(ParseBang(u""));
  EXPECT_FALSE(ParseBang(u"!gattò x"));
}

TEST(BangsTest, URLs) {
  EXPECT_EQ(GetBangURL(*FindBang("yt"), u"cute cats & dogs"),
            GURL("https://www.youtube.com/results?search_query="
                 "cute+cats+%26+dogs"));
  // In the path: %20, and "/" escaped.
  EXPECT_EQ(GetBangURL(*FindBang("gm"), u"via roma/3"),
            GURL("https://www.google.com/maps/search/via%20roma%2F3"));
  // No query: the front page.
  EXPECT_EQ(GetBangURL(*FindBang("yt"), u""),
            GURL("https://www.youtube.com/"));
  EXPECT_EQ(GetBangURL(*FindBang("w"), u"caffè"),
            GURL("https://en.wikipedia.org/wiki/Special:Search?search="
                 "caff%C3%A8"));
  // In the fragment: %20, even after a "?" there.
  EXPECT_EQ(FillSearchURL("https://app.example.tv/#!/search?query={q}",
                          u"red fox"),
            GURL("https://app.example.tv/#!/search?query=red%20fox"));
  EXPECT_EQ(FillSearchURL("https://example.com/s?a=1#x={q}", u"a b"),
            GURL("https://example.com/s?a=1#x=a%20b"));
}

}  // namespace
}  // namespace compass::bangs
