// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// God mode's tools (docs/design/claude.md, "God mode"): settings through the
// catalog, extensions, and an unpacked extension's files, worker and
// content script.

#include "compass/browser/ui/claude/claude_god.h"

#include <memory>
#include <string>
#include <vector>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/claude/claude_prefs.h"
#include "compass/browser/claude/claude_tools.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/claude/claude_tabs.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::claude {
namespace {

using ::testing::HasSubstr;
using ::testing::Not;

class ClaudeGodBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), embedded_test_server()->GetURL("/title1.html")));
    tools_ = std::make_unique<ClaudeTools>(
        std::make_unique<ClaudeTabs>(browser()->GetProfile(), browser()));
    tools_->SetTarget(
        browser()->tab_strip_model()->GetActiveWebContents());
    Profile* profile = browser()->GetProfile();
    // As the chat asks: "Don't ask again" answers first.
    tools_->SetFiles(
        base::BindRepeating([] { return FilesConfig(); }),
        base::BindLambdaForTesting(
            [this, profile](ApprovalRequest request,
                            base::OnceCallback<void(bool)> done) {
              if (GodAlwaysAllowed(profile, request.remember_key)) {
                std::move(done).Run(true);
                return;
              }
              asked_.push_back(request);
              if (remember_) {
                RememberGodApproval(profile, request.remember_key);
              }
              std::move(done).Run(allow_);
            }));
    tools_->SetGod(std::make_unique<ClaudeGod>(base::BindLambdaForTesting(
                       [profile]() -> Profile* { return profile; })),
                   base::BindLambdaForTesting([profile] {
                     return profile->GetPrefs()->GetBoolean(prefs::kGodMode);
                   }));
  }

  void TearDownOnMainThread() override {
    tools_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  PrefService* prefs() { return browser()->GetProfile()->GetPrefs(); }

  ToolResult Run(const std::string& name, const std::string& input = "{}") {
    std::optional<base::DictValue> dict =
        base::JSONReader::ReadDict(input, base::JSON_PARSE_RFC);
    EXPECT_TRUE(dict) << input;
    base::test::TestFuture<ToolResult> result;
    tools_->Run(name, std::move(*dict), result.GetCallback());
    return result.Take();
  }

  static std::string Text(const ToolResult& result) {
    for (const base::Value& block : result.content) {
      if (const std::string* text = block.GetDict().FindString("text")) {
        return *text;
      }
    }
    return std::string();
  }

  // An unpacked Manifest V3 extension with a service worker and a content
  // script on every page.
  const extensions::Extension* LoadExtension() {
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_TRUE(dir_.CreateUniqueTempDir());
    EXPECT_TRUE(base::WriteFile(dir_.GetPath().AppendASCII("manifest.json"),
                                R"({
      "name": "Godly", "version": "1", "manifest_version": 3,
      "background": {"service_worker": "sw.js"},
      "permissions": ["storage"],
      "host_permissions": ["http://127.0.0.1/*"],
      "content_scripts": [{"matches": ["<all_urls>"], "js": ["content.js"],
                           "run_at": "document_start"}]
    })"));
    EXPECT_TRUE(base::WriteFile(dir_.GetPath().AppendASCII("sw.js"),
                                "self.fromWorker = 'worker';"));
    EXPECT_TRUE(base::WriteFile(dir_.GetPath().AppendASCII("content.js"),
                                "window.fromContent = 7;"));
    extension_ = extensions::ChromeTestExtensionLoader(browser()->GetProfile())
                     .LoadExtension(dir_.GetPath());
    return extension_.get();
  }

  std::unique_ptr<ClaudeTools> tools_;
  std::vector<ApprovalRequest> asked_;
  bool allow_ = true;
  bool remember_ = false;
  base::ScopedTempDir dir_;
  scoped_refptr<const extensions::Extension> extension_;
};

