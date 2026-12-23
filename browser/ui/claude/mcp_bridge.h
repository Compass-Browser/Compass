// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_CLAUDE_MCP_BRIDGE_H_
#define COMPASS_BROWSER_UI_CLAUDE_MCP_BRIDGE_H_

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/threading/sequence_bound.h"
#include "compass/browser/ui/claude/mcp_session.h"

class Profile;

namespace views {
class Widget;
}  // namespace views

namespace compass::claude {

class McpListener;

// Lets MCP clients on this computer (Claude Code, Claude Desktop, …) use
// Claude's tools in Compass: they run compass-mcp, which relays MCP's stdio
// to <user data dir>/compass-mcp.sock. It listens while a profile has
// "Allow MCP clients" on (McpProfileService tells it). A connection serves
// all of those profiles, one McpSession each.
// See docs/design/claude.md, D6.
class McpBridge {
 public:
  static constexpr char kSocketName[] = "compass-mcp.sock";

  // Created on first use; lives until the browser exits.
  static McpBridge* Get();
  static McpBridge* GetIfExists();

  McpBridge(const McpBridge&) = delete;
  McpBridge& operator=(const McpBridge&) = delete;

  // |profile|'s "Allow MCP clients". Off takes it out of open connections,
  // and closes them when no profile allows MCP clients any more.
  void SetProfileEnabled(Profile* profile, bool enabled);

  // A chat of the Claude panel in Claude Code mode: the bridge listens while
  // one is registered, whatever "Allow MCP clients" says, and a connection
  // whose first line is {"compass_chat": <the token>} (compass-mcp
  // --chat=<token>) runs its calls through |runner|, by the settings of |space|. Returns the token, 32
  // random hex digits.
  std::string RegisterChat(Profile* profile,
                           McpSession::ChatToolRunner runner,
                           ClaudeTabs::SpaceGetter space);
  // Closes the chat's connections.
  void UnregisterChat(const std::string& token);

  bool listening() const { return listening_; }
  base::FilePath socket_path() const;

  void SetSocketPathForTesting(base::FilePath path);
  // Answers the "wants to control Compass" question instead of the user.
  void SetAskForTesting(McpSession::AskCallback ask);
  // Answers god tools' questions (AskTool()) instead of the user.
  void SetToolAskForTesting(McpSession::ToolAskCallback ask);
  size_t session_count_for_testing() const { return sessions_.size(); }

 private:
  McpBridge();
  ~McpBridge();

  void UpdateListener();
  void OnListening(bool listening);
  void OnConnected(int id);
  void OnLine(int id, std::string line);
  void OnClosed(int id);
  void Send(int id, std::string line);
  // The profiles that allow MCP clients.
  std::vector<Profile*> EnabledProfiles();
  void Ask(Profile* profile,
           const std::string& client,
           base::OnceCallback<void(McpApproval)> done);

  // A god tool's question (docs/design/claude.md, "God mode"): |request|'s
  // title and detail, Allow and Deny, and "Don't ask again" when it can be
  // remembered (answered as kAlwaysAllow).
  void AskTool(Profile* profile,
               const std::string& client,
               const ApprovalRequest& request,
               base::OnceCallback<void(McpApproval)> done);

  base::FilePath socket_path_for_testing_;
  McpSession::AskCallback ask_for_testing_;
  McpSession::ToolAskCallback tool_ask_for_testing_;
  // A connection's first line says whose it is: a chat's, or an MCP
  // client's.
  void StartSession(int id, const std::string& first_line);

  struct Chat {
    Chat();
    Chat(Chat&&);
    Chat& operator=(Chat&&);
    ~Chat();
    raw_ptr<Profile> profile;
    McpSession::ChatToolRunner runner;
    ClaudeTabs::SpaceGetter space;
  };
  struct Connection {
    Connection();
    Connection(Connection&&);
    Connection& operator=(Connection&&);
    ~Connection();
    // Null until the first line.
    std::unique_ptr<McpSession> session;
    // The chat's token, for a chat's connection.
    std::string chat;
  };

  std::set<raw_ptr<Profile>> profiles_;
  // The "wants to control Compass" dialogs showing, so that turning MCP off
  // in their profile closes them.
  struct Dialog {
    raw_ptr<Profile> profile;
    base::WeakPtr<views::Widget> widget;
  };
  std::vector<Dialog> dialogs_;
  std::map<std::string, Chat> chats_;
  base::SequenceBound<McpListener> listener_;
  bool listening_ = false;
  std::map<int, Connection> sessions_;
  base::WeakPtrFactory<McpBridge> weak_factory_{this};
};

}  // namespace compass::claude

#endif  // COMPASS_BROWSER_UI_CLAUDE_MCP_BRIDGE_H_
