// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// ProtectedVideoHost: a page's Widevine failure moves its site
// (docs/design/webkit-player.md, docs/design/present-as-edge.md).

#include "compass/media/webkit/browser/protected_video_host.h"

#include <optional>
#include <string>

#include "base/files/file_path.h"
#include "base/path_service.h"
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
#include "content/public/test/test_navigation_observer.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::webkit {
namespace {

constexpr char kSite[] = "video.example.com";

class ProtectedVideoHostBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    base::FilePath root;
    ASSERT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
    site_.SetCertHostnames({kSite});
    site_.ServeFilesFromDirectory(
        root.AppendASCII("compass/media/webkit/test/data"));
    ASSERT_TRUE(site_.Start());
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(),
                                             site_.GetURL(kSite, "/mse.html")));
  }

 protected:
  content::WebContents* web_contents() {
    return browser()->GetTabStripModel()->GetActiveWebContents();
  }
  PrefService* prefs() { return browser()->GetProfile()->GetPrefs(); }

  // The page's report, as WebKitCdmFactory sends it.
  void Report(mojom::WidevineFailure failure) {
    mojo::Remote<mojom::ProtectedVideoHost> host;
    BindProtectedVideoHost(web_contents()->GetPrimaryMainFrame(),
                           host.BindNewPipeAndPassReceiver());
    host->OnWidevineFailure(failure, /*can_present_as_edge=*/true,
                            mojom::ProtectedMedia::kVideo);
    host.FlushForTesting();
  }

 private:
  net::EmbeddedTestServer site_{net::EmbeddedTestServer::TYPE_HTTPS};
};

// The site is saved with its failure and the tab loads it again, now as
// one of the protected video sites.
IN_PROC_BROWSER_TEST_F(ProtectedVideoHostBrowserTest, MovesTheSite) {
  if (!IsProtectedVideoSitesAvailable()) {
    GTEST_SKIP() << "no protected video sites on this machine";
  }
  content::TestNavigationObserver reload(web_contents());
  Report(mojom::WidevineFailure::kLicenceRefused);
  reload.Wait();
  EXPECT_EQ(*prefs()
                 ->GetDict(prefs::kWebKitPlayerAutoSites)
                 .FindString("example.com"),
            "licence-refused");
  EXPECT_TRUE(IsWebKitPlayerSite(browser()->GetProfile(),
                                 web_contents()->GetLastCommittedURL()));
}

// Moved, then turned off by the user: later failures leave it off.
IN_PROC_BROWSER_TEST_F(ProtectedVideoHostBrowserTest, UserChoiceWins) {
  if (!IsProtectedVideoSitesAvailable()) {
    GTEST_SKIP() << "no protected video sites on this machine";
  }
  content::TestNavigationObserver reload(web_contents());
  Report(mojom::WidevineFailure::kLicenceRefused);
  reload.Wait();
  const GURL url = web_contents()->GetLastCommittedURL();
  SetWebKitPlayerFor(prefs(), url, false);
  ASSERT_FALSE(IsWebKitPlayerSite(browser()->GetProfile(), url));

  Report(mojom::WidevineFailure::kNoLicence);
  EXPECT_FALSE(IsWebKitPlayerSite(browser()->GetProfile(), url));
  EXPECT_EQ(prefs()->GetDict(prefs::kWebKitPlayerSites).FindBool("example.com"),
            std::optional<bool>(false));
}

}  // namespace
}  // namespace compass::webkit