IN_PROC_BROWSER_TEST_F(ClaudeGodBrowserTest, NeedsGodMode) {
  ToolResult result = Run("list_settings");
  EXPECT_TRUE(result.is_error);
  EXPECT_THAT(Text(result), HasSubstr("God mode"));
  // Not sent without it; sent with it.
  auto has = [](const base::ListValue& definitions, const char* name) {
    for (const base::Value& definition : definitions) {
      if (*definition.GetDict().FindString("name") == name) {
        return true;
      }
    }
    return false;
  };
  EXPECT_FALSE(has(ClaudeTools::Definitions(), "set_setting"));
  EXPECT_TRUE(has(ClaudeTools::Definitions(false, true, false, false, false,
                                           /*god=*/true),
                  "extension_run_js"));
}

IN_PROC_BROWSER_TEST_F(ClaudeGodBrowserTest, CoversTheOtherSwitches) {
  EXPECT_FALSE(prefs::BrowserScopeOn(*prefs()));
  EXPECT_FALSE(prefs::GroupOn(*prefs(), prefs::kDevTools));
  prefs()->SetBoolean(prefs::kGodMode, true);
  EXPECT_TRUE(prefs::BrowserScopeOn(*prefs()));
  EXPECT_TRUE(prefs::GroupOn(*prefs(), prefs::kDevTools));
  // Their own prefs keep their values.
  EXPECT_FALSE(prefs()->GetBoolean(prefs::kBrowserScope));
  // The browser tools run.
  EXPECT_FALSE(Run("list_tabs").is_error);
}

IN_PROC_BROWSER_TEST_F(ClaudeGodBrowserTest, ChangesSettings) {
  prefs()->SetBoolean(prefs::kGodMode, true);
  const std::string list =
      Text(Run("list_settings", R"({"query": "tab previews"})"));
  EXPECT_THAT(list, HasSubstr(compass::prefs::kTabPreviewsEnabled));
  EXPECT_THAT(list, Not(HasSubstr("compass.claude.browser_scope")));

  // An ordinary one changes at once, with what Undo needs.
  ToolResult changed =
      Run("set_setting",
          R"({"name": "compass.tab_previews.enabled", "value": false})");
  ASSERT_FALSE(changed.is_error) << Text(changed);
  EXPECT_TRUE(asked_.empty());
  EXPECT_FALSE(prefs()->GetBoolean(compass::prefs::kTabPreviewsEnabled));
  ASSERT_TRUE(changed.setting_change);
  ClaudeGod god(base::BindLambdaForTesting(
      [this]() -> Profile* { return browser()->GetProfile(); }));
  EXPECT_TRUE(god.UndoSetting(*changed.setting_change));
  EXPECT_TRUE(prefs()->GetBoolean(compass::prefs::kTabPreviewsEnabled));

  // Wrong types, unknown names, and Claude's own permissions are refused.
  EXPECT_TRUE(Run("set_setting",
                  R"({"name": "compass.tab_previews.enabled", "value": 1})")
                  .is_error);
  EXPECT_TRUE(
      Run("set_setting", R"({"name": "no.such.pref", "value": true})")
          .is_error);
  ToolResult own = Run(
      "set_setting", R"({"name": "compass.claude.god_mode", "value": false})");
  EXPECT_TRUE(own.is_error);
  EXPECT_THAT(Text(own), HasSubstr("the user's to change"));
  EXPECT_TRUE(prefs()->GetBoolean(prefs::kGodMode));

  // A risky one asks; "Don't ask again" skips the next question.
  remember_ = true;
  ASSERT_FALSE(Run("set_setting",
                   R"({"name": "enable_do_not_track", "value": true})")
                   .is_error);
  ASSERT_EQ(asked_.size(), 1u);
  EXPECT_EQ(asked_[0].remember_key, "set_setting:enable_do_not_track");
  remember_ = false;
  ASSERT_FALSE(Run("set_setting",
                   R"({"name": "enable_do_not_track", "value": false})")
                   .is_error);
  EXPECT_EQ(asked_.size(), 1u);

  // Denied, nothing changes.
  allow_ = false;
  EXPECT_TRUE(Run("set_setting",
                  R"({"name": "https_only_mode_enabled", "value": true})")
                  .is_error);
}

