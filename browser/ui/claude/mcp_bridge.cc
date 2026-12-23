// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/claude/mcp_bridge.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/rand_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/common/chrome_paths.h"
#include "compass/browser/ui/claude/mcp_listener.h"
#include "compass/browser/ui/claude/mcp_tabs.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/constrained_window/constrained_window_views.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "ui/base/base_window.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/dialog_model.h"
#include "ui/views/widget/widget.h"

namespace compass::claude {

namespace {

McpBridge* g_bridge = nullptr;

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kAlwaysAllowCheckbox);
DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kDontAskAgainCheckbox);

}  // namespace

// static
McpBridge* McpBridge::Get() {
  if (!g_bridge) {
    g_bridge = new McpBridge();
  }
  return g_bridge;
}

// static
McpBridge* McpBridge::GetIfExists() {
  return g_bridge;
}

McpBridge::McpBridge() = default;
McpBridge::~McpBridge() = default;

McpBridge::Chat::Chat() = default;
McpBridge::Chat::Chat(Chat&&) = default;
McpBridge::Chat& McpBridge::Chat::operator=(Chat&&) = default;
McpBridge::Chat::~Chat() = default;

McpBridge::Connection::Connection() = default;
McpBridge::Connection::Connection(Connection&&) = default;
McpBridge::Connection& McpBridge::Connection::operator=(Connection&&) =
    default;
McpBridge::Connection::~Connection() = default;

base::FilePath McpBridge::socket_path() const {
  if (!socket_path_for_testing_.empty()) {
    return socket_path_for_testing_;
  }
  base::FilePath user_data;
  base::PathService::Get(chrome::DIR_USER_DATA, &user_data);
  return user_data.AppendASCII(kSocketName);
}

void McpBridge::SetSocketPathForTesting(base::FilePath path) {
  socket_path_for_testing_ = std::move(path);
  if (!listener_.is_null()) {
    listener_.Reset();
    listening_ = false;
    UpdateListener();
  }
}

void McpBridge::SetAskForTesting(McpSession::AskCallback ask) {
  ask_for_testing_ = std::move(ask);
}

void McpBridge::SetProfileEnabled(Profile* profile, bool enabled) {
  if (enabled) {
    profiles_.insert(profile);
  } else {
    profiles_.erase(profile);
    // The user turned it off, or the profile goes: connections stop acting
    // in it, and end once no profile allows MCP clients. A chat's
    // connections are the chat's to end.
    for (auto it = sessions_.begin(); it != sessions_.end();) {
      if (!it->second.session || !it->second.chat.empty()) {
        ++it;
      } else if (profiles_.empty()) {
        listener_.AsyncCall(&McpListener::Close).WithArgs(it->first);
        it = sessions_.erase(it);
      } else {
        it->second.session->RemoveProfile(profile);
        ++it;
      }
    }
    // Its questions go too: their sessions dropped them, and their answers
    // are ignored.
    std::erase_if(dialogs_, [&](Dialog& dialog) {
      if (dialog.profile != profile) {
        return false;
      }
      if (dialog.widget) {
        dialog.widget->Close();
      }
      return true;
    });
  }
  UpdateListener();
}

std::string McpBridge::RegisterChat(Profile* profile,
                                    McpSession::ChatToolRunner runner,
                                    ClaudeTabs::SpaceGetter space) {
  std::string token = base::HexEncodeLower(base::RandBytesAsVector(16));
  Chat chat;
  chat.profile = profile;
  chat.runner = std::move(runner);
  chat.space = std::move(space);
  chats_.emplace(token, std::move(chat));
  UpdateListener();
  return token;
}

void McpBridge::UnregisterChat(const std::string& token) {
  chats_.erase(token);
  for (auto it = sessions_.begin(); it != sessions_.end();) {
    if (it->second.chat == token) {
      listener_.AsyncCall(&McpListener::Close).WithArgs(it->first);
      it = sessions_.erase(it);
    } else {
      ++it;
    }
  }
  UpdateListener();
}

void McpBridge::UpdateListener() {
  if (profiles_.empty() && chats_.empty()) {
    listener_.Reset();
    listening_ = false;
    // Connections that hadn't said whose they are close with it.
    sessions_.clear();
    return;
  }
  if (!listener_.is_null()) {
    return;
  }
  scoped_refptr<base::SequencedTaskRunner> ui =
      base::SequencedTaskRunner::GetCurrentDefault();
  base::WeakPtr<McpBridge> self = weak_factory_.GetWeakPtr();
  McpListener::Callbacks callbacks;
  callbacks.connected = base::BindPostTask(
      ui, base::BindRepeating(&McpBridge::OnConnected, self));
  callbacks.line =
      base::BindPostTask(ui, base::BindRepeating(&McpBridge::OnLine, self));
  callbacks.closed =
      base::BindPostTask(ui, base::BindRepeating(&McpBridge::OnClosed, self));
  callbacks.listening =
      base::BindPostTask(ui, base::BindOnce(&McpBridge::OnListening, self));
  // net's sockets need the IO thread's message pump.
  listener_ = base::SequenceBound<McpListener>(
      content::GetIOThreadTaskRunner({}), socket_path(), std::move(callbacks));
}

