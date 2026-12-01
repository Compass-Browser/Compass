// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The WebKit player (docs/design/webkit-player.md, milestone 1): a clear MSE
// stream in a Chromium page plays in a hidden WKWebView, driven by
// Chromium's pipeline.

#include <string>

#include "base/files/file_path.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/test/scoped_feature_list.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/media/webkit/browser/webkit_player_page.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "content/public/browser/back_forward_cache.h"
#include "content/public/test/back_forward_cache_util.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::webkit {
namespace {

class WebKitPlayerBrowserTestBase : public InProcessBrowserTest {
 public:
  explicit WebKitPlayerBrowserTestBase(bool enabled) {
    features_.InitWithFeatureState(kCompassWebKitPlayerAllMse, enabled);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    base::FilePath root;
    ASSERT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
    embedded_test_server()->ServeFilesFromDirectory(
        root.AppendASCII("compass/media/webkit/test/data"));
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), embedded_test_server()->GetURL("/mse.html")));
  }

 protected:
  content::WebContents* web_contents() {
    return browser()->GetTabStripModel()->GetActiveWebContents();
  }

 private:
  base::test::ScopedFeatureList features_;
};

class WebKitPlayerBrowserTest : public WebKitPlayerBrowserTestBase {
 public:
  WebKitPlayerBrowserTest() : WebKitPlayerBrowserTestBase(true) {}
};

IN_PROC_BROWSER_TEST_F(WebKitPlayerBrowserTest, PlaysSeeksAndEnds) {
  content::EvalJsResult loaded = content::EvalJs(web_contents(), "load()");
  ASSERT_TRUE(loaded.is_ok()) << loaded;
  // The size comes from WebKit (the pipeline's natural size is what the
  // player reports).
  EXPECT_EQ(loaded.ExtractString(),
            R"({"duration":6,"width":1280,"height":720})");
  EXPECT_EQ(WebKitPlayerPage::live_count_for_testing(), 1);

  // Time comes from WebKit's clock.
  content::EvalJsResult played =
      content::EvalJs(web_contents(), "playPast(1)");
  ASSERT_TRUE(played.is_ok()) << played;
  EXPECT_GT(played.ExtractDouble(), 1);

  content::EvalJsResult seeked = content::EvalJs(web_contents(), "seekTo(4)");
  ASSERT_TRUE(seeked.is_ok()) << seeked;
  EXPECT_NEAR(seeked.ExtractDouble(), 4, 0.1);

  content::EvalJsResult ended = content::EvalJs(web_contents(), "playToEnd()");
  ASSERT_TRUE(ended.is_ok()) << ended;
  EXPECT_TRUE(ended.ExtractBool());
}

// Dolby Digital Plus (E-AC-3), as Netflix and Apple TV+ give Safari: Chromium
// parses it (ENABLE_PLATFORM_AC3_EAC3_AUDIO), WebKit plays it.
IN_PROC_BROWSER_TEST_F(WebKitPlayerBrowserTest, PlaysEac3) {
  EXPECT_EQ(content::EvalJs(web_contents(), "loadEac3()"), 4);
  EXPECT_EQ(WebKitPlayerPage::live_count_for_testing(), 1);
  content::EvalJsResult played =
      content::EvalJs(web_contents(), "playPast(1)");
  ASSERT_TRUE(played.is_ok()) << played;
}

// The player goes with its document (a page in the back/forward cache
// keeps its document, and its player, until it's evicted).
IN_PROC_BROWSER_TEST_F(WebKitPlayerBrowserTest, GoesWithThePage) {
  content::DisableBackForwardCacheForTesting(
      web_contents(), content::BackForwardCache::TEST_REQUIRES_NO_CACHING);
  ASSERT_TRUE(content::EvalJs(web_contents(), "load()").is_ok());
  EXPECT_EQ(WebKitPlayerPage::live_count_for_testing(), 1);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/init.mp4")));
  EXPECT_EQ(WebKitPlayerPage::live_count_for_testing(), 0);
}

