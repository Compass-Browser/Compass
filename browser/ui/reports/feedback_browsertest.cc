// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/synchronization/lock.h"
#include "base/test/run_until.h"
#include "base/threading/thread_restrictions.h"
#include "build/build_config.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/toolbar/app_menu_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "components/prefs/pref_service.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "compass/browser/ui/reports/reports_service.h"
#include "chrome/browser/browser_process.h"
#include "compass/browser/ui/reports/crash_prompt.h"
#include "compass/browser/ui/views/settings_window/settings_window.h"
#include "compass/browser/ui/reports/feedback_dialog.h"
#include "compass/components/compass_reports/report_uploader.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/file_system_chooser_test_helpers.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/hit_test.h"
#include "ui/gfx/codec/jpeg_codec.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/non_client_view.h"

// The feedback form and the crash prompt (docs/design/analytics.md), against
// a fake reports server.

namespace compass {
namespace {

constexpr char kDeepQuery[] = R"(
  function deepQuery(selector, root = document) {
    const found = root.querySelector(selector);
    if (found) {
      return found;
    }
    for (const element of root.querySelectorAll('*')) {
      if (element.shadowRoot) {
        const inside = deepQuery(selector, element.shadowRoot);
        if (inside) {
          return inside;
        }
      }
    }
    return null;
  }
)";

class FeedbackBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    reports_server_.RegisterRequestHandler(base::BindRepeating(
        &FeedbackBrowserTest::Handle, base::Unretained(this)));
    ASSERT_TRUE(reports_server_.InitializeAndListen());
    command_line->AppendSwitchASCII(reports::kReportsServerSwitch,
                                    reports_server_.base_url().spec());
  }

  void SetUpOnMainThread() override {
    reports_server_.StartAcceptingConnections();
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  // The server's answers: an easy challenge, then 200 for reports.
  std::unique_ptr<net::test_server::HttpResponse> Handle(
      const net::test_server::HttpRequest& request) {
    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    response->set_content_type("application/json");
    if (request.relative_url == "/v1/challenge") {
      response->set_content(
          R"({"challenge":"1766200000000.0123456789abcdef01234567.)"
          R"(0123456789abcdef0123456789abcdef","bits":1})");
      return response;
    }
    {
      base::AutoLock lock(lock_);
      sent_.push_back({request.relative_url, request.content,
                       request.headers.count("Compass-Nonce") > 0});
    }
    response->set_content(R"({"ok":true})");
    return response;
  }

  struct Sent {
    std::string path;
    std::string body;
    bool has_nonce;
  };

  std::vector<Sent> sent() {
    base::AutoLock lock(lock_);
    return sent_;
  }

  content::WebContents* OpenDialog(FeedbackDialogMode mode) {
    ShowFeedbackDialog(browser(), mode);
    EXPECT_TRUE(base::test::RunUntil(
        [] { return GetFeedbackDialogContentsForTesting(); }));
    content::WebContents* contents = GetFeedbackDialogContentsForTesting();
    EXPECT_TRUE(content::WaitForLoadStop(contents));
    return contents;
  }

  static bool Run(content::WebContents* contents, const std::string& js) {
    return content::ExecJs(contents, std::string(kDeepQuery) + js);
  }

  static content::EvalJsResult Eval(content::WebContents* contents,
                                    const std::string& js) {
    return content::EvalJs(contents, std::string(kDeepQuery) + js);
  }

  // Waits until |expression| is truthy in the page.
  static bool WaitFor(content::WebContents* contents,
                      const std::string& expression) {
    return base::test::RunUntil([&] {
      return Eval(contents, "!!(" + expression + ")") == true;
    });
  }

  net::EmbeddedTestServer reports_server_;
  base::Lock lock_;
  std::vector<Sent> sent_;
};

