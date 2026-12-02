// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Claude's god tools (docs/design/claude.md, "God mode"): Compass's settings
// (list_settings, set_setting), its extensions (list, turn on or off,
// install, remove, reload), and extensions' insides: their files
// (list_extension_files, read_extension_file, write_extension_file for
// unpacked ones) and where their code runs (list_extension_targets;
// extension_run_js, extension_console and extension_network on a service
// worker, background page or extension page through its own DevTools
// session, or in a content script's world on the tab). They need "God
// mode" (prefs::kGodMode). What can't be undone asks the user, who may
// answer "Don't ask again" (ApprovalRequest::remember_key). The settings and
// extension services are the UI layer's (GodDelegate, ClaudeGod).

#include <algorithm>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/types/expected_macros.h"
#include "compass/browser/claude/claude_files.h"
#include "compass/browser/claude/claude_tools.h"
#include "compass/browser/claude/devtools_session.h"
#include "compass/browser/claude/page_reader.h"
#include "content/public/browser/web_contents.h"

namespace compass::claude {

namespace {

constexpr char kGodOff[] =
    "Not permitted: the user hasn't turned on \"God mode\" (Compass "
    "settings, Claude). Tell the user if the task needs it.";
constexpr char kContentScript[] = "content_script";
// An extension's code that doesn't answer in this long is given up on.
constexpr base::TimeDelta kExtensionTimeout = base::Seconds(30);
// Runtime.enable replays the console asynchronously: a moment for it.
constexpr base::TimeDelta kSettle = base::Milliseconds(300);
constexpr size_t kMaxJsChars = 20000;
constexpr size_t kConsoleSize = 500;
constexpr size_t kRequestsSize = 500;
// How much code or content an approval shows.
constexpr size_t kApprovalChars = 4000;

std::string Str(const base::DictValue& dict, const char* key) {
  const std::string* value = dict.FindString(key);
  return value ? *value : std::string();
}

std::string Json(const base::Value& value) {
  return base::WriteJsonWithOptions(
             value, base::JSONWriter::OPTIONS_OMIT_DOUBLE_TYPE_PRESERVATION)
      .value_or(std::string());
}

std::string Pretty(const base::Value& value) {
  return base::WriteJsonWithOptions(value,
                                    base::JSONWriter::OPTIONS_PRETTY_PRINT)
      .value_or(std::string());
}

std::string Cut(std::string_view text) {
  std::u16string wide = base::UTF8ToUTF16(text);
  if (wide.size() <= kApprovalChars) {
    return std::string(text);
  }
  const size_t more = wide.size() - kApprovalChars;
  wide.resize(kApprovalChars);
  return base::StrCat({base::UTF16ToUTF8(wide), "\n… (",
                       base::NumberToString(more), " more characters)"});
}

std::string ConsoleLevel(const std::string& type) {
  if (type == "warning" || type == "error" || type == "info" ||
      type == "debug") {
    return type;
  }
  if (type == "assert") {
    return "error";
  }
  if (type == "verbose") {
    return "debug";
  }
  return "log";
}

std::string ArgText(const base::DictValue& arg) {
  if (const base::Value* value = arg.Find("value")) {
    return value->is_string() ? value->GetString() : Json(*value);
  }
  if (const std::string* description = arg.FindString("description")) {
    return *description;
  }
  return Str(arg, "type");
}

// |target| among |targets|: "worker", "background" or empty for the
// extension's service worker or background page; else a target id.
const ExtensionTarget* PickTarget(const std::vector<ExtensionTarget>& targets,
                                  const std::string& target) {
  if (target.empty() || target == "worker" || target == "background") {
    for (const char* type : {"service_worker", "background_page"}) {
      for (const ExtensionTarget& candidate : targets) {
        if (candidate.type == type && candidate.host) {
          return &candidate;
        }
      }
    }
    return nullptr;
  }
  for (const ExtensionTarget& candidate : targets) {
    if (candidate.id == target && candidate.host) {
      return &candidate;
    }
  }
  return nullptr;
}

}  // namespace

void ClaudeTools::RunGodTool(const std::string& name, base::DictValue input) {
  if (!god_) {
    Finish(ToolResult::Error("God mode isn't available here."));
    return;
  }
  if (!GodAllowed()) {
    Finish(ToolResult::Error(kGodOff));
    return;
  }

  if (name == "list_settings") {
    base::ListValue settings = god_->ListSettings(Str(input, "query"));
    Finish(ToolResult::Text(settings.empty()
                                ? "No settings match."
                                : Pretty(base::Value(std::move(settings)))));
    return;
  }

  if (name == "set_setting") {
    const std::string setting = Str(input, "name");
    base::Value* value = input.Find("value");
    if (setting.empty() || !value) {
      Finish(ToolResult::Error("set_setting needs a name and a value."));
      return;
    }
    base::expected<bool, std::string> risky =
        god_->CheckSetting(setting, *value);
    if (!risky.has_value()) {
      Finish(ToolResult::Error(risky.error()));
      return;
    }
    if (!*risky) {
      SetSetting(setting, std::move(*value));
      return;
    }
    std::string now;
    for (const base::Value& entry : god_->ListSettings(setting)) {
      if (Str(entry.GetDict(), "name") == setting) {
        if (const base::Value* current = entry.GetDict().Find("value")) {
          now = Json(*current);
        }
        base::StrAppend(&now,
                        {"\n", Str(entry.GetDict(), "description")});
      }
    }
    ApprovalRequest request;
    request.tool = "set_setting:" + setting;
    request.remember_key = "set_setting:" + setting;
    request.title = base::StrCat(
        {"Change the setting “", setting, "” to ", Json(*value), "?"});
    request.detail = base::StrCat({"Now: ", now});
    ApproveThen(std::move(request),
                base::BindOnce(&ClaudeTools::SetSetting,
                               run_weak_factory_.GetWeakPtr(), setting,
                               std::move(*value)));
    return;
  }

  if (name == "list_extensions") {
    base::ListValue extensions = god_->ListExtensions();
    Finish(ToolResult::Text(extensions.empty()
                                ? "No extensions."
                                : Pretty(base::Value(std::move(extensions)))));
    return;
  }

  if (name == "install_extension") {
    const std::string id = Str(input, "id");
    god_->InstallExtension(id, web_contents(),
                           base::BindOnce(&ClaudeTools::FinishWithText,
                                          run_weak_factory_.GetWeakPtr()));
    return;
  }

  // The others are about an installed extension.
  const std::string id = Str(input, "id");
  std::optional<ExtensionInfo> extension = god_->FindExtension(id);
  if (!extension) {
    Finish(ToolResult::Error(base::StrCat(
        {"No extension has the id “", id,
         "”. list_extensions gives the ids."})));
    return;
  }

  if (name == "set_extension_enabled") {
    const std::optional<bool> enabled = input.FindBool("enabled");
    if (!enabled) {
      Finish(ToolResult::Error("set_extension_enabled needs enabled."));
      return;
    }
    auto apply = base::BindOnce(
        [](base::WeakPtr<ClaudeTools> self, std::string id, std::string name,
           bool enabled) {
          if (!self) {
            return;
          }
          base::expected<void, std::string> done =
              self->god_->SetExtensionEnabled(id, enabled);
          self->Finish(done.has_value()
                           ? ToolResult::Text(base::StrCat(
                                 {enabled ? "Turned on " : "Turned off ",
                                  name, "."}))
                           : ToolResult::Error(done.error()));
        },
        run_weak_factory_.GetWeakPtr(), id, extension->name, *enabled);
    if (!*enabled || extension->enabled) {
      std::move(apply).Run();
      return;
    }
    ApprovalRequest request;
    request.tool = "enable_extension:" + id;
    request.remember_key = "enable_extension:" + id;
    request.title =
        base::StrCat({"Turn on the extension “", extension->name, "”?"});
    request.detail = "It runs again with the permissions it has.";
    ApproveThen(std::move(request), std::move(apply));
    return;
  }

  if (name == "uninstall_extension") {
    ApprovalRequest request;
    request.tool = name;
    request.always_ask = true;
    request.remember_key = "uninstall_extension";
    request.title =
        base::StrCat({"Remove the extension “", extension->name, "”?"});
    request.detail = "Its data and settings go with it.";
    ApproveThen(
        std::move(request),
        base::BindOnce(
            [](base::WeakPtr<ClaudeTools> self, std::string id,
               std::string name) {
              if (!self) {
                return;
              }
              base::expected<void, std::string> done =
                  self->god_->UninstallExtension(id);
              self->Finish(done.has_value()
                               ? ToolResult::Text("Removed " + name + ".")
                               : ToolResult::Error(done.error()));
            },
            run_weak_factory_.GetWeakPtr(), id, extension->name));
    return;
  }

  if (name == "reload_extension") {
    base::expected<void, std::string> done = god_->ReloadExtension(id);
    Finish(done.has_value() ? ToolResult::Text("Reloaded " + extension->name +
                                               ".")
                            : ToolResult::Error(done.error()));
    return;
  }

  if (name == "list_extension_files" || name == "read_extension_file" ||
      name == "write_extension_file") {
    RunExtensionFileTool(name, std::move(input), std::move(*extension));
    return;
  }

  if (name == "list_extension_targets") {
    base::ListValue list;
    bool has_worker = false;
    for (const ExtensionTarget& target : god_->ListTargets(id)) {
      has_worker = has_worker || target.type == "service_worker" ||
                   target.type == "background_page";
      list.Append(base::DictValue()
                      .Set("target", target.id)
                      .Set("type", target.type)
                      .Set("url", target.url)
                      .Set("title", target.title)
                      .Set("running", !!target.host));
    }
    std::string text = list.empty() ? std::string("Nothing of it runs now.")
                                    : Pretty(base::Value(std::move(list)));
    if (!has_worker) {
      text +=
          "\nNo service worker or background page runs now; if it has one, "
          "extension_run_js on \"worker\" starts it.";
    }
    Finish(ToolResult::Text(std::move(text)));
    return;
  }

  if (name == "extension_run_js") {
    const std::string code = Str(input, "code");
    if (code.empty()) {
      Finish(ToolResult::Error("No code."));
      return;
    }
    const std::string target = Str(input, "target");
    ApprovalRequest request;
    request.tool = "extension_run_js:" + id;
    request.remember_key = "run_js:extension:" + id;
    request.title = base::StrCat(
        {"Run code in the extension “", extension->name, "”?"});
    request.detail = base::StrCat(
        {"It runs with the extension's permissions",
         target == kContentScript ? ", on this tab's page" : "", ":\n\n",
         Cut(code)});
    ApproveThen(std::move(request),
                target == kContentScript
                    ? base::BindOnce(&ClaudeTools::ExtensionContentScriptJs,
                                     run_weak_factory_.GetWeakPtr(), id, code)
                    : base::BindOnce(&ClaudeTools::ExtensionRunJs,
                                     run_weak_factory_.GetWeakPtr(),
                                     std::move(input)));
    return;
  }

  if (name == "extension_console") {
    ExtensionConsole(std::move(input));
    return;
  }

  if (name == "extension_network") {
    ExtensionNetwork(std::move(input));
    return;
  }

  Finish(ToolResult::Error(
      base::StrCat({"Tool ", name, " isn't available here."})));
}

void ClaudeTools::SetSetting(std::string name, base::Value value) {
  base::expected<SettingChange, std::string> change =
      god_->SetSetting(name, std::move(value));
  if (!change.has_value()) {
    Finish(ToolResult::Error(change.error()));
    return;
  }
  ToolResult result = ToolResult::Text(
      base::StrCat({"Changed ", name, " from ", Json(change->before), " to ",
                    Json(change->after), "."}));
  result.setting_change = std::move(*change);
  Finish(std::move(result));
}

// Files ----------------------------------------------------------------------

void ClaudeTools::RunExtensionFileTool(const std::string& name,
                                       base::DictValue input,
                                       ExtensionInfo extension) {
  if (!file_runner_) {
    file_runner_ = base::ThreadPool::CreateSequencedTaskRunner(
        {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
         base::TaskShutdownBehavior::BLOCK_SHUTDOWN});
  }
  const std::string path = Str(input, "path");
  if (name == "list_extension_files") {
    file_runner_->PostTaskAndReplyWithResult(
        FROM_HERE,
        base::BindOnce(
            [](base::FilePath folder, std::string path) {
              return files::ListFolder(folder, path);
            },
            extension.path, path),
        base::BindOnce(&ClaudeTools::FinishWithText,
                       run_weak_factory_.GetWeakPtr()));
    return;
  }
  if (name == "read_extension_file") {
    const int offset = std::max(0, input.FindInt("offset").value_or(0));
    file_runner_->PostTaskAndReplyWithResult(
        FROM_HERE,
        base::BindOnce(
            [](base::FilePath folder, std::string path, size_t offset) {
              return files::ReadTextFile(folder, path, offset);
            },
            extension.path, path, static_cast<size_t>(offset)),
        base::BindOnce(&ClaudeTools::FinishWithText,
                       run_weak_factory_.GetWeakPtr()));
    return;
  }
  // write_extension_file.
  if (!extension.unpacked) {
    Finish(ToolResult::Error(
        "Only extensions loaded unpacked can be changed: the browser checks "
        "a packed one's files, and would mark it corrupted. Copy it to a "
        "folder and load that unpacked (chrome://extensions, developer "
        "mode) to change it."));
    return;
  }
  const std::string content = Str(input, "content");
  if (std::optional<std::string> error = files::CheckContent(content)) {
    Finish(ToolResult::Error(*error));
    return;
  }
  base::expected<base::FilePath, std::string> full =
      files::JoinInFolder(extension.path, path);
  if (!full.has_value() || path.empty()) {
    Finish(ToolResult::Error(full.has_value()
                                 ? "write_extension_file needs a path."
                                 : full.error()));
    return;
  }
  ApprovalRequest request;
  request.tool = "write_extension_file:" + extension.id;
  request.remember_key = "write_extension_file:" + extension.id;
  request.title = base::StrCat({"Change “", files::DisplayPath(path),
                                "” in the extension “",
                                extension.name, "”?"});
  request.detail = base::StrCat(
      {"Then the extension reloads with it.\n\n", Cut(content)});
  ApproveThen(
      std::move(request),
      base::BindOnce(
          [](base::WeakPtr<ClaudeTools> self, base::FilePath folder,
             std::string id, std::string path, std::string content) {
            if (!self) {
              return;
            }
            self->file_runner_->PostTaskAndReplyWithResult(
                FROM_HERE,
                base::BindOnce(
                    [](base::FilePath folder, std::string path,
                       std::string content)
                        -> base::expected<std::string, std::string> {
                      ASSIGN_OR_RETURN(
                          bool replaced,
                          files::WriteTextFile(folder, path, content));
                      return base::ok(base::StrCat(
                          {replaced ? "Replaced " : "Created ",
                           files::DisplayPath(path), "."}));
                    },
                    folder, path, content),
                base::BindOnce(&ClaudeTools::OnExtensionWritten,
                               self->run_weak_factory_.GetWeakPtr(), id));
          },
          run_weak_factory_.GetWeakPtr(), extension.path, extension.id, path,
          content));
}

void ClaudeTools::OnExtensionWritten(
    std::string id,
    base::expected<std::string, std::string> written) {
  if (!written.has_value()) {
    Finish(ToolResult::Error(written.error()));
    return;
  }
  // Its workers restart with the new files: the old sessions are gone.
  std::erase_if(extension_sessions_, [&](const auto& entry) {
    return entry.second->extension == id;
  });
  base::expected<void, std::string> reloaded = god_->ReloadExtension(id);
  Finish(ToolResult::Text(base::StrCat(
      {*written, reloaded.has_value()
                     ? " Reloaded the extension."
                     : " It didn't reload: " + reloaded.error()})));
}

// Where extensions' code runs ------------------------------------------------

ClaudeTools::ExtensionSession* ClaudeTools::FindExtensionSession(
    const std::string& key) {
  if (key == kContentScript) {
    return content_script_session_.get();
  }
  auto it = extension_sessions_.find(key);
  return it == extension_sessions_.end() ? nullptr : it->second.get();
}

base::expected<ClaudeTools::ExtensionSession*, std::string>
ClaudeTools::AttachExtensionSession(const ExtensionTarget& target,
                                    const std::string& extension) {
  auto it = extension_sessions_.find(target.id);
  if (it != extension_sessions_.end() && it->second->session->Attach()) {
    return it->second.get();
  }
  auto session = std::make_unique<ExtensionSession>();
  session->extension = extension;
  session->type = target.type;
  session->url = target.url;
  session->session = std::make_unique<DevToolsSession>(
      target.host,
      base::BindRepeating(&ClaudeTools::OnExtensionEvent,
                          weak_factory_.GetWeakPtr(), target.id),
      base::BindRepeating(&ClaudeTools::OnExtensionAttach,
                          weak_factory_.GetWeakPtr(), target.id));
  ExtensionSession* raw = session.get();
  extension_sessions_[target.id] = std::move(session);
  if (!raw->session->Attach()) {
    extension_sessions_.erase(target.id);
    return base::unexpected(
        "Claude can't attach to it: another debugger may hold it, or it "
        "stopped.");
  }
  return raw;
}

void ClaudeTools::WithExtensionSession(
    const std::string& extension,
    const std::string& target,
    base::OnceCallback<void(base::expected<ExtensionSession*, std::string>)>
        callback) {
  timeout_.Start(FROM_HERE, kExtensionTimeout,
                 base::BindOnce(&ClaudeTools::Finish,
                                run_weak_factory_.GetWeakPtr(),
                                ToolResult::Error(
                                    "The extension didn't answer in time.")));
  const std::vector<ExtensionTarget> targets = god_->ListTargets(extension);
  if (const ExtensionTarget* found = PickTarget(targets, target)) {
    std::move(callback).Run(AttachExtensionSession(*found, extension));
    return;
  }
  if (!target.empty() && target != "worker" && target != "background") {
    std::move(callback).Run(base::unexpected(base::StrCat(
        {"No target “", target,
         "” runs now; list_extension_targets gives them."})));
    return;
  }
  // A Manifest V3 worker stops when idle: start it, then look again.
  god_->StartWorker(
      extension,
      base::BindOnce(
          [](base::WeakPtr<ClaudeTools> self, std::string extension,
             std::string target,
             base::OnceCallback<void(
                 base::expected<ExtensionSession*, std::string>)> callback,
             bool started) {
            if (!self) {
              return;
            }
            const std::vector<ExtensionTarget> targets =
                self->god_->ListTargets(extension);
            const ExtensionTarget* found = PickTarget(targets, target);
            if (!started || !found) {
              std::move(callback).Run(base::unexpected(
                  "The extension has no service worker or background page "
                  "running, and it couldn't be started (it may have none)."));
              return;
            }
            std::move(callback).Run(
                self->AttachExtensionSession(*found, extension));
          },
          run_weak_factory_.GetWeakPtr(), extension, target,
          std::move(callback)));
}

void ClaudeTools::OnExtensionAttach(const std::string& key) {
  ExtensionSession* session = FindExtensionSession(key);
  if (!session) {
    return;
  }
  // The console and requests from now on (Runtime.enable replays the
  // console kept so far). A domain a target doesn't have answers an error,
  // which doesn't matter.
  for (const char* method : {"Runtime.enable", "Log.enable", "Network.enable"}) {
    if (key == kContentScript && std::string_view(method) != "Runtime.enable") {
      continue;
    }
    session->session->Send(method, base::DictValue(),
                           base::BindOnce([](DevToolsSession::Result) {}));
  }
}

void ClaudeTools::OnExtensionEvent(const std::string& key,
                                   const std::string& method,
                                   const base::DictValue& params) {
  ExtensionSession* session = FindExtensionSession(key);
  if (!session) {
    return;
  }
  auto add_console = [session](std::string level, std::string text,
                               std::string source) {
    session->console.push_back(ConsoleEntry{session->next_console_seq++,
                                            std::move(level), std::move(text),
                                            std::move(source), 0});
    if (session->console.size() > kConsoleSize) {
      session->console.pop_front();
    }
  };
  if (method == "Runtime.executionContextCreated") {
    const base::DictValue* context = params.FindDict("context");
    const std::string origin = context ? Str(*context, "origin") : "";
    if (context && origin.starts_with("chrome-extension://")) {
      if (std::optional<int> id = context->FindInt("id")) {
        session->worlds[*id] = origin;
      }
    }
  } else if (method == "Runtime.executionContextDestroyed") {
    if (std::optional<int> id = params.FindInt("executionContextId")) {
      session->worlds.erase(*id);
    }
  } else if (method == "Runtime.executionContextsCleared") {
    session->worlds.clear();
  } else if (key == kContentScript) {
    // The tab's console is read_console's.
    return;
  } else if (method == "Runtime.consoleAPICalled") {
    std::string text;
    if (const base::ListValue* args = params.FindList("args")) {
      for (const base::Value& arg : *args) {
        if (!text.empty()) {
          text += " ";
        }
        if (arg.is_dict()) {
          text += ArgText(arg.GetDict());
        }
      }
    }
    std::string source;
    if (const base::ListValue* frames =
            params.FindListByDottedPath("stackTrace.callFrames");
        frames && !frames->empty() && frames->front().is_dict()) {
      const base::DictValue& frame = frames->front().GetDict();
      source = base::StrCat(
          {Str(frame, "url"), ":",
           base::NumberToString(frame.FindInt("lineNumber").value_or(0) + 1)});
    }
    add_console(ConsoleLevel(Str(params, "type")), std::move(text),
                std::move(source));
  } else if (method == "Runtime.exceptionThrown") {
    const base::DictValue* details = params.FindDict("exceptionDetails");
    if (!details) {
      return;
    }
    const std::string* description =
        details->FindStringByDottedPath("exception.description");
    add_console("error", description ? *description : Str(*details, "text"),
                Str(*details, "url"));
  } else if (method == "Log.entryAdded") {
    const base::DictValue* entry = params.FindDict("entry");
    if (!entry) {
      return;
    }
    const std::string level = Str(*entry, "level");
    add_console(level == "verbose" ? "debug" : level, Str(*entry, "text"),
                Str(*entry, "url"));
  } else if (method == "Network.requestWillBeSent") {
    session->request_methods[Str(params, "requestId")] =
        params.FindStringByDottedPath("request.method")
            ? *params.FindStringByDottedPath("request.method")
            : "GET";
  } else if (method == "Network.responseReceived" ||
             method == "Network.loadingFailed") {
    const std::string request_id = Str(params, "requestId");
    std::string request_method = "GET";
    if (auto it = session->request_methods.find(request_id);
        it != session->request_methods.end()) {
      request_method = it->second;
      session->request_methods.erase(it);
    }
    std::string line;
    if (method == "Network.responseReceived") {
      const base::DictValue* response = params.FindDict("response");
      if (!response) {
        return;
      }
      line = base::StrCat(
          {request_method, " ",
           base::NumberToString(response->FindInt("status").value_or(0)),
           " ", Str(*response, "url"), " (", Str(params, "type"), ")"});
    } else {
      line = base::StrCat({request_method, " failed: ",
                           Str(params, "errorText"), " (", request_id, ")"});
    }
    session->requests.push_back(std::move(line));
    if (session->requests.size() > kRequestsSize) {
      session->requests.pop_front();
      session->requests_read =
          session->requests_read ? session->requests_read - 1 : 0;
    }
  }
}

void ClaudeTools::ExtensionRunJs(base::DictValue input) {
  const std::string code = Str(input, "code");
  WithExtensionSession(
      Str(input, "id"), Str(input, "target"),
      base::BindOnce(
          [](base::WeakPtr<ClaudeTools> self, std::string code,
             base::expected<ExtensionSession*, std::string> session) {
            if (!self) {
              return;
            }
            if (!session.has_value()) {
              self->Finish(ToolResult::Error(session.error()));
              return;
            }
            (*session)->session->Send(
                "Runtime.evaluate",
                base::DictValue()
                    .Set("expression", code)
                    .Set("awaitPromise", true)
                    .Set("returnByValue", true)
                    .Set("replMode", true)
                    .Set("timeout", 20000),
                base::BindOnce(&ClaudeTools::FinishEvaluation,
                               self->run_weak_factory_.GetWeakPtr()));
          },
          run_weak_factory_.GetWeakPtr(), code));
}

void ClaudeTools::ExtensionContentScriptJs(const std::string& extension,
                                           const std::string& code) {
  content::WebContents* tab = web_contents();
  if (!tab) {
    Finish(ToolResult::Error(
        "A content script runs on a tab: the one you act on is closed."));
    return;
  }
  timeout_.Start(FROM_HERE, kExtensionTimeout,
                 base::BindOnce(&ClaudeTools::Finish,
                                run_weak_factory_.GetWeakPtr(),
                                ToolResult::Error(
                                    "The page didn't answer in time.")));
  if (!content_script_session_) {
    content_script_session_ = std::make_unique<ExtensionSession>();
    content_script_session_->type = kContentScript;
    content_script_session_->session = std::make_unique<DevToolsSession>(
        tab,
        base::BindRepeating(&ClaudeTools::OnExtensionEvent,
                            weak_factory_.GetWeakPtr(),
                            std::string(kContentScript)),
        base::BindRepeating(&ClaudeTools::OnExtensionAttach,
                            weak_factory_.GetWeakPtr(),
                            std::string(kContentScript)));
  }
  // Runtime.enable again: its answer comes after the worlds it tells of.
  content_script_session_->session->Send(
      "Runtime.enable", base::DictValue(),
      base::BindOnce(
          [](base::WeakPtr<ClaudeTools> self, std::string extension,
             std::string code, DevToolsSession::Result enabled) {
            if (!self) {
              return;
            }
            if (!enabled.has_value()) {
              self->Finish(ToolResult::Error(enabled.error()));
              return;
            }
            const std::string origin = "chrome-extension://" + extension;
            std::optional<int> world;
            for (const auto& [id, world_origin] :
                 self->content_script_session_->worlds) {
              if (world_origin == origin) {
                world = id;
                break;
              }
            }
            if (!world) {
              self->Finish(ToolResult::Error(
                  "The extension has no content script on this tab's page "
                  "(or it hasn't run yet)."));
              return;
            }
            self->content_script_session_->session->Send(
                "Runtime.evaluate",
                base::DictValue()
                    .Set("expression", code)
                    .Set("contextId", *world)
                    .Set("awaitPromise", true)
                    .Set("returnByValue", true)
                    .Set("replMode", true)
                    .Set("timeout", 20000),
                base::BindOnce(&ClaudeTools::FinishEvaluation,
                               self->run_weak_factory_.GetWeakPtr()));
          },
          run_weak_factory_.GetWeakPtr(), extension, code));
}

void ClaudeTools::FinishEvaluation(Result evaluated) {
  if (!evaluated.has_value()) {
    Finish(ToolResult::Error(evaluated.error()));
    return;
  }
  if (const base::DictValue* exception =
          evaluated->FindDict("exceptionDetails")) {
    const std::string* description =
        exception->FindStringByDottedPath("exception.description");
    Finish(ToolResult::Error(description ? *description
                                         : Str(*exception, "text")));
    return;
  }
  const base::DictValue* result = evaluated->FindDict("result");
  std::string text;
  if (!result) {
    text = "undefined";
  } else if (const base::Value* value = result->Find("value")) {
    text = Json(*value);
  } else if (const std::string* description =
                 result->FindString("description")) {
    text = *description;
  } else {
    text = Str(*result, "type");
  }
  if (text.size() > kMaxJsChars) {
    text.resize(kMaxJsChars);
    text += "… (cut)";
  }
  Finish(ToolResult::Text(std::move(text)));
}

void ClaudeTools::ExtensionConsole(base::DictValue input) {
  const bool only_new = input.FindBool("only_new").value_or(true);
  WithExtensionSession(
      Str(input, "id"), Str(input, "target"),
      base::BindOnce(
          [](base::WeakPtr<ClaudeTools> self, bool only_new,
             base::expected<ExtensionSession*, std::string> session) {
            if (!self) {
              return;
            }
            if (!session.has_value()) {
              self->Finish(ToolResult::Error(session.error()));
              return;
            }
            self->delay_.Start(
                FROM_HERE, kSettle,
                base::BindOnce(
                    [](ClaudeTools* self, ExtensionSession* session,
                       bool only_new) {
                      std::string text;
                      for (const ConsoleEntry& entry : session->console) {
                        if (only_new && entry.seq <= session->console_read_seq) {
                          continue;
                        }
                        base::StrAppend(&text,
                                        {"[", entry.level, "] ", entry.text});
                        if (!entry.source.empty()) {
                          base::StrAppend(&text, {"  (", entry.source, ")"});
                        }
                        text += "\n";
                      }
                      if (!session->console.empty()) {
                        session->console_read_seq =
                            session->console.back().seq;
                      }
                      self->Finish(ToolResult::Text(
                          text.empty() ? std::string(only_new
                                                         ? "No new console "
                                                           "messages."
                                                         : "No console "
                                                           "messages.")
                                       : std::move(text)));
                    },
                    base::Unretained(self.get()), *session, only_new));
          },
          run_weak_factory_.GetWeakPtr(), only_new));
}

void ClaudeTools::ExtensionNetwork(base::DictValue input) {
  const bool only_new = input.FindBool("only_new").value_or(true);
  WithExtensionSession(
      Str(input, "id"), Str(input, "target"),
      base::BindOnce(
          [](base::WeakPtr<ClaudeTools> self, bool only_new,
             base::expected<ExtensionSession*, std::string> session) {
            if (!self) {
              return;
            }
            if (!session.has_value()) {
              self->Finish(ToolResult::Error(session.error()));
              return;
            }
            ExtensionSession* s = *session;
            std::string text;
            for (size_t i = only_new ? s->requests_read : 0;
                 i < s->requests.size(); ++i) {
              base::StrAppend(&text, {s->requests[i], "\n"});
            }
            s->requests_read = s->requests.size();
            self->Finish(ToolResult::Text(
                text.empty()
                    ? std::string(
                          "No requests yet (they're recorded from Claude's "
                          "first use of this target on).")
                    : std::move(text)));
          },
          run_weak_factory_.GetWeakPtr(), only_new));
}

}  // namespace compass::claude
