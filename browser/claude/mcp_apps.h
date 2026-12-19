// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_CLAUDE_MCP_APPS_H_
#define COMPASS_BROWSER_CLAUDE_MCP_APPS_H_

#include <string>
#include <vector>

#include "base/files/file_path.h"

// Adding Compass to the AI apps the user already has (Settings › AI ›
// Agents, docs/design/claude.md, "MCP server"): Claude Code and Claude
// Desktop in one click, any other app with a configuration to paste. They
// run compass-mcp as a stdio MCP server, as `claude mcp add` would.
namespace compass::claude {

// How an app starts Compass's MCP server: compass-mcp and its arguments
// (--user-data-dir=… when it isn't the default one).
struct McpServer {
  McpServer();
  McpServer(const McpServer&);
  McpServer& operator=(const McpServer&);
  ~McpServer();

  base::FilePath command;
  std::vector<std::string> args;
};

// {"mcpServers": {"compass": {"command": …, "args": […]}}}, indented: what
// MCP apps take in their settings (Claude Desktop's file, Cursor's, …).
std::string McpConfigJson(const McpServer& server);

// Claude Desktop's configuration file
// (~/Library/Application Support/Claude/claude_desktop_config.json on
// macOS, %APPDATA%\Claude\… on Windows, ~/.config/Claude/… on Linux), and
// whether Claude Desktop is installed: it keeps that folder. Empty where
// unknown.
base::FilePath ClaudeDesktopConfigPath();
bool ClaudeDesktopInstalled();

// Claude Code's user settings (~/.claude.json), whose mcpServers are the
// user scope's.
base::FilePath ClaudeCodeConfigPath();

// Whether |config|, a JSON file, has a "compass" MCP server. Blocks.
bool ConfigHasCompass(const base::FilePath& config);

enum class AddResult {
  kAdded,
  // The file isn't a JSON object: left as it is.
  kNotJson,
  kCantWrite,
};

// Puts "compass" in |config|'s mcpServers (replacing one there), keeping
// the rest of the file; makes the file, and its folder, when missing.
// Blocks.
AddResult AddCompassToConfig(const base::FilePath& config,
                             const McpServer& server);

// `claude`'s arguments to add Compass for every project (user scope), and
// to remove an earlier one first (`claude mcp add` refuses a name it has).
std::vector<std::string> ClaudeCodeAddArgs(const McpServer& server);
std::vector<std::string> ClaudeCodeRemoveArgs();

}  // namespace compass::claude

#endif  // COMPASS_BROWSER_CLAUDE_MCP_APPS_H_
