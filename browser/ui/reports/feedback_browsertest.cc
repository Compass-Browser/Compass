// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <string>
#include <vector>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/synchronization/lock.h"
#include "base/test/run_until.h"
#include "base/threading/thread_restrictions.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/toolbar/app_menu_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "compass/browser/ui/reports/crash_prompt.h"
#include "compass/browser/ui/reports/feedback_dialog.h"
#include "compass/components/compass_reports/report_uploader.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gtest/include/gtest/gtest.h"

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

// Only the text and the client fields by default: the picture and system
// info are unticked, and "See what's sent" shows the report.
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
  EXPECT_EQ(false, Eval(contents, "deepQuery('#system').checked"));
  ASSERT_TRUE(Run(contents, "deepQuery('.whats-sent').open = true;"));
  ASSERT_TRUE(WaitFor(contents,
                      "deepQuery('#preview').textContent.includes('Peek "
                      "closes')"));
  EXPECT_EQ(false, Eval(contents, "deepQuery('#preview').textContent"
                                  ".includes('system')"));

  ASSERT_TRUE(Run(contents, "deepQuery('#send').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] { return sent().size() == 1; }));
  const Sent report = sent()[0];
  EXPECT_EQ(report.path, "/v1/feedback");
  EXPECT_TRUE(report.has_nonce);
  EXPECT_NE(report.body.find("Peek closes when I scroll"), std::string::npos);
  EXPECT_EQ(report.body.find("name=\"screenshot\""), std::string::npos);
  EXPECT_EQ(report.body.find("\"system\""), std::string::npos);
  EXPECT_EQ(report.body.find("/title1.html"), std::string::npos);
  ASSERT_TRUE(WaitFor(contents, "deepQuery('#close')"));
}

// Ticked, the picture and system info go too.
IN_PROC_BROWSER_TEST_F(FeedbackBrowserTest, PictureAndSystemWhenTicked) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  content::WebContents* contents = OpenDialog(FeedbackDialogMode::kFeedback);
  ASSERT_TRUE(WaitFor(contents, "deepQuery('#screenshot')"));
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
  EXPECT_NE(sent()[0].body.find("\"system\""), std::string::npos);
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
}  // namespace compass