// By default the text, the client fields and system info, which is ticked;
// the picture isn't, and "See what's sent" shows the report.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, SendsOnlyWhatsTicked) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  content::WebContents* contents = OpenDialog(FeedbackDialogMode::kFeedback);
  ASSERT_TRUE(WaitFor(contents, "deepQuery('#text')"));
  EXPECT_EQ(true, Eval(contents, "deepQuery('#send').disabled"));
  ASSERT_TRUE(Run(contents, R"(
    const text = deepQuery('#text');
    text.value = 'Peek closes when I scroll';
    text.dispatchEvent(new Event('input'));
  )"));
  if (Eval(contents, "!!deepQuery('#screenshot')") == true) {
    EXPECT_EQ(false, Eval(contents, "deepQuery('#screenshot').checked"));
  }
  EXPECT_EQ(true, Eval(contents, "deepQuery('#system').checked"));
  ASSERT_TRUE(Run(contents, "deepQuery('.whats-sent').open = true;"));
  ASSERT_TRUE(WaitFor(contents,
                      "deepQuery('#preview').textContent.includes('Peek "
                      "closes')"));
  EXPECT_EQ(true, Eval(contents, "deepQuery('#preview').textContent"
                                 ".includes('\"system\"')"));

  ASSERT_TRUE(Run(contents, "deepQuery('#send').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] { return sent().size() == 1; }));
  const Sent report = sent()[0];
  EXPECT_EQ(report.path, "/v1/feedback");
  EXPECT_TRUE(report.has_nonce);
  EXPECT_NE(report.body.find("Peek closes when I scroll"), std::string::npos);
  EXPECT_EQ(report.body.find("name=\"screenshot\""), std::string::npos);
  EXPECT_NE(report.body.find("\"system\""), std::string::npos);
  EXPECT_EQ(report.body.find("/title1.html"), std::string::npos);
  ASSERT_TRUE(WaitFor(contents, "deepQuery('#close')"));
}

// The picture when ticked: the whole window, not only the page. System
// info unticked stays out.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, PictureOfTheWindow) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  content::WebContents* contents = OpenDialog(FeedbackDialogMode::kFeedback);
  ASSERT_TRUE(WaitFor(contents, "deepQuery('#screenshot')"));
  // The window's proportions, not the page's: the sidebar is in it.
  const std::optional<SkBitmap> picture =
      gfx::JPEGCodec::Decode(FeedbackScreenshot());
  ASSERT_TRUE(picture.has_value());
  const gfx::Size window =
      BrowserView::GetBrowserViewForBrowser(browser())->GetWidget()
          ->GetWindowBoundsInScreen().size();
  const gfx::Size page = browser()
                             ->tab_strip_model()
                             ->GetActiveWebContents()
                             ->GetContainerBounds()
                             .size();
  EXPECT_NEAR(static_cast<double>(picture->width()) / picture->height(),
              static_cast<double>(window.width()) / window.height(), 0.05);
  EXPECT_GT(static_cast<double>(picture->width()) / picture->height(),
            static_cast<double>(page.width()) / page.height() + 0.05);
  ASSERT_TRUE(Run(contents, R"(
    const text = deepQuery('#text');
    text.value = 'Colors are off';
    text.dispatchEvent(new Event('input'));
    deepQuery('#screenshot').click();
    deepQuery('#system').click();
  )"));
  ASSERT_TRUE(WaitFor(contents, "deepQuery('.shot')"));
  ASSERT_TRUE(Run(contents, "deepQuery('#send').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] { return sent().size() == 1; }));
  EXPECT_NE(sent()[0].body.find("name=\"screenshot\""), std::string::npos);
  EXPECT_NE(sent()[0].body.find("Content-Type: image/jpeg"),
            std::string::npos);
  EXPECT_EQ(sent()[0].body.find("\"system\""), std::string::npos);
}

// The user's own images, with the window's picture, go as one JPEG, one
// under the other; what isn't an image says so and stays out.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, OwnImages) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  content::WebContents* contents = OpenDialog(FeedbackDialogMode::kFeedback);
  ASSERT_TRUE(WaitFor(contents, "deepQuery('#addImages')"));
  ASSERT_TRUE(WaitFor(contents, "deepQuery('#screenshot')"));
  // Pasted, as an image copied elsewhere is: red, then blue, then text that
  // claims to be an image.
  ASSERT_TRUE(Run(contents, R"((async () => {
    const paste = files => {
      const data = new DataTransfer();
      files.forEach(file => data.items.add(file));
      deepQuery('#text').dispatchEvent(new ClipboardEvent('paste', {
        clipboardData: data, bubbles: true, composed: true,
        cancelable: true}));
    };
    const image = async (color, width, height) => {
      const canvas = document.createElement('canvas');
      canvas.width = width;
      canvas.height = height;
      const context = canvas.getContext('2d');
      context.fillStyle = color;
      context.fillRect(0, 0, width, height);
      const blob = await new Promise(r => canvas.toBlob(r, 'image/png'));
      return new File([blob], color + '.png', {type: 'image/png'});
    };
    paste([await image('#f00', 300, 200), await image('#00f', 3200, 1600),
           new File(['nope'], 'x.png', {type: 'image/png'})]);
    const text = deepQuery('#text');
    text.value = 'Look at these';
    text.dispatchEvent(new Event('input'));
  })())"));
  ASSERT_TRUE(WaitFor(contents, "deepQuery('#imageFailed')"));
  EXPECT_EQ(2, Eval(contents, "deepQuery('.images').children.length"));
  ASSERT_TRUE(Run(contents, "deepQuery('#screenshot').click();"));
  ASSERT_TRUE(WaitFor(contents, "deepQuery('.shot')"));
  const std::optional<SkBitmap> shot =
      gfx::JPEGCodec::Decode(FeedbackScreenshot());
  ASSERT_TRUE(shot.has_value());
  ASSERT_TRUE(Run(contents, "deepQuery('#send').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] { return sent().size() == 1; }));

  const std::string body = sent()[0].body;
  const size_t part = body.find("; name=\"screenshot\"");
  ASSERT_NE(part, std::string::npos);
  EXPECT_EQ(body.find("; name=\"screenshot\"", part + 1), std::string::npos);
  const size_t start = body.find("\r\n\r\n", part) + 4;
  const std::string jpeg =
      body.substr(start, body.rfind("\r\n--", body.size() - 4) - start);
  const std::optional<SkBitmap> picture =
      gfx::JPEGCodec::Decode(base::as_byte_span(jpeg));
  ASSERT_TRUE(picture.has_value());
  // The blue one made 1600 by 800.
  EXPECT_EQ(picture->width(), std::max(1600, shot->width()));
  EXPECT_EQ(picture->height(), shot->height() + 16 + 200 + 16 + 800);
  const SkColor red = picture->getColor(150, shot->height() + 16 + 100);
  EXPECT_GT(SkColorGetR(red), 200u);
  EXPECT_LT(SkColorGetB(red), 60u);
  const SkColor blue = picture->getColor(800, picture->height() - 400);
  EXPECT_GT(SkColorGetB(blue), 200u);
  EXPECT_LT(SkColorGetR(blue), 60u);
}

// Add images… opens the file chooser, and a thumbnail can be taken out.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, PicksAndRemovesImages) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  SkBitmap bitmap;
  bitmap.allocN32Pixels(20, 10);
  bitmap.eraseColor(SK_ColorGREEN);
  const base::FilePath file = dir.GetPath().AppendASCII("green.jpg");
  ASSERT_TRUE(base::WriteFile(file, *gfx::JPEGCodec::Encode(bitmap, 90)));
  content::ScopedSelectFileDialogFactory chooser(
      std::vector<base::FilePath>{file});

  content::WebContents* contents = OpenDialog(FeedbackDialogMode::kFeedback);
  ASSERT_TRUE(WaitFor(contents, "deepQuery('#addImages')"));
  // Run() is a user gesture, which the chooser needs.
  ASSERT_TRUE(Run(contents, "deepQuery('#addImages').click();"));
  ASSERT_TRUE(WaitFor(contents, "deepQuery('.image img')"));
  ASSERT_TRUE(Run(contents, "deepQuery('.remove').click();"));
  EXPECT_TRUE(WaitFor(contents, "!deepQuery('.image')"));
}

// The crash prompt lists the crashes unticked; only the ticked one is sent,
// with its dump and the note.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, SendsOnlyTheTickedCrash) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath first = dir.GetPath().AppendASCII("a.dmp");
  const base::FilePath second = dir.GetPath().AppendASCII("b.dmp");
  ASSERT_TRUE(base::WriteFile(first, "MDMP first dump"));
  ASSERT_TRUE(base::WriteFile(second, "MDMP second dump"));
  SetPromptCrashesForTesting({
      {"aaaaaaaa-0000-0000-0000-000000000001", base::Time::Now(), "renderer",
       15, first},
      {"aaaaaaaa-0000-0000-0000-000000000002", base::Time::Now(), "browser",
       16, second},
  });

  content::WebContents* contents = OpenDialog(FeedbackDialogMode::kCrashes);
  ASSERT_TRUE(WaitFor(contents, "deepQuery('input[data-id]')"));
  EXPECT_EQ(false, Eval(contents, "[...document.querySelector("
                                  "'compass-feedback-app').shadowRoot"
                                  ".querySelectorAll('input[data-id]')]"
                                  ".some(i => i.checked)"));
  EXPECT_EQ(true, Eval(contents, "deepQuery('#send').disabled"));
  ASSERT_TRUE(Run(contents, R"(
    deepQuery('input[data-id$="2"]').click();
    const note = deepQuery('#note');
    note.value = 'Opening a PDF';
    note.dispatchEvent(new Event('input'));
  )"));
  ASSERT_TRUE(WaitFor(contents, "!deepQuery('#send').disabled"));
  ASSERT_TRUE(Run(contents, "deepQuery('#send').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] { return sent().size() == 1; }));
  const Sent crash = sent()[0];
  EXPECT_EQ(crash.path, "/v1/crash");
  EXPECT_NE(crash.body.find("MDMP second dump"), std::string::npos);
  EXPECT_EQ(crash.body.find("MDMP first dump"), std::string::npos);
  EXPECT_NE(crash.body.find("Opening a PDF"), std::string::npos);
  EXPECT_NE(crash.body.find("\"process\":\"browser\""), std::string::npos);
  SetPromptCrashesForTesting({});
}

// Don't send sends nothing.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, DontSendSendsNothing) {
  SetPromptCrashesForTesting({{"aaaaaaaa-0000-0000-0000-000000000003",
                               base::Time::Now(), "gpu", 10,
                               base::FilePath()}});
  content::WebContents* contents = OpenDialog(FeedbackDialogMode::kCrashes);
  ASSERT_TRUE(WaitFor(contents, "deepQuery('#cancel')"));
  content::WebContentsDestroyedWatcher closed(contents);
  ASSERT_TRUE(Run(contents, "deepQuery('#cancel').click();"));
  closed.Wait();
  EXPECT_TRUE(sent().empty());
  SetPromptCrashesForTesting({});
}

// From the settings window, the picture is the settings window.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, PictureOfTheSettingsWindow) {
  SettingsWindow::Show(browser()->GetProfile(), "");
  SettingsWindow* settings;
  ASSERT_TRUE(base::test::RunUntil([&] {
    settings = SettingsWindow::FromProfile(browser()->GetProfile());
    return settings && settings->widget() && settings->widget()->IsVisible();
  }));
  views::Widget* widget = settings->widget();
  ShowFeedbackDialogInNewestWindow(widget->GetNativeWindow());
  ASSERT_TRUE(base::test::RunUntil(
      [] { return GetFeedbackDialogContentsForTesting() != nullptr; }));
  const std::optional<SkBitmap> picture =
      gfx::JPEGCodec::Decode(FeedbackScreenshot());
  ASSERT_TRUE(picture.has_value());
  // Without the title bar and borders Windows draws around it.
  const gfx::Size window = widget->GetClientAreaBoundsInScreen().size();
  EXPECT_NEAR(static_cast<double>(picture->width()) / picture->height(),
              static_cast<double>(window.width()) / window.height(), 0.05);
}

// The form is a window of its own, not modal to the browser window, and
// asking again brings it to the front rather than opening another.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, OwnWindow) {
  content::WebContents* contents = OpenDialog(FeedbackDialogMode::kFeedback);
  views::Widget* form =
      views::Widget::GetTopLevelWidgetForNativeView(contents->GetNativeView());
  ASSERT_TRUE(form);
  EXPECT_FALSE(form->parent());
  EXPECT_EQ(u"Send feedback", form->widget_delegate()->GetWindowTitle());
#if BUILDFLAG(IS_MAC)
  // No title bar of its own: the page's margins drag the window, its top
  // left corner (the traffic lights' row) included.
  ASSERT_TRUE(base::test::RunUntil([&] {
    return form->non_client_view()->NonClientHitTest(gfx::Point(90, 12)) ==
           HTCAPTION;
  }));
  EXPECT_EQ(form->GetWindowBoundsInScreen(),
            form->GetClientAreaBoundsInScreen());
#endif
  ShowFeedbackDialog(browser(), FeedbackDialogMode::kFeedback);
  EXPECT_EQ(contents, GetFeedbackDialogContentsForTesting());
}

// The app menu's Send feedback…, after About, opens the form.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, AppMenuSendsFeedback) {
  AppMenuModel model(/*provider=*/nullptr, browser());
  model.Init();
  ASSERT_TRUE(model.GetIndexOfCommandId(kSendFeedbackCommand));
  EXPECT_TRUE(model.IsCommandIdEnabled(kSendFeedbackCommand));
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), kSendFeedbackCommand));
  ASSERT_TRUE(base::test::RunUntil(
      [] { return GetFeedbackDialogContentsForTesting() != nullptr; }));
}

}  // namespace
// The daily ping's more groups: a use counted where it happens, and the
// setup read as the ping is made.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, PingHasUsesAndStates) {
  g_browser_process->local_state()->SetBoolean(
      reports::prefs::kAnalyticsEnabled, true);
  chrome::Find(browser());
  const base::DictValue ping = ReportsService::Get().NextPing();
  EXPECT_EQ(ping.FindIntByDottedPath("uses.find_opens"), 1);
  EXPECT_EQ(*ping.FindStringByDottedPath("states.ai_provider"), "none");
  EXPECT_EQ(*ping.FindStringByDottedPath("states.theme"), "system");
  EXPECT_EQ(*ping.FindStringByDottedPath("states.sidebar_side"), "left");
  EXPECT_EQ(ping.FindIntByDottedPath("states.auto_archive_hours"), 12);
  EXPECT_EQ(ping.FindBoolByDottedPath("states.god_mode"), false);
  EXPECT_EQ(ping.FindIntByDottedPath("states.live_folders"), 0);
}

}  // namespace compass
