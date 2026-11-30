// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/webkit_player_pref.h"

#include "compass/browser/prefs/compass_prefs.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass::webkit {
namespace {

class WebKitPlayerPrefTest : public testing::Test {
 protected:
  WebKitPlayerPrefTest() {
    prefs_.registry()->RegisterDictionaryPref(prefs::kWebKitPlayerSites);
  }

  TestingPrefServiceSimple prefs_;
};

TEST_F(WebKitPlayerPrefTest, KeysBySite) {
  EXPECT_EQ(WebKitPlayerSiteKey(GURL("https://www.netflix.com/watch/1")),
            "netflix.com");
  EXPECT_EQ(WebKitPlayerSiteKey(GURL("https://tv.apple.com/it")),
            "apple.com");
  EXPECT_EQ(WebKitPlayerSiteKey(GURL("https://localhost:8443/")),
            "localhost");
  EXPECT_EQ(WebKitPlayerSiteKey(GURL("http://www.netflix.com/")), "");
  EXPECT_EQ(WebKitPlayerSiteKey(GURL("file:///tmp/a.html")), "");
  EXPECT_FALSE(CanChooseWebKitPlayerFor(GURL("http://example.com/")));
  EXPECT_TRUE(CanChooseWebKitPlayerFor(GURL("https://example.com/")));
}

// Built-in sites are on until the user turns them off; other sites off
// until turned on. Only choices that differ from the list are kept.
TEST_F(WebKitPlayerPrefTest, SwitchOverridesTheList) {
  const GURL listed("https://www.netflix.com/browse");
  const GURL other("https://video.example.com/watch");
  EXPECT_TRUE(IsWebKitPlayerOnFor(&prefs_, listed));
  EXPECT_FALSE(IsWebKitPlayerOnFor(&prefs_, other));

  SetWebKitPlayerFor(&prefs_, other, true);
  SetWebKitPlayerFor(&prefs_, listed, false);
  EXPECT_TRUE(IsWebKitPlayerOnFor(&prefs_, other));
  // The whole site: another host of it too.
  EXPECT_TRUE(IsWebKitPlayerOnFor(&prefs_, GURL("https://example.com/")));
  EXPECT_FALSE(IsWebKitPlayerOnFor(&prefs_, listed));
  EXPECT_EQ(prefs_.GetDict(prefs::kWebKitPlayerSites).size(), 2u);

  SetWebKitPlayerFor(&prefs_, other, false);
  SetWebKitPlayerFor(&prefs_, listed, true);
  EXPECT_FALSE(IsWebKitPlayerOnFor(&prefs_, other));
  EXPECT_TRUE(IsWebKitPlayerOnFor(&prefs_, listed));
  EXPECT_TRUE(prefs_.GetDict(prefs::kWebKitPlayerSites).empty());
}

TEST_F(WebKitPlayerPrefTest, NotForPlainHttp) {
  SetWebKitPlayerFor(&prefs_, GURL("http://example.com/"), true);
  EXPECT_TRUE(prefs_.GetDict(prefs::kWebKitPlayerSites).empty());
  EXPECT_FALSE(IsWebKitPlayerOnFor(&prefs_, GURL("http://example.com/")));
}

}  // namespace
}  // namespace compass::webkit
