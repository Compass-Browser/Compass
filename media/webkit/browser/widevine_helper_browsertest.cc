// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The Widevine helper's sites and CDMs in the browser, with a helper that
// can't start (docs/design/widevine-helper.md). The helper itself:
// media/webkit/widevine_helper/test/helper_test.js.

#include <string>
#include <vector>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/path_service.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/media/webkit/browser/protected_video_host.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "media/mojo/mojom/content_decryption_module.mojom.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::webkit {
namespace {

constexpr char kSite[] = "music.example.com";
constexpr char kBuiltIn[] = "www.netflix.com";

class WidevineHelperBrowserTest : public InProcessBrowserTest {
 public:
  WidevineHelperBrowserTest() {
    features_.InitWithFeatures({kCompassWidevineHelper, kCompassPresentAsEdge},
                               {});
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitchPath(
        "compass-widevine-helper",
        base::PathService::CheckedGet(base::DIR_EXE)
            .AppendASCII("no_such_helper.exe"));
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    site_.SetCertHostnames({kSite, kBuiltIn});
    site_.ServeFilesFromDirectory(
        base::PathService::CheckedGet(base::DIR_SRC_TEST_DATA_ROOT)
            .AppendASCII("compass/media/webkit/test/data"));
    ASSERT_TRUE(site_.Start());
  }

 protected:
  content::WebContents* web_contents() {
    return browser()->GetTabStripModel()->GetActiveWebContents();
  }
  void Open(const char* host) {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(),
                                             site_.GetURL(host, "/mse.html")));
  }
  void MoveSite() {
    ASSERT_TRUE(MoveToWebKitPlayerAfterWidevineFailure(
        browser()->GetProfile()->GetPrefs(), site_.GetURL(kSite, "/"),
        WidevineFailure::kLicenceRefused));
  }
  bool PresentsAsEdge() {
    return content::EvalJs(web_contents(), "navigator.userAgent")
               .ExtractString()
               .find("Edg/") != std::string::npos;
  }

  // As the renderer binds it.
  mojo::Remote<mojom::WebKitPlayerFactory> BindFactory() {
    mojo::Remote<mojom::ProtectedVideoHost> host;
    BindProtectedVideoHost(web_contents()->GetPrimaryMainFrame(),
                           host.BindNewPipeAndPassReceiver());
    mojo::Remote<mojom::WebKitPlayerFactory> factory;
    host->BindPlayerFactory(factory.BindNewPipeAndPassReceiver());
    host.FlushForTesting();
    return factory;
  }

 private:
  base::test::ScopedFeatureList features_;
  net::EmbeddedTestServer site_{net::EmbeddedTestServer::TYPE_HTTPS};
};

// A site whose Widevine failed plays in the helper and stays Compass; the
// built-in ones still present as Edge.
IN_PROC_BROWSER_TEST_F(WidevineHelperBrowserTest, Sites) {
  Profile* profile = browser()->GetProfile();
  Open(kSite);
  const GURL url = web_contents()->GetLastCommittedURL();
  EXPECT_FALSE(IsWidevineHelperSite(profile, url));
  MoveSite();
  EXPECT_TRUE(IsWidevineHelperSite(profile, url));
  Open(kSite);
  EXPECT_FALSE(PresentsAsEdge());

  SetWebKitPlayerFor(profile->GetPrefs(), url, false);
  EXPECT_FALSE(IsWidevineHelperSite(profile, url));

  Open(kBuiltIn);
  EXPECT_FALSE(
      IsWidevineHelperSite(profile, web_contents()->GetLastCommittedURL()));
  EXPECT_TRUE(PresentsAsEdge());
}

// Only the helper's sites get its CDMs; elsewhere Compass's own Widevine
// plays.
IN_PROC_BROWSER_TEST_F(WidevineHelperBrowserTest, CdmsOnlyOnItsSites) {
  Open(kSite);
  mojo::Remote<mojom::WebKitPlayerFactory> factory = BindFactory();
  base::test::TestFuture<
      mojo::PendingRemote<media::mojom::ContentDecryptionModule>,
      media::mojom::CdmContextPtr>
      cdm;
  factory->CreateCdm(cdm.GetCallback());
  EXPECT_FALSE(std::get<0>(cdm.Take()).is_valid());
}

// A helper that can't start: the site's request fails rather than waits.
IN_PROC_BROWSER_TEST_F(WidevineHelperBrowserTest, HelperMissing) {
  MoveSite();
  Open(kSite);
  mojo::Remote<mojom::WebKitPlayerFactory> factory = BindFactory();
  base::test::TestFuture<
      mojo::PendingRemote<media::mojom::ContentDecryptionModule>,
      media::mojom::CdmContextPtr>
      created;
  factory->CreateCdm(created.GetCallback());
  auto [remote, context] = created.Take();
  ASSERT_TRUE(remote.is_valid());
  ASSERT_TRUE(context && context->cdm_id);

  mojo::Remote<media::mojom::ContentDecryptionModule> cdm(std::move(remote));
  base::test::TestFuture<media::mojom::CdmPromiseResultPtr, const std::string&>
      session;
  cdm->CreateSessionAndGenerateRequest(media::CdmSessionType::kTemporary,
                                       media::EmeInitDataType::CENC,
                                       {1, 2, 3}, session.GetCallback());
  EXPECT_FALSE(session.Get<0>()->success);
}

}  // namespace
}  // namespace compass::webkit