IN_PROC_BROWSER_TEST_F(ClaudeGodBrowserTest, ExtensionsFilesAndCode) {
  prefs()->SetBoolean(prefs::kGodMode, true);
  const extensions::Extension* extension = LoadExtension();
  ASSERT_TRUE(extension);
  const std::string id = extension->id();
  auto with_id = [&](const std::string& rest = "") {
    return "{\"id\": \"" + id + "\"" + rest + "}";
  };

  EXPECT_THAT(Text(Run("list_extensions")), HasSubstr(id));

  // Its files, inside its folder only.
  EXPECT_THAT(Text(Run("list_extension_files", with_id())),
              HasSubstr("sw.js"));
  EXPECT_THAT(Text(Run("read_extension_file",
                       with_id(R"(, "path": "manifest.json")"))),
              HasSubstr("Godly"));
  EXPECT_TRUE(
      Run("read_extension_file", with_id(R"(, "path": "../manifest.json")"))
          .is_error);

  // Its worker, started if it stopped; asks once with "Don't ask again".
  remember_ = true;
  ToolResult worker = Run(
      "extension_run_js", with_id(R"(, "code": "chrome.runtime.id + ':' + self.fromWorker")"));
  ASSERT_FALSE(worker.is_error) << Text(worker);
  EXPECT_EQ(Text(worker), "\"" + id + ":worker\"");
  ASSERT_EQ(asked_.size(), 1u);
  EXPECT_EQ(asked_[0].remember_key, "run_js:extension:" + id);
  remember_ = false;

  EXPECT_FALSE(Run("extension_run_js",
                   with_id(R"js(, "code": "console.log('hello from sw')")js"))
                   .is_error);
  EXPECT_THAT(Text(Run("extension_console", with_id())),
              HasSubstr("hello from sw"));
  EXPECT_THAT(Text(Run("list_extension_targets", with_id())),
              HasSubstr("service_worker"));
  EXPECT_EQ(asked_.size(), 1u);

  // Its content script's world on the tab, on a page loaded since.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title2.html")));
  ToolResult content = Run(
      "extension_run_js",
      with_id(R"(, "target": "content_script", "code": "window.fromContent")"));
  ASSERT_FALSE(content.is_error) << Text(content);
  EXPECT_EQ(Text(content), "7");

  // A file written, then the extension reloads with it.
  ToolResult written = Run(
      "write_extension_file",
      with_id(R"(, "path": "extra.txt", "content": "more")"));
  ASSERT_FALSE(written.is_error) << Text(written);
  EXPECT_THAT(Text(written), HasSubstr("Reloaded"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return extensions::ExtensionRegistry::Get(browser()->GetProfile())
        ->enabled_extensions()
        .Contains(id);
  }));
  EXPECT_EQ(
      Text(Run("read_extension_file", with_id(R"(, "path": "extra.txt")"))),
      "more");

  // Off at once; on and removed ask.
  const size_t before = asked_.size();
  ASSERT_FALSE(Run("set_extension_enabled", with_id(R"(, "enabled": false)"))
                   .is_error);
  EXPECT_EQ(asked_.size(), before);
  EXPECT_FALSE(extensions::ExtensionRegistry::Get(browser()->GetProfile())
                   ->enabled_extensions()
                   .Contains(id));
  ASSERT_FALSE(Run("set_extension_enabled", with_id(R"(, "enabled": true)"))
                   .is_error);
  EXPECT_EQ(asked_.size(), before + 1);
  ASSERT_FALSE(Run("uninstall_extension", with_id()).is_error);
  EXPECT_EQ(asked_.size(), before + 2);
  EXPECT_FALSE(extensions::ExtensionRegistry::Get(browser()->GetProfile())
                   ->GetInstalledExtension(id));
}

// Installs come from the Web Store; what's refused is refused before any
// download.
IN_PROC_BROWSER_TEST_F(ClaudeGodBrowserTest, InstallRefusesBadIdsAndDuplicates) {
  EXPECT_TRUE(Run("install_extension",
                  R"({"id": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"})")
                  .is_error);
  prefs()->SetBoolean(prefs::kGodMode, true);

  for (const char* bad : {"", "not-an-id", "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz",
                          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}) {
    ToolResult result =
        Run("install_extension", std::string(R"({"id": ")") + bad + "\"}");
    EXPECT_TRUE(result.is_error) << bad;
    EXPECT_THAT(Text(result), HasSubstr("isn't an extension id")) << bad;
  }

  const extensions::Extension* extension = LoadExtension();
  ASSERT_TRUE(extension);
  ToolResult again =
      Run("install_extension", "{\"id\": \"" + extension->id() + "\"}");
  EXPECT_TRUE(again.is_error);
  EXPECT_THAT(Text(again), HasSubstr("installed already"));
  EXPECT_TRUE(asked_.empty());
}

