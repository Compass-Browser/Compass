// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// A page whose protected audio needs the Widevine helper: the question, the
// download and its notices (docs/design/widevine-helper.md, "Installing
// it"). No download succeeds here: only the pinned file would.

#include "compass/browser/ui/audio_player/audio_player_ui.h"

#include <atomic>
#include <memory>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/toasts/toast_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/media/webkit/browser/protected_video_host.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/media/webkit/browser/widevine_helper_installer.h"
#include "compass/media/webkit/browser/widevine_helper_offer.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "compass/media/webkit/public/mojom/webkit_player.mojom.h"
#include "compass/strings/grit/compass_strings.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/dialog_delegate.h"

namespace compass {
namespace {

using mojom::ProtectedMedia;

constexpr char kSite[] = "music.example.com";
constexpr char kAssets[] = "assets.example.com";

class AudioPlayerUiBrowserTest : public InProcessBrowserTest {
 public:
  AudioPlayerUiBrowserTest() {
    features_.InitWithFeatures(
        {webkit::kCompassWidevineHelper, webkit::kCompassPresentAsEdge}, {});
  }

  void SetUp() override {
    server_.RegisterRequestHandler(base::BindRepeating(
        &AudioPlayerUiBrowserTest::Serve, base::Unretained(this)));
    server_.SetCertHostnames({kSite, kAssets});
    ASSERT_TRUE(server_.InitializeAndListen());
    InProcessBrowserTest::SetUp();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitchASCII(
        "compass-widevine-helper-url",
        server_.GetURL(kAssets, "/helper.zip").spec());
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    server_.StartAcceptingConnections();
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), server_.GetURL(kSite, "/page.html")));
  }

 protected:
  content::WebContents* web_contents() {
    return browser()->GetTabStripModel()->GetActiveWebContents();
  }
  webkit::WidevineHelperInstaller& installer() {
    return webkit::WidevineHelperInstaller::Get();
  }

  // Widevine failed on the page, as its renderer says.
  void Fail(ProtectedMedia media) {
    mojo::Remote<mojom::ProtectedVideoHost> host;
    webkit::BindProtectedVideoHost(web_contents()->GetPrimaryMainFrame(),
                                   host.BindNewPipeAndPassReceiver());
    host->OnWidevineFailure(mojom::WidevineFailure::kLicenceRefused,
                            /*can_present_as_edge=*/true, media);
    host.FlushForTesting();
    base::RunLoop().RunUntilIdle();
  }

  views::DialogDelegate* Question() {
    const std::u16string title =
        l10n_util::GetStringUTF16(IDS_COMPASS_AUDIO_PLAYER_DOWNLOAD_TITLE);
    for (views::Widget* widget : views::Widget::GetAllOwnedWidgets(
             BrowserView::GetBrowserViewForBrowser(browser())
                 ->GetNativeWindow())) {
      if (!widget->IsClosed() && widget->widget_delegate() &&
          widget->widget_delegate()->GetWindowTitle() == title) {
        return widget->widget_delegate()->AsDialogDelegate();
      }
    }
    return nullptr;
  }

  // Whether the notice shows, with this button.
  bool HasNotice(int button_id) {
    ::toasts::ToastView* notice = GetAudioPlayerNoticeForTesting();
    return notice && notice->action_button_for_testing() &&
           notice->action_button_for_testing()->GetText() ==
               l10n_util::GetStringUTF16(button_id);
  }
  void ClickNotice() {
    views::test::ButtonTestApi(
        GetAudioPlayerNoticeForTesting()->action_button_for_testing())
        .NotifyClick(ui::MouseEvent(ui::EventType::kMousePressed, gfx::Point(),
                                    gfx::Point(), ui::EventTimeForNow(), 0, 0));
  }

  std::atomic<bool> hang_ = false;
  std::atomic<int> downloads_ = 0;

 private:
  std::unique_ptr<net::test_server::HttpResponse> Serve(
      const net::test_server::HttpRequest& request) {
    if (request.relative_url == "/helper.zip") {
      ++downloads_;
      if (hang_) {
        return std::make_unique<net::test_server::HungResponse>();
      }
      auto missing = std::make_unique<net::test_server::BasicHttpResponse>();
      missing->set_code(net::HTTP_NOT_FOUND);
      return missing;
    }
    auto page = std::make_unique<net::test_server::BasicHttpResponse>();
    page->set_content_type("text/html");
    page->set_content("<title>Music</title>");
    return page;
  }

  base::test::ScopedFeatureList features_;
  net::EmbeddedTestServer server_{net::EmbeddedTestServer::TYPE_HTTPS};
};

