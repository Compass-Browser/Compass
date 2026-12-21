// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/claude/mcp_apps.h"

#include <optional>
#include <string_view>

#include "base/base_paths.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/path_service.h"
#include "base/values.h"
#include "build/build_config.h"

#if BUILDFLAG(IS_WIN)
#include "base/base_paths_win.h"
#endif

namespace compass::claude {

namespace {

// Its name in the apps' lists, as `claude mcp add compass` names it.
constexpr char kServerName[] = "compass";
constexpr char kMcpServers[] = "mcpServers";

base::DictValue ServerEntry(const McpServer& server) {
  base::ListValue args;
  for (const std::string& arg : server.args) {
    args.Append(arg);
  }
  return base::DictValue()
      .Set("command", server.command.AsUTF8Unsafe())
      .Set("args", std::move(args));
}

// |config|'s JSON object; nullopt if it's missing (an empty object then
// does) or not an object.
std::optional<base::DictValue> ReadConfig(const base::FilePath& config,
                                          bool* missing) {
  *missing = false;
  std::string text;
  if (!base::ReadFileToString(config, &text)) {
    *missing = !base::PathExists(config);
    return *missing ? std::optional<base::DictValue>(base::DictValue())
                    : std::nullopt;
  }
  if (text.find_first_not_of(" \t\r\n") == std::string::npos) {
    return base::DictValue();
  }
  std::optional<base::Value> value =
      base::JSONReader::Read(text, base::JSON_PARSE_RFC);
  if (!value || !value->is_dict()) {
    return std::nullopt;
  }
  return std::move(*value).TakeDict();
}

}  // namespace

McpServer::McpServer() = default;
McpServer::McpServer(const McpServer&) = default;
McpServer& McpServer::operator=(const McpServer&) = default;
McpServer::~McpServer() = default;

std::string McpConfigJson(const McpServer& server) {
  base::DictValue config = base::DictValue().Set(
      kMcpServers, base::DictValue().Set(kServerName, ServerEntry(server)));
  std::string json;
  base::JSONWriter::WriteWithOptions(
      config, base::JSONWriter::OPTIONS_PRETTY_PRINT, &json);
  // JSONWriter ends lines with \r\n on Windows; a pasted configuration
  // reads the same everywhere.
  std::string out;
  for (char c : json) {
    if (c != '\r') {
      out += c;
    }
  }
  while (!out.empty() && out.back() == '\n') {
    out.pop_back();
  }
  return out;
}

base::FilePath ClaudeDesktopConfigPath() {
  base::FilePath dir;
#if BUILDFLAG(IS_MAC)
  if (!base::PathService::Get(base::DIR_HOME, &dir)) {
    return {};
  }
  dir = dir.Append("Library").Append("Application Support");
#elif BUILDFLAG(IS_WIN)
  if (!base::PathService::Get(base::DIR_ROAMING_APP_DATA, &dir)) {
    return {};
  }
#else
  if (!base::PathService::Get(base::DIR_HOME, &dir)) {
    return {};
  }
  dir = dir.Append(".config");
#endif
  return dir.Append(FILE_PATH_LITERAL("Claude"))
      .Append(FILE_PATH_LITERAL("claude_desktop_config.json"));
}

bool ClaudeDesktopInstalled() {
  const base::FilePath config = ClaudeDesktopConfigPath();
  return !config.empty() && base::DirectoryExists(config.DirName());
}

base::FilePath ClaudeCodeConfigPath() {
  base::FilePath home;
  if (!base::PathService::Get(base::DIR_HOME, &home)) {
    return {};
  }
  return home.Append(FILE_PATH_LITERAL(".claude.json"));
}

bool ConfigHasCompass(const base::FilePath& config) {
  bool missing = false;
  std::optional<base::DictValue> dict = ReadConfig(config, &missing);
  if (!dict) {
    return false;
  }
  const base::DictValue* servers = dict->FindDict(kMcpServers);
  return servers && servers->FindDict(kServerName);
}

AddResult AddCompassToConfig(const base::FilePath& config,
                             const McpServer& server) {
  bool missing = false;
  std::optional<base::DictValue> dict = ReadConfig(config, &missing);
  if (!dict) {
    return AddResult::kNotJson;
  }
  base::DictValue* servers = dict->EnsureDict(kMcpServers);
  servers->Set(kServerName, ServerEntry(server));
  std::string json;
  if (!base::JSONWriter::WriteWithOptions(
          *dict, base::JSONWriter::OPTIONS_PRETTY_PRINT, &json)) {
    return AddResult::kCantWrite;
  }
  if (!base::CreateDirectory(config.DirName()) ||
      !base::ImportantFileWriter::WriteFileAtomically(config, json)) {
    return AddResult::kCantWrite;
  }
  return AddResult::kAdded;
}

std::vector<std::string> ClaudeCodeAddArgs(const McpServer& server) {
  std::vector<std::string> args = {"mcp",        "add", "--scope",
                                   "user",       kServerName, "--",
                                   server.command.AsUTF8Unsafe()};
  args.insert(args.end(), server.args.begin(), server.args.end());
  return args;
}

std::vector<std::string> ClaudeCodeRemoveArgs() {
  return {"mcp", "remove", "--scope", "user", kServerName};
}

}  // namespace compass::claude