class WebKitPlayerDisabledBrowserTest : public WebKitPlayerBrowserTestBase {
 public:
  WebKitPlayerDisabledBrowserTest() : WebKitPlayerBrowserTestBase(false) {}
};

// Elsewhere, Chromium decodes it itself (AudioToolbox, in the GPU process).
IN_PROC_BROWSER_TEST_F(WebKitPlayerDisabledBrowserTest, ChromiumPlaysEac3) {
  EXPECT_EQ(content::EvalJs(web_contents(), "loadEac3()"), 4);
  content::EvalJsResult played =
      content::EvalJs(web_contents(), "playPast(1)");
  ASSERT_TRUE(played.is_ok()) << played;
  EXPECT_EQ(WebKitPlayerPage::live_count_for_testing(), 0);
}

IN_PROC_BROWSER_TEST_F(WebKitPlayerDisabledBrowserTest, UsesChromium) {
  content::EvalJsResult loaded = content::EvalJs(web_contents(), "load()");
  ASSERT_TRUE(loaded.is_ok()) << loaded;
  EXPECT_EQ(loaded.ExtractString(),
            R"({"duration":6,"width":1280,"height":720})");
  content::EvalJsResult played =
      content::EvalJs(web_contents(), "playPast(1)");
  ASSERT_TRUE(played.is_ok()) << played;
  EXPECT_EQ(WebKitPlayerPage::live_count_for_testing(), 0);
}

// HLS given as the element's src on a WebKit player site (Prime Video's
// way, docs/design/webkit-player.md "Native HLS"): WebKit loads and plays
// it, with the page at www.primevideo.com and the playlist on loopback,
// where WebKit fetches it from.
class WebKitUrlPlayerBrowserTestBase : public InProcessBrowserTest {
 public:
  explicit WebKitUrlPlayerBrowserTestBase(bool setting_on)
      : setting_on_(setting_on) {
    features_.InitAndEnableFeature(kCompassWebKitPlayer);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    browser()->GetProfile()->GetPrefs()->SetBoolean(
        compass::prefs::kWebKitPlayerEnabled, setting_on_);
    host_resolver()->AddRule("*", "127.0.0.1");
    base::FilePath root;
    ASSERT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
    root = root.AppendASCII("compass/media/webkit/test/data");
    embedded_test_server()->ServeFilesFromDirectory(root);
    ASSERT_TRUE(embedded_test_server()->Start());
    site_.SetCertHostnames({"www.primevideo.com"});
    site_.ServeFilesFromDirectory(root);
    ASSERT_TRUE(site_.Start());
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), site_.GetURL("www.primevideo.com", "/hls.html")));
  }

 protected:
  content::WebContents* web_contents() {
    return browser()->GetTabStripModel()->GetActiveWebContents();
  }

  GURL site_url(const std::string& path) {
    return site_.GetURL("www.primevideo.com", path);
  }

  // On loopback by its IP address, which WebKit reaches without Chromium's
  // host rules.
  std::string PlaylistUrl() {
    return "http://127.0.0.1:" +
           base::NumberToString(embedded_test_server()->port()) +
           "/hls.m3u8";
  }

 private:
  const bool setting_on_;
  base::test::ScopedFeatureList features_;
  net::EmbeddedTestServer site_{net::EmbeddedTestServer::TYPE_HTTPS};
};

class WebKitUrlPlayerBrowserTest : public WebKitUrlPlayerBrowserTestBase {
 public:
  WebKitUrlPlayerBrowserTest() : WebKitUrlPlayerBrowserTestBase(true) {}
};

