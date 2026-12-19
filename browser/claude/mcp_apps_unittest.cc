// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/claude/mcp_apps.h"

#include <optional>
#include <string>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/values.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::claude {
namespace {

using ::testing::ElementsAre;

McpServer Server() {
  McpServer server;
  server.command = base::FilePath(FILE_PATH_LITERAL("/Apps/compass-mcp"));
  server.args = {"--user-data-dir=/tmp/dev profile"};
  return server;
}

base::DictValue ReadJson(const base::FilePath& path) {
  std::string text;
  EXPECT_TRUE(base::ReadFileToString(path, &text));
  std::optional<base::Value> value = base::JSONReader::Read(text, base::JSON_PARSE_RFC);
  EXPECT_TRUE(value && value->is_dict());
  return value ? std::move(*value).TakeDict() : base::DictValue();
}

// What any app's MCP settings take.
TEST(McpAppsTest, ConfigJson) {
  std::optional<base::Value> value =
      base::JSONReader::Read(McpConfigJson(Server()), base::JSON_PARSE_RFC);
  ASSERT_TRUE(value && value->is_dict());
  const base::DictValue* compass =
      value->GetDict().FindDictByDottedPath("mcpServers.compass");
  ASSERT_TRUE(compass);
  EXPECT_EQ(*compass->FindString("command"), "/Apps/compass-mcp");
  const base::ListValue* args = compass->FindList("args");
  ASSERT_TRUE(args);
  ASSERT_EQ(args->size(), 1u);
  EXPECT_EQ((*args)[0].GetString(), "--user-data-dir=/tmp/dev profile");
  EXPECT_EQ(McpConfigJson(Server()).find('\r'), std::string::npos);
}

// A missing file is made, folder and all.
TEST(McpAppsTest, AddsToANewFile) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath config = dir.GetPath()
                                    .Append(FILE_PATH_LITERAL("Claude"))
                                    .Append(FILE_PATH_LITERAL("config.json"));
  EXPECT_FALSE(ConfigHasCompass(config));
  EXPECT_EQ(AddCompassToConfig(config, Server()), AddResult::kAdded);
  EXPECT_TRUE(ConfigHasCompass(config));
}

// The rest of the file stays; an earlier "compass" is replaced.
TEST(McpAppsTest, KeepsTheRest) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath config =
      dir.GetPath().Append(FILE_PATH_LITERAL("config.json"));
  ASSERT_TRUE(base::WriteFile(config, R"({
    "globalShortcut": "Alt+Space",
    "mcpServers": {
      "files": {"command": "npx", "args": ["files"]},
      "compass": {"command": "/old/compass-mcp", "args": []}
    }
  })"));
  EXPECT_EQ(AddCompassToConfig(config, Server()), AddResult::kAdded);
  base::DictValue dict = ReadJson(config);
  EXPECT_EQ(*dict.FindString("globalShortcut"), "Alt+Space");
  EXPECT_TRUE(dict.FindDictByDottedPath("mcpServers.files"));
  EXPECT_EQ(*dict.FindStringByDottedPath("mcpServers.compass.command"),
            "/Apps/compass-mcp");
}

// A file that isn't a JSON object is the user's to fix: left as it is.
TEST(McpAppsTest, LeavesBrokenFilesAlone) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath config =
      dir.GetPath().Append(FILE_PATH_LITERAL("config.json"));
  ASSERT_TRUE(base::WriteFile(config, "{\"mcpServers\": "));
  EXPECT_EQ(AddCompassToConfig(config, Server()), AddResult::kNotJson);
  std::string text;
  ASSERT_TRUE(base::ReadFileToString(config, &text));
  EXPECT_EQ(text, "{\"mcpServers\": ");
  EXPECT_FALSE(ConfigHasCompass(config));

  // An empty file is an empty configuration.
  ASSERT_TRUE(base::WriteFile(config, "\n"));
  EXPECT_EQ(AddCompassToConfig(config, Server()), AddResult::kAdded);
  EXPECT_TRUE(ConfigHasCompass(config));
}

// For every project, as the user's own `claude mcp add --scope user`.
TEST(McpAppsTest, ClaudeCodeArgs) {
  EXPECT_THAT(ClaudeCodeAddArgs(Server()),
              ElementsAre("mcp", "add", "--scope", "user", "compass", "--",
                          "/Apps/compass-mcp",
                          "--user-data-dir=/tmp/dev profile"));
  EXPECT_THAT(ClaudeCodeRemoveArgs(),
              ElementsAre("mcp", "remove", "--scope", "user", "compass"));
}

}  // namespace
}  // namespace compass::claude
