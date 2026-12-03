// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The Boost tools (claude_boost_tools.cc): list_boosts, save_boost and
// delete_boost on a real BoostStore, with no tab. JavaScript to run asks
// the user every time; CSS doesn't.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/test/test_future.h"
#include "compass/browser/boosts/boost_store.h"
#include "compass/browser/claude/claude_tools.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::claude {
namespace {

using ::testing::HasSubstr;
using ::testing::Not;

class ClaudeBoostToolsTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.CreateUniqueTempDir());
    store_ = std::make_unique<boosts::BoostStore>(
        dir_.GetPath().AppendASCII("Boosts.json"));
    base::RunLoop loop;
    store_->WhenLoaded(loop.QuitClosure());
    loop.Run();
    tools_ = std::make_unique<ClaudeTools>();
    tools_->SetFiles(base::BindRepeating([] { return FilesConfig(); }),
                     base::BindLambdaForTesting(
                         [this](ApprovalRequest request,
                                base::OnceCallback<void(bool)> done) {
                           asked_.push_back(request);
                           std::move(done).Run(allow_);
                         }));
    tools_->SetBoosts(
        store_.get(), base::BindLambdaForTesting([this] { return allowed_; }),
        base::BindLambdaForTesting([this](base::OnceClosure done) {
          ++applied_;
          std::move(done).Run();
        }));
  }

  void TearDown() override {
    tools_.reset();
    store_.reset();
    task_environment_.RunUntilIdle();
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

  // The id a save_boost result gives.
  static std::string IdOf(const ToolResult& result) {
    std::optional<base::DictValue> dict = base::JSONReader::ReadDict(
        Text(result), base::JSON_PARSE_RFC);
    const std::string* id = dict ? dict->FindString("id") : nullptr;
    return id ? *id : std::string();
  }

  content::BrowserTaskEnvironment task_environment_;
  base::ScopedTempDir dir_;
  std::unique_ptr<boosts::BoostStore> store_;
  std::unique_ptr<ClaudeTools> tools_;
  std::vector<ApprovalRequest> asked_;
  bool allowed_ = true;
  bool allow_ = true;
  int applied_ = 0;
};

TEST_F(ClaudeBoostToolsTest, NeedTheSetting) {
  allowed_ = false;
  for (const char* tool : {"list_boosts", "save_boost", "delete_boost"}) {
    ToolResult result = Run(tool);
    EXPECT_TRUE(result.is_error) << tool;
    EXPECT_THAT(Text(result), HasSubstr("Let Claude make Boosts")) << tool;
  }
  EXPECT_TRUE(store_->boosts().empty());
}

TEST_F(ClaudeBoostToolsTest, NotAvailableWithoutAStore) {
  tools_->SetBoosts(nullptr, base::BindRepeating([] { return true; }), {});
  ToolResult result = Run("list_boosts");
  EXPECT_TRUE(result.is_error);
  EXPECT_THAT(Text(result), HasSubstr("aren't available"));
}

// CSS saves at once, as Claude's, with what Undo needs, and waits for the
// Boost to reach the renderers.
TEST_F(ClaudeBoostToolsTest, CssSavesWithoutAsking) {
  EXPECT_EQ(Text(Run("list_boosts")), "No Boosts yet.");

  ToolResult saved =
      Run("save_boost", R"({"match": "Example.COM", "css": "a{color:red}"})");
  ASSERT_FALSE(saved.is_error) << Text(saved);
  EXPECT_TRUE(asked_.empty());
  EXPECT_EQ(applied_, 1);
  const std::string id = IdOf(saved);
  ASSERT_FALSE(id.empty());
  EXPECT_THAT(Text(saved), HasSubstr("needs_reload"));
  ASSERT_TRUE(saved.boost_change);
  EXPECT_EQ(saved.boost_change->kind, "saved");
  EXPECT_EQ(saved.boost_change->id, id);
  EXPECT_FALSE(saved.boost_change->before);

  const boosts::Boost* boost = store_->Find(id);
  ASSERT_TRUE(boost);
  EXPECT_EQ(boost->match, "example.com");
  // No name: the match.
  EXPECT_EQ(boost->name, "example.com");
  EXPECT_EQ(boost->author, boosts::kAuthorClaude);
  EXPECT_EQ(boost->css, "a{color:red}");

  // An update keeps what it doesn't name, and the Boost before.
  ToolResult updated = Run("save_boost", "{\"id\": \"" + id +
                                             "\", \"name\": \"Red links\"}");
  ASSERT_FALSE(updated.is_error) << Text(updated);
  EXPECT_TRUE(asked_.empty());
  ASSERT_TRUE(updated.boost_change);
  EXPECT_EQ(updated.boost_change->kind, "updated");
  ASSERT_TRUE(updated.boost_change->before);
  EXPECT_EQ(updated.boost_change->before->name, "example.com");
  EXPECT_EQ(store_->Find(id)->name, "Red links");
  EXPECT_EQ(store_->Find(id)->css, "a{color:red}");
  EXPECT_EQ(store_->boosts().size(), 1u);
}