IN_PROC_BROWSER_TEST_F(WebKitUrlPlayerBrowserTest, PlaysWithAPicture) {
  content::EvalJsResult loaded =
      content::EvalJs(web_contents(), "load('" + PlaylistUrl() + "')");
  ASSERT_TRUE(loaded.is_ok()) << loaded;
  EXPECT_EQ(loaded.ExtractString(),
            R"({"duration":6,"width":1280,"height":720})");
  EXPECT_EQ(WebKitPlayerPage::live_count_for_testing(), 1);

  // The pipeline has a video stream, so the element shows WebKit's picture
  // (it played black when it reported audio only).
  EXPECT_EQ(content::EvalJs(web_contents(), "hasVideo()"), true);

  content::EvalJsResult played =
      content::EvalJs(web_contents(), "playPast(1)");
  ASSERT_TRUE(played.is_ok()) << played;
  EXPECT_GT(played.ExtractDouble(), 1);

  content::EvalJsResult seeked = content::EvalJs(web_contents(), "seekTo(4)");
  ASSERT_TRUE(seeked.is_ok()) << seeked;
  EXPECT_NEAR(seeked.ExtractDouble(), 4, 0.1);
}

// A playlist the page wrote itself, as a data: URL with absolute segment
// URLs (Spotify's way): WebKit plays it as Safari does. Chromium's FFmpeg
// demuxer finds HLS in it and falls back to the URL player.
IN_PROC_BROWSER_TEST_F(WebKitUrlPlayerBrowserTest, PlaysADataUrlPlaylist) {
  std::string base = PlaylistUrl();
  base.erase(base.rfind("hls.m3u8"));
  const std::string load = base::StrCat(
      {"load('data:application/vnd.apple.mpegurl;base64,' + btoa([",
       "'#EXTM3U', '#EXT-X-VERSION:7', '#EXT-X-TARGETDURATION:6',",
       "'#EXT-X-PLAYLIST-TYPE:VOD', '#EXT-X-INDEPENDENT-SEGMENTS',",
       "'#EXT-X-MAP:URI=\"", base, "init.mp4\"', '#EXTINF:6.0,', '", base,
       "seg0.m4s', '#EXT-X-ENDLIST'].join('\\n')))"});
  content::EvalJsResult loaded = content::EvalJs(web_contents(), load);
  ASSERT_TRUE(loaded.is_ok()) << loaded;
  EXPECT_EQ(loaded.ExtractString(),
            R"({"duration":6,"width":1280,"height":720})");
  EXPECT_EQ(WebKitPlayerPage::live_count_for_testing(), 1);
  content::EvalJsResult played =
      content::EvalJs(web_contents(), "playPast(1)");
  ASSERT_TRUE(played.is_ok()) << played;
  EXPECT_GT(played.ExtractDouble(), 1);
}

// The element has WebKit's audio tracks (the playlist's renditions), and
// the page picks one with them, as Prime Video's player does.
IN_PROC_BROWSER_TEST_F(WebKitUrlPlayerBrowserTest, HasWebKitsAudioTracks) {
  std::string url = PlaylistUrl();
  url.replace(url.rfind("hls.m3u8"), 8, "hls_multi.m3u8");
  ASSERT_TRUE(content::EvalJs(web_contents(), "load('" + url + "')").is_ok());
  EXPECT_EQ(content::EvalJs(web_contents(), "audioTracks()"),
            R"([{"label":"English","language":"en","enabled":true},)"
            R"({"label":"Italiano","language":"it","enabled":false}])");

  EXPECT_EQ(content::EvalJs(web_contents(), "selectAudioTrack('Italiano')"),
            R"([{"label":"English","language":"en","enabled":false},)"
            R"({"label":"Italiano","language":"it","enabled":true}])");
  content::EvalJsResult played =
      content::EvalJs(web_contents(), "playPast(1)");
  ASSERT_TRUE(played.is_ok()) << played;
}

