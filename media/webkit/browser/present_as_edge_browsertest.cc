// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Present as Edge on Windows (docs/design/present-as-edge.md).

#include <string>

#include "base/files/file_path.h"
#include "base/path_service.h"
#include "base/test/scoped_feature_list.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::webkit {
namespace {

constexpr char kListed[] = "www.netflix.com";
constexpr char kOther[] = "video.example.com";

// Whether the page's brands (client hints) name Edge.
constexpr char kEdgeBrand[] = R"(
  !!navigator.userAgentData &&
  navigator.userAgentData.brands.some(b => b.brand === 'Microsoft Edge'))";

// What requestMediaKeySystemAccess() gives `key_system`: "ok" or the error.
std::string AccessScript(const std::string& key_system) {
  return "navigator.requestMediaKeySystemAccess('" + key_system +
         R"(', [{initDataTypes: ['cenc'], videoCapabilities: [{contentType:
             'video/mp4; codecs="avc1.640028"'}]}]).then(() => 'ok',
             e => e.name))";
}

class PresentAsEdgeBrowserTest : public InProcessBrowserTest {
 public:
  PresentAsEdgeBrowserTest() {
    features_.InitAndEnableFeature(kCompassPresentAsEdge);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    base::FilePath root;
    ASSERT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
    site_.SetCertHostnames({kListed, kOther});
    site_.ServeFilesFromDirectory(
        root.AppendASCII("compass/media/webkit/test/data"));
    ASSERT_TRUE(site_.Start());
  }

 protected:
  content::WebContents* web_contents() {
    return browser()->GetTabStripModel()->GetActiveWebContents();
  }
  PrefService* prefs() { return browser()->GetProfile()->GetPrefs(); }

  void Open(const char* host) {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(),
                                             site_.GetURL(host, "/mse.html")));
  }
  bool PresentsAsEdge() {
    const std::string ua =
        content::EvalJs(web_contents(), "navigator.userAgent").ExtractString();
    const bool brand = content::EvalJs(web_contents(), kEdgeBrand).ExtractBool();
    EXPECT_EQ(ua.find("Edg/") != std::string::npos, brand) << ua;
    return brand;
  }

 private:
  base::test::ScopedFeatureList features_;
  net::EmbeddedTestServer site_{net::EmbeddedTestServer::TYPE_HTTPS};
};

// Listed sites get Edge's user agent and client hints; others stay
// Compass, and going back to one takes Edge's away.
IN_PROC_BROWSER_TEST_F(PresentAsEdgeBrowserTest, ListedSitesPresentAsEdge) {
  Open(kListed);
  EXPECT_TRUE(PresentsAsEdge());
  EXPECT_EQ(content::EvalJs(web_contents(), "navigator.userAgent"),
            EdgeUserAgent());
  Open(kOther);
  EXPECT_FALSE(PresentsAsEdge());
}

// The setting off: no site presents as Edge.
IN_PROC_BROWSER_TEST_F(PresentAsEdgeBrowserTest, SettingOff) {
  prefs()->SetBoolean(prefs::kWebKitPlayerEnabled, false);
  Open(kListed);
  EXPECT_FALSE(PresentsAsEdge());
}

// The site's switch, and a site moved after a Widevine failure.
IN_PROC_BROWSER_TEST_F(PresentAsEdgeBrowserTest, SwitchAndMovedSites) {
  const GURL other = GURL(std::string("https://") + kOther + "/");
  // A video site: the Widevine helper isn't for it.
  LeaveWidevineHelperForVideo(prefs(), other);
  ASSERT_TRUE(MoveToWebKitPlayerAfterWidevineFailure(
      prefs(), other, WidevineFailure::kLicenceRefused));
  Open(kOther);
  EXPECT_TRUE(PresentsAsEdge());

  SetWebKitPlayerFor(prefs(), GURL(std::string("https://") + kListed + "/"),
                     false);
  Open(kListed);
  EXPECT_FALSE(PresentsAsEdge());
}

// Edge's pages keep Widevine, as Edge has it, whether or not PlayReady is
// offered (Disney+ is sent to Widevine on Edge); other pages too.
IN_PROC_BROWSER_TEST_F(PresentAsEdgeBrowserTest, WidevineBesidePlayReady) {
  Open(kOther);
  const std::string other =
      content::EvalJs(web_contents(), AccessScript("com.widevine.alpha"))
          .ExtractString();
#if !BUILDFLAG(IS_MAC)
  // Here Widevine is a component the browser downloads: a test's new profile
  // has none.
  if (other != "ok") {
    GTEST_SKIP() << "No Widevine: " << other;
  }
#endif
  EXPECT_EQ(other, "ok");
  Open(kListed);
  EXPECT_EQ(content::EvalJs(web_contents(), AccessScript("com.widevine.alpha")),
            "ok");
}

// Edge's pages have Edge's legacy window.MSMediaKeys (edge_page.js), which
// Netflix asks before it picks PlayReady: its statics answer, Widevine is
// never a yes, and Dolby Vision never "probably". Other pages don't have it.
IN_PROC_BROWSER_TEST_F(PresentAsEdgeBrowserTest, MSMediaKeysOnEdgePages) {
  Open(kListed);
  EXPECT_EQ(content::EvalJs(web_contents(), R"(
      typeof MSMediaKeys.isTypeSupported + ' ' +
      typeof MSMediaKeys.isTypeSupportedWithFeatures)"),
            "function function");
  EXPECT_EQ(content::EvalJs(web_contents(),
                            "MSMediaKeys.isTypeSupported('com.widevine.alpha',"
                            " 'video/mp4; codecs=\"avc1.640028\"')"),
            false);
  EXPECT_EQ(content::EvalJs(web_contents(), R"(
      MSMediaKeys.isTypeSupportedWithFeatures(
          'com.microsoft.playready.recommendation.3000',
          'video/mp4;codecs="hvc1,mp4a";features="ext-profile=dvhe.05"'))"),
            "");
  Open(kOther);
  EXPECT_EQ(content::EvalJs(web_contents(), "'MSMediaKeys' in window"), false);
}

// Edge's legacy PlayReady name, com.microsoft.playready, gets what the
// default key system gets, at each robustness: PlayReady where this machine
// has it, NotSupportedError where it doesn't (media/base/key_systems_impl.cc
// patch).
IN_PROC_BROWSER_TEST_F(PresentAsEdgeBrowserTest, LegacyPlayReadyName) {
  Open(kListed);
  auto access = [&](const std::string& key_system,
                    const std::string& robustness) {
    return content::EvalJs(
               web_contents(),
               "navigator.requestMediaKeySystemAccess('" + key_system +
                   R"(', [{initDataTypes: ['cenc'], videoCapabilities: [{
                       contentType: 'video/mp4; codecs="avc1.640028"',
                       robustness: ')" +
                   robustness + R"('}]}]).then(() => 'ok', e => e.name))")
        .ExtractString();
  };
  for (const char* robustness : {"", "2000", "3000"}) {
    EXPECT_EQ(access("com.microsoft.playready", robustness),
              access("com.microsoft.playready.recommendation", robustness))
        << "robustness '" << robustness << "'";
  }
}

}  // namespace
}  // namespace compass::webkit
