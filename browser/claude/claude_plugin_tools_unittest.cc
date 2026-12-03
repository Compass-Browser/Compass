// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The plugin tools (claude_plugin_tools.cc) against a fake PluginsDelegate:
// what's refused, what asks, what the questions say, and what reaches the
// delegate.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/json/json_reader.h"
#include "base/memory/raw_ptr.h"
#include "base/test/bind.h"
#include "base/test/test_future.h"
#include "compass/browser/claude/claude_tools.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::claude {
namespace {

using ::testing::HasSubstr;
using ::testing::Not;

// What the tools asked of the delegate.
struct Calls {
  std::vector<std::string> saved;    // main_js
  std::vector<bool> saved_session;   // grant_session
  std::vector<std::string> deleted;  // ids
  std::vector<bool> tested_preview;
  std::vector<bool> tested_session;
  std::vector<base::DictValue> tested_config;
};

class FakePlugins : public PluginsDelegate {
 public:
  explicit FakePlugins(Calls* calls) : calls_(calls) {}

  // The manifest Check() answers for; "bad" fails.
  base::DictValue checked = base::DictValue()
                                .Set("manifest", "{\"id\":\"claude.notes\"}")
                                .Set("id", "claude.notes")
                                .Set("name", "Notes")
                                .Set("kind", "both")
                                .Set("exists", false);

  base::ListValue List() override {
    return base::ListValue()
        .Append(base::DictValue()
                    .Set("id", "claude.notes")
                    .Set("name", "Notes")
                    .Set("source", "claude"))
        .Append(base::DictValue()
                    .Set("id", "store.github")
                    .Set("name", "GitHub")
                    .Set("source", "installed"));
  }
  void Get(const std::string& id, DictCallback callback) override {
    if (id != "claude.notes") {
      std::move(callback).Run(base::unexpected("No such plugin."));
      return;
    }
    std::move(callback).Run(
        base::DictValue().Set("id", id).Set("main_js", "export {}"));
  }
  base::expected<base::DictValue, std::string> Check(
      const std::string& manifest_json) override {
    if (manifest_json == "bad") {
      return base::unexpected("matches is missing");
    }
    return checked.Clone();
  }
  void Test(const std::string& manifest_json,
            const std::string& main_js,
            bool preview,
            content::WebContents* tab,
            base::DictValue config,
            bool session,
            DictCallback callback) override {
    calls_->tested_preview.push_back(preview);
    calls_->tested_session.push_back(session);
    calls_->tested_config.push_back(std::move(config));
    std::move(callback).Run(base::DictValue().Set("ok", true));
  }
  void Save(const std::string& manifest_json,
            const std::string& main_js,
            const std::string& icon_svg,
            bool grant_session,
            ChangeCallback callback) override {
    calls_->saved.push_back(main_js);
    calls_->saved_session.push_back(grant_session);
    PluginChange change;
    change.kind = "saved";
    change.id = "claude.notes";
    change.name = "Notes";
    std::move(callback).Run(std::move(change));
  }
  void Delete(const std::string& id, ChangeCallback callback) override {
    calls_->deleted.push_back(id);
    PluginChange change;
    change.kind = "deleted";
    change.id = id;
    std::move(callback).Run(std::move(change));
  }
  void Undo(const PluginChange& change,
            base::OnceCallback<void(bool)> callback) override {
    std::move(callback).Run(true);
  }

 private:
  raw_ptr<Calls> calls_;
};

class ClaudePluginToolsTest : public testing::Test {
 protected:
  void SetUp() override {
    tools_ = std::make_unique<ClaudeTools>();
    tools_->SetFiles(base::BindRepeating([] { return FilesConfig(); }),
                     base::BindLambdaForTesting(
                         [this](ApprovalRequest request,
                                base::OnceCallback<void(bool)> done) {
                           asked_.push_back(request);
                           std::move(done).Run(allow_);
                         }));
    auto plugins = std::make_unique<FakePlugins>(&calls_);
    plugins_ = plugins.get();
    tools_->SetPlugins(std::move(plugins), base::BindLambdaForTesting(
                                               [this] { return allowed_; }));
  }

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

