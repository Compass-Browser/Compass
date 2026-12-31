// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/webkit_player_pref.h"

#include "base/values.h"
#include "build/build_config.h"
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
    prefs_.registry()->RegisterDictionaryPref(prefs::kWebKitPlayerAutoSites);
    prefs_.registry()->RegisterDictionaryPref(prefs::kWidevineHelperSites);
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

// The Widevine helper: a site's first protected player says whether it
// stays (audio) or leaves (video), and later ones don't change it.
TEST_F(WebKitPlayerPrefTest, WidevineHelperSites) {
  const GURL music("https://open.music.example/");
  const GURL video("https://video.example/");
  KeepWidevineHelperForAudio(&prefs_, music);
  EXPECT_FALSE(LeaveWidevineHelperForVideo(&prefs_, music));
  EXPECT_FALSE(HasLeftWidevineHelper(&prefs_, music));

  prefs_.SetDict(prefs::kWebKitPlayerAutoSites,
                 base::DictValue().Set("video.example", "no-licence"));
  EXPECT_TRUE(LeaveWidevineHelperForVideo(&prefs_, video));
  EXPECT_TRUE(HasLeftWidevineHelper(&prefs_, video));
  EXPECT_FALSE(IsWebKitPlayerAutoSite(&prefs_, video));
  EXPECT_FALSE(LeaveWidevineHelperForVideo(&prefs_, video));
  KeepWidevineHelperForAudio(&prefs_, video);
  EXPECT_TRUE(HasLeftWidevineHelper(&prefs_, video));
}

// Linux has neither FairPlay nor PlayReady, so its list has no sites.
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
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
#endif  // BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)

// A Widevine failure on a site that isn't listed moves the whole site, once;
// the user's switch still wins.
TEST_F(WebKitPlayerPrefTest, MovedAfterWidevineFailure) {
  const GURL site("https://watch.example.com/film/1");
  EXPECT_FALSE(IsWebKitPlayerOnFor(&prefs_, site));
  EXPECT_TRUE(MoveToWebKitPlayerAfterWidevineFailure(
      &prefs_, site, WidevineFailure::kKeysRestricted));
  EXPECT_TRUE(IsWebKitPlayerOnFor(&prefs_, GURL("https://example.com/")));
  EXPECT_TRUE(IsWebKitPlayerAutoSite(&prefs_, site));
  EXPECT_EQ(*prefs_.GetDict(prefs::kWebKitPlayerAutoSites)
                 .FindString("example.com"),
            "keys-restricted");
  // Already there: nothing to reload.
  EXPECT_FALSE(MoveToWebKitPlayerAfterWidevineFailure(
      &prefs_, site, WidevineFailure::kNoLicence));

  // Turned off, it stays off, failures or not.
  SetWebKitPlayerFor(&prefs_, site, false);
  EXPECT_FALSE(IsWebKitPlayerOnFor(&prefs_, site));
  EXPECT_FALSE(MoveToWebKitPlayerAfterWidevineFailure(
      &prefs_, site, WidevineFailure::kLicenceRefused));
  EXPECT_FALSE(IsWebKitPlayerOnFor(&prefs_, site));
  // Back on: the user's choice is the default again, so not kept.
  SetWebKitPlayerFor(&prefs_, site, true);
  EXPECT_TRUE(IsWebKitPlayerOnFor(&prefs_, site));
  EXPECT_TRUE(prefs_.GetDict(prefs::kWebKitPlayerSites).empty());
}

TEST_F(WebKitPlayerPrefTest, NotMovedWhenListedOrPlainHttp) {
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
  EXPECT_FALSE(MoveToWebKitPlayerAfterWidevineFailure(
      &prefs_, GURL("https://www.netflix.com/watch/1"),
      WidevineFailure::kNoLicence));
#endif
  EXPECT_FALSE(MoveToWebKitPlayerAfterWidevineFailure(
      &prefs_, GURL("http://example.com/"), WidevineFailure::kNoLicence));
  EXPECT_TRUE(prefs_.GetDict(prefs::kWebKitPlayerAutoSites).empty());
}

TEST_F(WebKitPlayerPrefTest, NotForPlainHttp) {
  SetWebKitPlayerFor(&prefs_, GURL("http://example.com/"), true);
  EXPECT_TRUE(prefs_.GetDict(prefs::kWebKitPlayerSites).empty());
  EXPECT_FALSE(IsWebKitPlayerOnFor(&prefs_, GURL("http://example.com/")));
}

}  // namespace
}  // namespace compass::webkit
