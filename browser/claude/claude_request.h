// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_CLAUDE_CLAUDE_REQUEST_H_
#define COMPASS_BROWSER_CLAUDE_CLAUDE_REQUEST_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/time/time.h"
#include "base/values.h"
#include "compass/browser/claude/claude_api.h"
#include "compass/browser/claude/claude_tools.h"

namespace compass::claude {

// What the API checks for before it accepts a token from `claude
// setup-token`: the system prompt's first block.
inline constexpr char kOAuthSystemLine[] =
    "You are Claude Code, Anthropic's official CLI for Claude.";

// What a chat request needs beside the conversation.
struct ChatOptions {
  std::string model;
  // The requests go to the Claude API itself, not a gateway: the
  // server-side refusal fallback is only there.
  bool claude_api = true;
  // The key is an OAuth token (IsOAuthToken()): the API takes those for
  // Claude Code only, and wants its line first in the system prompt.
  bool oauth_token = false;
  // "Let Claude use the whole browser".
  bool browser_scope = false;
  // The file tools' setting, said in the context (docs/design/claude.md,
  // "Files"), and whether Claude Code's own tools are on with it.
  FilesConfig files;
  bool claude_code_own_tools = false;
  // The chat window's tabs, a line each ("- title — url"), for context.
  std::string window_tabs;
  // Send the tools (ClaudeTools::Definitions()).
  bool tools = true;
  // Send the memory tools too (remember, update_memory, forget).
  bool memory_tools = false;
  // "Let Claude use developer tools", said in the context.
  bool devtools = false;
  // Send the developer tools (docs/design/claude.md, "Developer tools").
  bool devtools_tools = false;
  // "Let Claude make Boosts", said in the context.
  bool boosts = false;
  // Send the Boost tools (docs/design/boosts.md).
  bool boosts_tools = false;
  // "Let Claude make plugins", said in the context.
  bool plugins = false;
  // Send the plugin tools (docs/design/claude.md, "Plugins").
  bool plugins_tools = false;
  // "God mode", said in the context.
  bool god = false;
  // Send the god tools (docs/design/claude.md, "God mode").
  bool god_tools = false;
  // The <memory> block (FormatMemoryBlock()), as it was when the chat
  // started: it's in the system prompt, which never changes in a chat. Empty
  // for none.
  std::string memory;
  // The cache breakpoints to send (CacheLevel).
  CacheLevel cache_level = CacheLevel::kNormal;
  base::Time now;
  // The browser's UI language (g_browser_process->GetApplicationLocale(),
  // e.g. "it"), said in the context so Claude replies in it. Empty to leave
  // it out.
  std::string locale;
};

// The API takes at most this many cache_control blocks, the top-level one
// included.
inline constexpr int kMaxCacheBreakpoints = 4;

// The cache_control fields anywhere in |value|.
int CountCacheBreakpoints(const base::Value& value);

struct ChatRequest {
  ChatRequest();
  ChatRequest(ChatRequest&&);
  ChatRequest& operator=(ChatRequest&&);
  ~ChatRequest();

  // The Messages API request body; ClaudeClient adds "stream".
  base::DictValue body;
  // anthropic-beta values.
  std::vector<std::string> betas;
};

// The request for the next reply to |messages| (the Messages API's
// "messages", as the chat page keeps them). The browser, not the page, sets
// the model, the system prompt (common/claude/system_prompt.md) and the
// rest, so the page can't change Claude's instructions. See
// docs/design/claude.md, "Request defaults".
// The context's line about files ("File access is off…").
std::string DescribeFilesAccess(const FilesConfig& files,
                                bool claude_code_own_tools);

ChatRequest BuildChatRequest(base::ListValue messages,
                             const ChatOptions& options);

// The whole system prompt, as one text: common/claude/system_prompt.md, the
// note on Compass's <context> and <page> elements, and |memory| (a <memory>
// block, or empty). Claude Code mode passes it as --system-prompt.
std::string SystemPromptText(std::string_view memory = {});

// What the browser says about itself in each user message: the date, the
// permission, the window's tabs, as a <context> element. The page puts it
// in the message it sends and keeps it there, so the conversation's earlier
// messages, and the system prompt, never change (thinking blocks are bound
// to them).
std::string BuildMessageContext(const ChatOptions& options);

// |locale|'s language in English, for prompts: "it-IT" is "Italian" (the
// language, not the country, which a small model takes as a topic).
// "English" when it has no name.
std::string PromptLanguageName(std::string_view locale);

// Whether |model| takes the server-side refusal fallback
// (fallbacks: "default").
bool SupportsDefaultFallback(const std::string& model);

}  // namespace compass::claude

#endif  // COMPASS_BROWSER_CLAUDE_CLAUDE_REQUEST_H_