// A reload reads the folder again: a change made outside shows.
IN_PROC_BROWSER_TEST_F(ClaudeGodBrowserTest, ReloadReadsTheFolderAgain) {
  prefs()->SetBoolean(prefs::kGodMode, true);
  const extensions::Extension* extension = LoadExtension();
  ASSERT_TRUE(extension);
  const std::string id = extension->id();

  ToolResult unknown =
      Run("reload_extension", R"({"id": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"})");
  EXPECT_TRUE(unknown.is_error);
  EXPECT_THAT(Text(unknown), HasSubstr("No extension has the id"));

  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::WriteFile(dir_.GetPath().AppendASCII("manifest.json"),
                                R"({
      "name": "Godlier", "version": "2", "manifest_version": 3,
      "background": {"service_worker": "sw.js"}
    })"));
  }
  ToolResult reloaded = Run("reload_extension", "{\"id\": \"" + id + "\"}");
  ASSERT_FALSE(reloaded.is_error) << Text(reloaded);
  EXPECT_EQ(Text(reloaded), "Reloaded Godly.");
  EXPECT_TRUE(asked_.empty());

  auto* registry = extensions::ExtensionRegistry::Get(browser()->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] {
    const extensions::Extension* now =
        registry->enabled_extensions().GetByID(id);
    return now && now->name() == "Godlier";
  }));
  EXPECT_EQ(registry->enabled_extensions().GetByID(id)->VersionString(), "2");
  EXPECT_THAT(Text(Run("list_extensions")), HasSubstr("Godlier"));
}

// A worker's requests, from Claude's first use of it on; only_new (the
// default) gives each once.
IN_PROC_BROWSER_TEST_F(ClaudeGodBrowserTest, ExtensionNetwork) {
  prefs()->SetBoolean(prefs::kGodMode, true);
  const extensions::Extension* extension = LoadExtension();
  ASSERT_TRUE(extension);
  const std::string with_id = "{\"id\": \"" + extension->id() + "\"";
  // "Don't ask again" for running code in it.
  remember_ = true;

  ToolResult first = Run("extension_network", with_id + "}");
  ASSERT_FALSE(first.is_error) << Text(first);
  EXPECT_THAT(Text(first), HasSubstr("No requests yet"));

  const GURL url = embedded_test_server()->GetURL("/title3.html");
  ToolResult fetched =
      Run("extension_run_js",
          with_id + R"js(, "code": "(await fetch(')js" + url.spec() +
              R"js(')).status"})js");
  ASSERT_FALSE(fetched.is_error) << Text(fetched);
  EXPECT_EQ(Text(fetched), "200");

  // The response's event may come just after the script's answer.
  std::string requests;
  for (int i = 0; i < 50; ++i) {
    requests = Text(Run("extension_network", with_id + "}"));
    if (requests.find("/title3.html") != std::string::npos) {
      break;
    }
    base::test::TestFuture<void> wait;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, wait.GetCallback(), base::Milliseconds(100));
    ASSERT_TRUE(wait.Wait());
  }
  EXPECT_THAT(requests, HasSubstr("GET 200 "));
  EXPECT_THAT(requests, HasSubstr("/title3.html"));

  // Read once; all of them again with only_new off.
  EXPECT_THAT(Text(Run("extension_network", with_id + "}")),
              HasSubstr("No requests yet"));
  EXPECT_THAT(
      Text(Run("extension_network", with_id + R"(, "only_new": false})")),
      HasSubstr("/title3.html"));

  EXPECT_TRUE(Run("extension_network",
                  R"({"id": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"})")
                  .is_error);
}

}  // namespace
}  // namespace compass::claude