void McpBridge::OnListening(bool listening) {
  listening_ = listening;
}

void McpBridge::OnConnected(int id) {
  // Whose it is comes with its first line.
  sessions_.emplace(id, Connection());
}

void McpBridge::OnLine(int id, std::string line) {
  auto it = sessions_.find(id);
  if (it == sessions_.end()) {
    return;
  }
  if (!it->second.session) {
    StartSession(id, line);
    return;
  }
  it->second.session->OnMessage(line);
}

void McpBridge::StartSession(int id, const std::string& first_line) {
  Connection& connection = sessions_[id];
  std::optional<base::DictValue> hello =
      base::JSONReader::ReadDict(first_line, base::JSON_PARSE_RFC);
  if (const std::string* token =
          hello ? hello->FindString("compass_chat") : nullptr) {
    auto chat = chats_.find(*token);
    if (chat == chats_.end()) {
      // A chat that ended, or a guess.
      listener_.AsyncCall(&McpListener::Close).WithArgs(id);
      sessions_.erase(id);
      return;
    }
    connection.chat = *token;
    connection.session = std::make_unique<McpSession>(
        chat->second.profile,
        base::BindRepeating(&McpBridge::Send, weak_factory_.GetWeakPtr(), id),
        chat->second.runner, chat->second.space);
    return;
  }
  if (profiles_.empty()) {
    // Listening for a chat only: nothing to serve. A profile with no window
    // is served: its calls say what to do. The error goes out before the
    // close (the listener runs them in order).
    Send(id, R"({"jsonrpc":"2.0","id":null,"error":{"code":-32000,"message":)"
             R"("No Compass profile allows MCP clients: turn on \"Allow MCP )"
             R"(clients\" in Compass's Claude settings."}})");
    listener_.AsyncCall(&McpListener::Close).WithArgs(id);
    sessions_.erase(id);
    return;
  }
  // The bridge owns its sessions, so it outlives them.
  connection.session = std::make_unique<McpSession>(
      base::BindRepeating(&McpBridge::EnabledProfiles, base::Unretained(this)),
      base::BindRepeating(&McpBridge::Send, weak_factory_.GetWeakPtr(), id),
      base::BindRepeating(&McpBridge::Ask, weak_factory_.GetWeakPtr()));
  connection.session->SetToolAsk(
      base::BindRepeating(&McpBridge::AskTool, weak_factory_.GetWeakPtr()));
  connection.session->OnMessage(first_line);
}

void McpBridge::OnClosed(int id) {
  sessions_.erase(id);
}

void McpBridge::Send(int id, std::string line) {
  listener_.AsyncCall(&McpListener::Send).WithArgs(id, std::move(line));
}

std::vector<Profile*> McpBridge::EnabledProfiles() {
  return std::vector<Profile*>(profiles_.begin(), profiles_.end());
}

void McpBridge::Ask(Profile* profile,
                    const std::string& client,
                    base::OnceCallback<void(McpApproval)> done) {
  if (ask_for_testing_) {
    ask_for_testing_.Run(profile, client, std::move(done));
    return;
  }
  BrowserWindowInterface* window = McpTabs::FrontWindow({profile});
  if (!window) {
    // A profile kept loaded by the space list: nowhere to ask.
    std::move(done).Run(McpApproval::kNoWindow);
    return;
  }
  // Whichever button, or closing the dialog, answers once. The model is
  // the dialog's, alive while its callbacks can run.
  struct Pending : base::RefCounted<Pending> {
    base::OnceCallback<void(McpApproval)> done;
    raw_ptr<ui::DialogModel> model = nullptr;

    void Answer(McpApproval approval) {
      if (done) {
        std::move(done).Run(approval);
      }
    }
    void Allow() {
      const bool always =
          model && model->GetCheckboxByUniqueId(kAlwaysAllowCheckbox)
                       ->is_checked();
      Answer(always ? McpApproval::kAlwaysAllow : McpApproval::kAllowOnce);
    }

   private:
    friend class base::RefCounted<Pending>;
    ~Pending() = default;
  };
  auto pending = base::MakeRefCounted<Pending>();
  pending->done = std::move(done);
  const std::u16string name = base::UTF8ToUTF16(client);
  // With more than one profile, the one it asks about.
  const bool several_profiles = profiles_.size() > 1;
  const std::u16string title =
      several_profiles
          ? l10n_util::GetStringFUTF16(
                IDS_COMPASS_MCP_DIALOG_TITLE_IN_PROFILE, name,
                base::UTF8ToUTF16(McpTabs::NameOf(profile)))
          : l10n_util::GetStringFUTF16(IDS_COMPASS_MCP_DIALOG_TITLE, name);
  std::unique_ptr<ui::DialogModel> model =
      ui::DialogModel::Builder()
          .SetTitle(title)
          .AddParagraph(ui::DialogModelLabel(
              l10n_util::GetStringFUTF16(IDS_COMPASS_MCP_DIALOG_BODY, name)))
          .AddCheckbox(kAlwaysAllowCheckbox,
                       ui::DialogModelLabel(l10n_util::GetStringFUTF16(
                           several_profiles
                               ? IDS_COMPASS_MCP_DIALOG_ALWAYS_ALLOW_IN_PROFILE
                               : IDS_COMPASS_MCP_DIALOG_ALWAYS_ALLOW,
                           name)))
          .AddOkButton(
              base::BindOnce(&Pending::Allow, pending),
              ui::DialogModel::Button::Params().SetLabel(
                  l10n_util::GetStringUTF16(IDS_COMPASS_MCP_DIALOG_ALLOW)))
          .AddCancelButton(
              base::BindOnce(&Pending::Answer, pending, McpApproval::kDeny),
              ui::DialogModel::Button::Params().SetLabel(
                  l10n_util::GetStringUTF16(IDS_COMPASS_MCP_DIALOG_DENY)))
          .SetCloseActionCallback(
              base::BindOnce(&Pending::Answer, pending, McpApproval::kDeny))
          .Build();
  pending->model = model.get();
  views::Widget* widget = constrained_window::ShowBrowserModal(
      std::move(model), window->GetWindow()->GetNativeWindow());
  std::erase_if(dialogs_, [](const Dialog& dialog) { return !dialog.widget; });
  if (widget) {
    dialogs_.push_back({profile, widget->GetWeakPtr()});
  }
  // The user is working in the client: show them the question.
  window->GetWindow()->Activate();
}