// WebKit's sound doesn't go through Chromium's audio service: the tab says
// it's playing audio while it's audible, and stops when the element pauses.
IN_PROC_BROWSER_TEST_F(WebKitUrlPlayerBrowserTest, TabIsAudible) {
  std::string url = PlaylistUrl();
  url.replace(url.rfind("hls.m3u8"), 8, "hls_multi.m3u8");
  ASSERT_TRUE(content::EvalJs(web_contents(), "load('" + url + "')").is_ok());
  EXPECT_FALSE(web_contents()->IsCurrentlyAudible());
  ASSERT_TRUE(content::ExecJs(web_contents(), "video.muted = false"));
  ASSERT_TRUE(content::EvalJs(web_contents(), "playPast(0.5)").is_ok());
  while (!web_contents()->IsCurrentlyAudible()) {
    base::RunLoop loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, loop.QuitClosure(), base::Milliseconds(50));
    loop.Run();
  }
  // Muting the tab mutes WebKit; the tab still shows it's playing audio
  // (muted), as for Chromium's own players.
  web_contents()->SetAudioMuted(true);
  ASSERT_TRUE(content::EvalJs(web_contents(), "playPast(1)").is_ok());
  EXPECT_TRUE(web_contents()->IsCurrentlyAudible());
  ASSERT_TRUE(content::ExecJs(web_contents(), "video.pause()"));
  while (web_contents()->IsCurrentlyAudible()) {
    base::RunLoop loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, loop.QuitClosure(), base::Milliseconds(50));
    loop.Run();
  }
}

// A new source while the tab is audible (Disney+ moves from its intro to the
// title on a new MediaSource): the old player goes, and the tab's audible
// state with it, without upsetting the tab's audio monitor.
IN_PROC_BROWSER_TEST_F(WebKitUrlPlayerBrowserTest, NewSourceWhileAudible) {
  std::string url = PlaylistUrl();
  url.replace(url.rfind("hls.m3u8"), 8, "hls_multi.m3u8");
  ASSERT_TRUE(content::EvalJs(web_contents(), "load('" + url + "')").is_ok());
  ASSERT_TRUE(content::ExecJs(web_contents(), "video.muted = false"));
  ASSERT_TRUE(content::EvalJs(web_contents(), "playPast(0.5)").is_ok());
  while (!web_contents()->IsCurrentlyAudible()) {
    base::RunLoop loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, loop.QuitClosure(), base::Milliseconds(50));
    loop.Run();
  }
  for (int i = 0; i < 3; ++i) {
    ASSERT_TRUE(
        content::EvalJs(web_contents(), "load('" + url + "')").is_ok());
    ASSERT_TRUE(content::EvalJs(web_contents(), "playPast(0.5)").is_ok());
  }
  // And the tab closing while it plays.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
}

// When WebKit's web content process ends (a crash), the element errs, as
// for a decoder crash, and the site's player can play again: the document
// makes a new player page.
IN_PROC_BROWSER_TEST_F(WebKitUrlPlayerBrowserTest, RecoversFromAWebKitCrash) {
  ASSERT_TRUE(
      content::EvalJs(web_contents(), "load('" + PlaylistUrl() + "')").is_ok());
  ASSERT_TRUE(content::EvalJs(web_contents(), "playPast(0.5)").is_ok());
  WebKitPlayerPage::KillAllForTesting();
  EXPECT_EQ(content::EvalJs(web_contents(), "errored()"),
            3);  // MEDIA_ERR_DECODE
  content::EvalJsResult loaded =
      content::EvalJs(web_contents(), "load('" + PlaylistUrl() + "')");
  ASSERT_TRUE(loaded.is_ok()) << loaded;
  content::EvalJsResult played =
      content::EvalJs(web_contents(), "playPast(1)");
  ASSERT_TRUE(played.is_ok()) << played;
}

// What Prime Video kept from before it saw Safari (an SD cap) goes the
// first time its page presents as Safari, and only then.
IN_PROC_BROWSER_TEST_F(WebKitUrlPlayerBrowserTest, ClearsStaleSiteDataOnce) {
  const char kKey[] = "xp.drm_allowed_playback_quality";
  ASSERT_TRUE(content::ExecJs(
      web_contents(), base::StrCat({"localStorage.removeItem('compass."
                                    "safariSince');localStorage.setItem('",
                                    kKey, "', 'SD')"})));
  ASSERT_TRUE(content::ExecJs(web_contents(), "location.reload()"));
  ASSERT_TRUE(content::WaitForLoadStop(web_contents()));
  EXPECT_EQ(content::EvalJs(web_contents(),
                            base::StrCat({"localStorage.getItem('", kKey,
                                          "')"})),
            base::Value());
  ASSERT_TRUE(content::ExecJs(
      web_contents(),
      base::StrCat({"localStorage.setItem('", kKey, "', 'SD')"})));
  ASSERT_TRUE(content::ExecJs(web_contents(), "location.reload()"));
  ASSERT_TRUE(content::WaitForLoadStop(web_contents()));
  EXPECT_EQ(content::EvalJs(web_contents(),
                            base::StrCat({"localStorage.getItem('", kKey,
                                          "')"})),
            "SD");
}