  content::BrowserTaskEnvironment task_environment_;
  Calls calls_;
  raw_ptr<FakePlugins> plugins_ = nullptr;
  std::unique_ptr<ClaudeTools> tools_;
  std::vector<ApprovalRequest> asked_;
  bool allowed_ = true;
  bool allow_ = true;
};

TEST_F(ClaudePluginToolsTest, NeedTheSetting) {
  allowed_ = false;
  for (const char* tool : {"list_plugins", "get_plugin", "save_plugin",
                           "delete_plugin", "test_plugin"}) {
    ToolResult result = Run(tool);
    EXPECT_TRUE(result.is_error) << tool;
    EXPECT_THAT(Text(result), HasSubstr("Let Claude make plugins")) << tool;
  }
  EXPECT_TRUE(asked_.empty());
}

TEST_F(ClaudePluginToolsTest, NotAvailableWithoutADelegate) {
  ClaudeTools tools;
  base::test::TestFuture<ToolResult> result;
  tools.Run("list_plugins", base::DictValue(), result.GetCallback());
  EXPECT_TRUE(result.Get().is_error);
  EXPECT_THAT(Text(result.Get()), HasSubstr("aren't available"));
}

TEST_F(ClaudePluginToolsTest, ListsAndGets) {
  const std::string list = Text(Run("list_plugins"));
  EXPECT_THAT(list, HasSubstr("claude.notes"));
  EXPECT_THAT(list, HasSubstr("store.github"));

  ToolResult got = Run("get_plugin", R"({"id": "claude.notes"})");
  ASSERT_FALSE(got.is_error) << Text(got);
  EXPECT_THAT(Text(got), HasSubstr("export {}"));

  ToolResult missing = Run("get_plugin", R"({"id": "nope"})");
  EXPECT_TRUE(missing.is_error);
  EXPECT_EQ(Text(missing), "No such plugin.");
}

// Saving always asks, with what it reaches and its code; the session is
// granted only when the manifest asks for one.
TEST_F(ClaudePluginToolsTest, SaveAsksWithTheCodeAndReach) {
  plugins_->checked.Set("preview_sites",
                        base::ListValue().Append("a.example").Append("b.example"));
  plugins_->checked.Set("session_site", "a.example");
  plugins_->checked.Set("related_hosts", base::ListValue().Append("cdn.example"));
  plugins_->checked.Set("hosts", base::ListValue().Append("api.example"));

  allow_ = false;
  ToolResult denied = Run(
      "save_plugin", R"({"manifest": "{}", "main_js": "export const x = 1;"})");
  EXPECT_TRUE(denied.is_error);
  ASSERT_EQ(asked_.size(), 1u);
  const ApprovalRequest& asked = asked_[0];
  EXPECT_TRUE(asked.always_ask);
  EXPECT_EQ(asked.title, "Add the plugin “Notes”?");
  EXPECT_THAT(asked.detail, HasSubstr("Reads pages on a.example, b.example"));
  EXPECT_THAT(asked.detail, HasSubstr("Uses your session on a.example"));
  EXPECT_THAT(asked.detail, HasSubstr("Can also reach cdn.example"));
  EXPECT_THAT(asked.detail, HasSubstr("Its live folders reach api.example"));
  EXPECT_THAT(asked.detail, HasSubstr("turn the session off"));
  EXPECT_THAT(asked.detail, HasSubstr("main.js:\n\nexport const x = 1;"));
  EXPECT_TRUE(calls_.saved.empty());

  allow_ = true;
  plugins_->checked.Set("exists", true);
  ToolResult saved = Run(
      "save_plugin", R"({"manifest": "{}", "main_js": "export const x = 2;"})");
  ASSERT_FALSE(saved.is_error) << Text(saved);
  EXPECT_EQ(asked_.back().title, "Change the plugin “Notes”?");
  ASSERT_EQ(calls_.saved.size(), 1u);
  EXPECT_EQ(calls_.saved[0], "export const x = 2;");
  EXPECT_TRUE(calls_.saved_session[0]);
  ASSERT_TRUE(saved.plugin_change);
  EXPECT_EQ(saved.plugin_change->kind, "saved");
  EXPECT_THAT(Text(saved), HasSubstr("\"change\": \"saved\""));

  // No session site: none granted, and nothing said of one.
  plugins_->checked.Remove("session_site");
  ASSERT_FALSE(
      Run("save_plugin", R"({"manifest": "{}", "main_js": "x"})").is_error);
  EXPECT_FALSE(calls_.saved_session.back());
  EXPECT_THAT(asked_.back().detail, Not(HasSubstr("session")));
}

TEST_F(ClaudePluginToolsTest, RefusedBeforeAsking) {
  ToolResult bad =
      Run("save_plugin", R"({"manifest": "bad", "main_js": "x"})");
  EXPECT_TRUE(bad.is_error);
  EXPECT_EQ(Text(bad), "The manifest isn't valid: matches is missing");

  ToolResult empty =
      Run("save_plugin", R"({"manifest": "{}", "main_js": "  \n "})");
  EXPECT_TRUE(empty.is_error);
  EXPECT_EQ(Text(empty), "main_js is empty.");

  EXPECT_TRUE(asked_.empty());
  EXPECT_TRUE(calls_.saved.empty());
}

// Claude's and local plugins delete, after asking; installed ones don't.
TEST_F(ClaudePluginToolsTest, Deletes) {
  ToolResult installed = Run("delete_plugin", R"({"id": "store.github"})");
  EXPECT_TRUE(installed.is_error);
  EXPECT_THAT(Text(installed), HasSubstr("Settings › Plugins"));
  ToolResult unknown = Run("delete_plugin", R"({"id": "nope"})");
  EXPECT_TRUE(unknown.is_error);
  EXPECT_THAT(Text(unknown), HasSubstr("No plugin has the id nope"));
  EXPECT_TRUE(asked_.empty());

  allow_ = false;
  EXPECT_TRUE(Run("delete_plugin", R"({"id": "claude.notes"})").is_error);
  ASSERT_EQ(asked_.size(), 1u);
  EXPECT_EQ(asked_[0].title, "Delete the plugin “Notes”?");
  EXPECT_TRUE(asked_[0].always_ask);
  EXPECT_TRUE(calls_.deleted.empty());

  allow_ = true;
  ToolResult deleted = Run("delete_plugin", R"({"id": "claude.notes"})");
  ASSERT_FALSE(deleted.is_error) << Text(deleted);
  EXPECT_EQ(calls_.deleted, std::vector<std::string>{"claude.notes"});
  ASSERT_TRUE(deleted.plugin_change);
  EXPECT_EQ(deleted.plugin_change->kind, "deleted");
}

// A folder test needs no tab and no question; a preview test needs a tab.
TEST_F(ClaudePluginToolsTest, Tests) {
  ToolResult folder = Run(
      "test_plugin",
      R"({"manifest": "{}", "main_js": "x", "mode": "folder",
          "config": {"query": "q"}})");
  ASSERT_FALSE(folder.is_error) << Text(folder);
  EXPECT_THAT(Text(folder), HasSubstr("\"ok\": true"));
  ASSERT_EQ(calls_.tested_preview.size(), 1u);
  EXPECT_FALSE(calls_.tested_preview[0]);
  EXPECT_FALSE(calls_.tested_session[0]);
  EXPECT_EQ(*calls_.tested_config[0].FindString("query"), "q");
  EXPECT_TRUE(asked_.empty());