// JavaScript asks every time it would run something new; denied, nothing
// changes.
TEST_F(ClaudeBoostToolsTest, JavaScriptAsks) {
  allow_ = false;
  ToolResult denied =
      Run("save_boost", R"({"match": "example.com", "js": "window.a = 1"})");
  EXPECT_TRUE(denied.is_error);
  ASSERT_EQ(asked_.size(), 1u);
  EXPECT_TRUE(asked_[0].always_ask);
  EXPECT_THAT(asked_[0].title, HasSubstr("Add the Boost"));
  EXPECT_THAT(asked_[0].title, HasSubstr("with JavaScript"));
  EXPECT_THAT(asked_[0].detail, HasSubstr("window.a = 1"));
  EXPECT_THAT(asked_[0].detail, HasSubstr("an isolated world"));
  EXPECT_TRUE(store_->boosts().empty());

  allow_ = true;
  ToolResult saved = Run(
      "save_boost",
      R"({"match": "example.com", "js": "window.a = 1", "js_world": "main"})");
  ASSERT_FALSE(saved.is_error) << Text(saved);
  ASSERT_EQ(asked_.size(), 2u);
  EXPECT_THAT(asked_[1].detail, HasSubstr("the page's own JavaScript"));
  const std::string id = IdOf(saved);

  // CSS only, or the same code: no question.
  ASSERT_FALSE(Run("save_boost", "{\"id\": \"" + id + "\", \"css\": \"p{}\"}")
                   .is_error);
  EXPECT_EQ(asked_.size(), 2u);

  // Other code asks, and shows what it replaces.
  ASSERT_FALSE(
      Run("save_boost", "{\"id\": \"" + id + "\", \"js\": \"window.a = 2\"}")
          .is_error);
  ASSERT_EQ(asked_.size(), 3u);
  EXPECT_THAT(asked_[2].title, HasSubstr("Change the Boost"));
  EXPECT_THAT(asked_[2].detail, HasSubstr("It replaces:\n\nwindow.a = 1"));

  // Other sites ask.
  ASSERT_FALSE(Run("save_boost",
                   "{\"id\": \"" + id + "\", \"match\": \"*.example.com\"}")
                   .is_error);
  EXPECT_EQ(asked_.size(), 4u);

  // Turning it off doesn't; back on does.
  ASSERT_FALSE(
      Run("save_boost", "{\"id\": \"" + id + "\", \"enabled\": false}")
          .is_error);
  EXPECT_EQ(asked_.size(), 4u);
  ASSERT_FALSE(
      Run("save_boost", "{\"id\": \"" + id + "\", \"enabled\": true}")
          .is_error);
  EXPECT_EQ(asked_.size(), 5u);

  // Taking the code out doesn't.
  ASSERT_FALSE(
      Run("save_boost", "{\"id\": \"" + id + "\", \"js\": \"  \"}").is_error);
  EXPECT_EQ(asked_.size(), 5u);
}

// The user's own Boosts ask alike: who made it doesn't matter.
TEST_F(ClaudeBoostToolsTest, UsersBoostsAskAlike) {
  boosts::Boost mine;
  mine.match = "example.org";
  mine.css = "body{}";
  base::expected<boosts::Boost, std::string> saved = store_->Save(mine);
  ASSERT_TRUE(saved.has_value()) << saved.error();
  ASSERT_FALSE(Run("save_boost", "{\"id\": \"" + saved->id +
                                     "\", \"js\": \"window.go = 1\"}")
                   .is_error);
  EXPECT_EQ(asked_.size(), 1u);
  // It stays the user's.
  EXPECT_EQ(store_->Find(saved->id)->author, boosts::kAuthorUser);
}

TEST_F(ClaudeBoostToolsTest, RefusesBeforeAsking) {
  ToolResult bad_match =
      Run("save_boost", R"({"match": "not a host!", "js": "window.x = 1"})");
  EXPECT_TRUE(bad_match.is_error);
  ToolResult bad_world = Run(
      "save_boost", R"({"match": "example.com", "js": "window.x = 1", "js_world": "x"})");
  EXPECT_TRUE(bad_world.is_error);
  EXPECT_THAT(Text(bad_world), HasSubstr("js_world"));
  ToolResult no_such =
      Run("save_boost", R"({"id": "nope", "css": "p{}"})");
  EXPECT_TRUE(no_such.is_error);
  EXPECT_THAT(Text(no_such), HasSubstr("No Boost has the id nope"));
  EXPECT_TRUE(asked_.empty());
  EXPECT_TRUE(store_->boosts().empty());
}