// FairPlay takes Dolby Digital Plus audio, as in Safari (Netflix and Apple
// TV+ ask for it before they offer 5.1).
IN_PROC_BROWSER_TEST_F(WebKitUrlPlayerBrowserTest, FairPlayTakesEac3) {
  EXPECT_EQ(content::EvalJs(web_contents(), R"(
      navigator.requestMediaKeySystemAccess('com.apple.fps', [{
        initDataTypes: ['cenc'],
        audioCapabilities: [{contentType: 'audio/mp4; codecs="ec-3"'}],
        videoCapabilities: [{contentType: 'video/mp4; codecs="avc1.640028"'}],
      }]).then((access) =>
          access.getConfiguration().audioCapabilities[0].contentType,
          (e) => e.name))"),
            R"(audio/mp4; codecs="ec-3")");
}

// The site information popup's switch: a site Compass doesn't list plays
// its protected video with WebKit once the user turns it on (its next page
// presents as Safari), and a listed one stops once turned off.
IN_PROC_BROWSER_TEST_F(WebKitUrlPlayerBrowserTest, PerSiteSwitch) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  net::EmbeddedTestServer other(net::EmbeddedTestServer::TYPE_HTTPS);
  other.SetCertHostnames({"video.example.com"});
  base::FilePath root;
  ASSERT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
  other.ServeFilesFromDirectory(
      root.AppendASCII("compass/media/webkit/test/data"));
  ASSERT_TRUE(other.Start());
  const GURL page = other.GetURL("video.example.com", "/hls.html");
  const char kVendor[] = "navigator.vendor";

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page));
  EXPECT_NE(content::EvalJs(web_contents(), kVendor), "Apple Computer, Inc.");

  SetWebKitPlayerFor(prefs, page, true);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page));
  EXPECT_EQ(content::EvalJs(web_contents(), kVendor), "Apple Computer, Inc.");
  ASSERT_TRUE(
      content::EvalJs(web_contents(), "load('" + PlaylistUrl() + "')").is_ok());
  EXPECT_EQ(WebKitPlayerPage::live_count_for_testing(), 1);

  // A listed site, turned off.
  const GURL listed = site_url("/hls.html");
  SetWebKitPlayerFor(prefs, listed, false);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), listed));
  EXPECT_NE(content::EvalJs(web_contents(), kVendor), "Apple Computer, Inc.");
}

// With "Play protected video with WebKit" off, the site's HLS is
// Chromium's, as before.
class WebKitUrlPlayerSettingOffBrowserTest
    : public WebKitUrlPlayerBrowserTestBase {
 public:
  WebKitUrlPlayerSettingOffBrowserTest()
      : WebKitUrlPlayerBrowserTestBase(false) {}
};

IN_PROC_BROWSER_TEST_F(WebKitUrlPlayerSettingOffBrowserTest, UsesChromium) {
  content::EvalJsResult loaded =
      content::EvalJs(web_contents(), "load('" + PlaylistUrl() + "')");
  ASSERT_TRUE(loaded.is_ok()) << loaded;
  EXPECT_EQ(loaded.ExtractString(),
            R"({"duration":6,"width":1280,"height":720})");
  content::EvalJsResult played =
      content::EvalJs(web_contents(), "playPast(1)");
  ASSERT_TRUE(played.is_ok()) << played;
  EXPECT_EQ(WebKitPlayerPage::live_count_for_testing(), 0);
}

}  // namespace
}  // namespace compass::webkit