  // No tab here (no TabsDelegate): a preview can't run.
  ToolResult preview =
      Run("test_plugin", R"({"manifest": "{}", "main_js": "x"})");
  EXPECT_TRUE(preview.is_error);
  EXPECT_THAT(Text(preview), HasSubstr("needs a tab"));

  // The manifest must have what's tested.
  plugins_->checked.Set("kind", "folder");
  EXPECT_EQ(Text(Run("test_plugin", R"({"manifest": "{}", "main_js": "x"})")),
            "The manifest has no preview section.");
  plugins_->checked.Set("kind", "preview");
  EXPECT_EQ(Text(Run("test_plugin", R"({"manifest": "{}", "main_js": "x",
                                         "mode": "folder"})")),
            "The manifest says \"folder\": false.");
}

// A preview test with the user's session asks first, once per site.
TEST_F(ClaudePluginToolsTest, SessionTestAsksPerSite) {
  plugins_->checked.Set("session_site", "mail.example");
  allow_ = false;
  ToolResult denied =
      Run("test_plugin", R"({"manifest": "{}", "main_js": "x"})");
  EXPECT_TRUE(denied.is_error);
  ASSERT_EQ(asked_.size(), 1u);
  EXPECT_EQ(asked_[0].tool, "test_plugin_session:mail.example");
  EXPECT_FALSE(asked_[0].always_ask);
  EXPECT_THAT(asked_[0].title, HasSubstr("your session on mail.example"));
  EXPECT_THAT(asked_[0].detail, HasSubstr("Nothing is saved."));
  EXPECT_TRUE(calls_.tested_preview.empty());
}

}  // namespace
}  // namespace compass::claude