void McpBridge::SetToolAskForTesting(McpSession::ToolAskCallback ask) {
  tool_ask_for_testing_ = std::move(ask);
}

void McpBridge::AskTool(Profile* profile,
                        const std::string& client,
                        const ApprovalRequest& request,
                        base::OnceCallback<void(McpApproval)> done) {
  if (tool_ask_for_testing_) {
    tool_ask_for_testing_.Run(profile, client, request, std::move(done));
    return;
  }
  BrowserWindowInterface* window = McpTabs::FrontWindow({profile});
  if (!window) {
    std::move(done).Run(McpApproval::kNoWindow);
    return;
  }
  // As Ask()'s: whichever button, or closing it, answers once.
  struct Pending : base::RefCounted<Pending> {
    base::OnceCallback<void(McpApproval)> done;
    raw_ptr<ui::DialogModel> model = nullptr;
    bool can_remember = false;

    void Answer(McpApproval approval) {
      if (done) {
        std::move(done).Run(approval);
      }
    }
    void Allow() {
      const bool remember =
          can_remember && model &&
          model->GetCheckboxByUniqueId(kDontAskAgainCheckbox)->is_checked();
      Answer(remember ? McpApproval::kAlwaysAllow : McpApproval::kAllowOnce);
    }

   private:
    friend class base::RefCounted<Pending>;
    ~Pending() = default;
  };
  auto pending = base::MakeRefCounted<Pending>();
  pending->done = std::move(done);
  pending->can_remember = !request.remember_key.empty();
  ui::DialogModel::Builder builder;
  builder.SetTitle(base::UTF8ToUTF16(request.title))
      .AddParagraph(ui::DialogModelLabel(l10n_util::GetStringFUTF16(
          IDS_COMPASS_MCP_GOD_DIALOG_BODY, base::UTF8ToUTF16(client))));
  if (!request.detail.empty()) {
    builder.AddParagraph(
        ui::DialogModelLabel(base::UTF8ToUTF16(request.detail)));
  }
  if (pending->can_remember) {
    builder.AddCheckbox(kDontAskAgainCheckbox,
                        ui::DialogModelLabel(l10n_util::GetStringUTF16(
                            IDS_COMPASS_CLAUDE_DONT_ASK_AGAIN)));
  }
  std::unique_ptr<ui::DialogModel> model =
      builder
          .AddOkButton(
              base::BindOnce(&Pending::Allow, pending),
              ui::DialogModel::Button::Params().SetLabel(
                  l10n_util::GetStringUTF16(IDS_COMPASS_MCP_DIALOG_ALLOW)))
          .AddCancelButton(
              base::BindOnce(&Pending::Answer, pending, McpApproval::kDeny),
              ui::DialogModel::Button::Params().SetLabel(
                  l10n_util::GetStringUTF16(IDS_COMPASS_MCP_DIALOG_DENY)))
          .SetCloseActionCallback(
              base::BindOnce(&Pending::Answer, pending, McpApproval::kDeny))
          .Build();
  pending->model = model.get();
  views::Widget* widget = constrained_window::ShowBrowserModal(
      std::move(model), window->GetWindow()->GetNativeWindow());
  std::erase_if(dialogs_, [](const Dialog& dialog) { return !dialog.widget; });
  if (widget) {
    dialogs_.push_back({profile, widget->GetWeakPtr()});
  }
  window->GetWindow()->Activate();
}

}  // namespace compass::claude