// Yes: it downloads under a notice, whose button stops it; then the page
// isn't offered it again.
IN_PROC_BROWSER_TEST_F(AudioPlayerUiBrowserTest, DownloadsAfterYes) {
  hang_ = true;
  Fail(ProtectedMedia::kAudio);
  ASSERT_TRUE(Question());
  EXPECT_FALSE(installer().IsAllowed());
  EXPECT_EQ(downloads_, 0);

  Question()->AcceptDialog();
  EXPECT_TRUE(installer().IsAllowed());
  EXPECT_TRUE(installer().IsInstalling());
  EXPECT_TRUE(HasNotice(IDS_COMPASS_AUDIO_PLAYER_CANCEL));
  EXPECT_TRUE(base::test::RunUntil([&] { return downloads_ == 1; }));

  ClickNotice();
  EXPECT_FALSE(installer().IsInstalling());
  EXPECT_FALSE(GetAudioPlayerNoticeForTesting());

  Fail(ProtectedMedia::kAudio);
  EXPECT_FALSE(Question());
  EXPECT_FALSE(installer().IsInstalling());
}

// No: not asked again, until the site's switch asks for it.
IN_PROC_BROWSER_TEST_F(AudioPlayerUiBrowserTest, NotAskedAgainAfterNo) {
  Fail(ProtectedMedia::kUnknown);
  ASSERT_TRUE(Question());
  Question()->CancelDialog();
  EXPECT_FALSE(installer().IsAllowed());

  Fail(ProtectedMedia::kAudio);
  EXPECT_FALSE(Question());

  webkit::OfferWidevineHelper(web_contents(), /*user_asked=*/true);
  EXPECT_TRUE(Question());
}

// A page left without an answer asks again.
IN_PROC_BROWSER_TEST_F(AudioPlayerUiBrowserTest, LeavingIsNoAnswer) {
  Fail(ProtectedMedia::kAudio);
  ASSERT_TRUE(Question());
  const GURL page = web_contents()->GetLastCommittedURL();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  EXPECT_TRUE(base::test::RunUntil([&] { return !Question(); }));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page));
  Fail(ProtectedMedia::kAudio);
  EXPECT_TRUE(Question());
}

IN_PROC_BROWSER_TEST_F(AudioPlayerUiBrowserTest, TriesAgainAfterAFailure) {
  Fail(ProtectedMedia::kAudio);
  ASSERT_TRUE(Question());
  Question()->AcceptDialog();
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return HasNotice(IDS_COMPASS_AUDIO_PLAYER_TRY_AGAIN); }));
  EXPECT_EQ(downloads_, 1);

  // Allowed already: no question.
  hang_ = true;
  ClickNotice();
  EXPECT_FALSE(Question());
  EXPECT_TRUE(HasNotice(IDS_COMPASS_AUDIO_PLAYER_CANCEL));
  EXPECT_TRUE(base::test::RunUntil([&] { return downloads_ == 2; }));
}

// The helper has no picture: a video site moves to PlayReady instead.
IN_PROC_BROWSER_TEST_F(AudioPlayerUiBrowserTest, NotForVideo) {
  const GURL page = web_contents()->GetLastCommittedURL();
  Fail(ProtectedMedia::kVideo);
  EXPECT_FALSE(Question());
  Profile* profile = browser()->GetProfile();
  EXPECT_FALSE(webkit::IsWidevineHelperSite(profile, page));
  EXPECT_TRUE(webkit::IsWebKitPlayerSite(profile, page));
}

// One that moved to PlayReady before Compass had the helper goes back there
// after its next failure.
IN_PROC_BROWSER_TEST_F(AudioPlayerUiBrowserTest, VideoSiteMovedBefore) {
  const GURL page = web_contents()->GetLastCommittedURL();
  Profile* profile = browser()->GetProfile();
  ASSERT_TRUE(webkit::MoveToWebKitPlayerAfterWidevineFailure(
      profile->GetPrefs(), page, webkit::WidevineFailure::kLicenceRefused));
  EXPECT_TRUE(webkit::IsWidevineHelperSite(profile, page));

  Fail(ProtectedMedia::kVideo);
  EXPECT_FALSE(Question());
  EXPECT_FALSE(webkit::IsWidevineHelperSite(profile, page));
  EXPECT_TRUE(webkit::IsWebKitPlayerSite(profile, page));
}

}  // namespace
}  // namespace compass