// By host: a site's Boosts, with their code.
TEST_F(ClaudeBoostToolsTest, ListsByHost) {
  ASSERT_FALSE(Run("save_boost",
                   R"({"match": "*.example.com", "css": "p{color:blue}"})")
                   .is_error);
  ASSERT_FALSE(
      Run("save_boost", R"({"match": "other.example", "css": "b{}"})")
          .is_error);

  const std::string all = Text(Run("list_boosts"));
  EXPECT_THAT(all, HasSubstr("*.example.com"));
  EXPECT_THAT(all, HasSubstr("other.example"));

  const std::string site =
      Text(Run("list_boosts", R"({"host": " News.Example.com "})"));
  EXPECT_THAT(site, HasSubstr("p{color:blue}"));
  EXPECT_THAT(site, Not(HasSubstr("other.example")));

  EXPECT_EQ(Text(Run("list_boosts", R"({"host": "nowhere.test"})")),
            "No Boosts for nowhere.test.");
}

// Over 60,000 characters of code in all, the list gives sizes, not code.
TEST_F(ClaudeBoostToolsTest, LongListsLeaveTheCodeOut) {
  const std::string css = "p{}" + std::string(40000, ' ') + "/*end*/";
  for (const char* host : {"a.example", "b.example"}) {
    base::DictValue input;
    input.Set("match", host);
    input.Set("css", css);
    base::test::TestFuture<ToolResult> result;
    tools_->Run("save_boost", std::move(input), result.GetCallback());
    ASSERT_FALSE(result.Get().is_error) << Text(result.Get());
  }
  const std::string all = Text(Run("list_boosts"));
  EXPECT_THAT(all, HasSubstr("css_chars"));
  EXPECT_THAT(all, Not(HasSubstr("/*end*/")));
  EXPECT_THAT(Text(Run("list_boosts", R"({"host": "a.example"})")),
              HasSubstr("/*end*/"));
}

// CSS-only Boosts delete at once; with JavaScript, the user says.
TEST_F(ClaudeBoostToolsTest, Deletes) {
  const std::string css_id = IdOf(
      Run("save_boost", R"({"match": "example.com", "css": "p{}"})"));
  const std::string js_id = IdOf(
      Run("save_boost", R"({"match": "example.net", "js": "window.run = 1"})"));
  ASSERT_EQ(asked_.size(), 1u);

  ToolResult deleted = Run("delete_boost", "{\"id\": \"" + css_id + "\"}");
  ASSERT_FALSE(deleted.is_error) << Text(deleted);
  EXPECT_EQ(asked_.size(), 1u);
  ASSERT_TRUE(deleted.boost_change);
  EXPECT_EQ(deleted.boost_change->kind, "deleted");
  ASSERT_TRUE(deleted.boost_change->before);
  EXPECT_EQ(deleted.boost_change->before->css, "p{}");
  EXPECT_FALSE(store_->Find(css_id));

  allow_ = false;
  EXPECT_TRUE(Run("delete_boost", "{\"id\": \"" + js_id + "\"}").is_error);
  ASSERT_EQ(asked_.size(), 2u);
  EXPECT_THAT(asked_[1].title, HasSubstr("Delete the Boost"));
  EXPECT_THAT(asked_[1].detail, HasSubstr("window.run = 1"));
  EXPECT_TRUE(store_->Find(js_id));

  allow_ = true;
  EXPECT_FALSE(Run("delete_boost", "{\"id\": \"" + js_id + "\"}").is_error);
  EXPECT_FALSE(store_->Find(js_id));

  ToolResult gone = Run("delete_boost", "{\"id\": \"" + js_id + "\"}");
  EXPECT_TRUE(gone.is_error);
  EXPECT_THAT(Text(gone), HasSubstr("No Boost has the id"));
}

// The approval shows long code cut, saying how much more there is.
TEST_F(ClaudeBoostToolsTest, LongCodeIsCutInTheQuestion) {
  base::DictValue input;
  input.Set("match", "example.com");
  input.Set("js", std::string(12000, 'x') + std::string(5, 'y'));
  base::test::TestFuture<ToolResult> result;
  tools_->Run("save_boost", std::move(input), result.GetCallback());
  ASSERT_FALSE(result.Get().is_error) << Text(result.Get());
  ASSERT_EQ(asked_.size(), 1u);
  EXPECT_THAT(asked_[0].detail, HasSubstr("… (5 more characters)"));
  EXPECT_THAT(asked_[0].detail, Not(HasSubstr("xy")));
}

}  // namespace
}  // namespace compass::claude
