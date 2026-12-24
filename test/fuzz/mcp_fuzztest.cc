// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// What an MCP client sends, before any profile lets it in.

#include <string>
#include <vector>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/ui/claude/mcp_session.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/fuzztest/src/fuzztest/fuzztest.h"

namespace compass::claude {
namespace {

class McpFuzzTest {
 public:
  // Every answer is JSON-RPC, and with no profile that allows clients nobody
  // is asked anything.
  void Messages(const std::vector<std::string>& lines) {
    bool asked = false;
    McpSession session(
        base::BindRepeating([] { return std::vector<Profile*>(); }),
        base::BindRepeating([](std::string reply) {
          const std::optional<base::DictValue> dict =
              base::JSONReader::ReadDict(reply, base::JSON_PARSE_RFC);
          ASSERT_TRUE(dict);
          EXPECT_TRUE(dict->contains("result") || dict->contains("error"));
        }),
        base::BindRepeating(
            [](bool* asked, Profile*, const std::string&,
               base::OnceCallback<void(McpApproval)>) { *asked = true; },
            &asked));
    for (const std::string& line : lines) {
      session.OnMessage(line);
    }
    task_environment_.RunUntilIdle();
    EXPECT_FALSE(asked);
  }

 private:
  content::BrowserTaskEnvironment task_environment_;
};
FUZZ_TEST_F(McpFuzzTest, Messages)
    .WithDomains(
        fuzztest::VectorOf(
            fuzztest::Arbitrary<std::string>().WithSeeds({
                R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":)"
                R"({"protocolVersion":"2025-06-18","clientInfo":{"name":"a"}}})",
                R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})",
                R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":)"
                R"({"name":"open_tab","arguments":{"url":"https://a.test/"}}})",
                R"({"jsonrpc":"2.0","id":4,"method":"ping"})",
            }))
            .WithMaxSize(5));

}  // namespace
}  // namespace compass::claude
