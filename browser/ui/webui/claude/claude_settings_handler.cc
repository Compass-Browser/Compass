// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/browser_process.h"
#include "compass/browser/ui/webui/claude/claude_settings_handler.h"

#include <utility>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/path_service.h"
#include "base/process/launch.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/select_file_policy/chrome_select_file_policy.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/common/chrome_paths_internal.h"
#include "compass/browser/claude/ai_provider.h"
#include "compass/browser/claude/chatgpt_account.h"
#include "compass/browser/claude/claude_api.h"
#include "compass/browser/claude/claude_client.h"
#include "compass/browser/claude/claude_credentials.h"
#include "compass/browser/claude/claude_memory.h"
#include "compass/browser/claude/claude_prefs.h"
#include "compass/browser/claude/claude_quick.h"
#include "compass/browser/claude/mcp_apps.h"
#include "compass/browser/ui/claude/claude_files_config.h"
#include "compass/browser/ui/claude/sidebar_spaces.h"
#include "compass/browser/ui/webui/claude/chatgpt_sign_in.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/shell_dialogs/selected_file_info.h"

#if BUILDFLAG(IS_MAC)
#include "compass/browser/claude/on_device_model.h"
#endif

namespace compass::claude {

namespace {

mojom::AuthStyle ToMojo(AuthStyle style) {
  return style == AuthStyle::kBearer ? mojom::AuthStyle::kBearer
                                     : mojom::AuthStyle::kApiKey;
}

AuthStyle FromMojo(mojom::AuthStyle style) {
  return style == mojom::AuthStyle::kBearer ? AuthStyle::kBearer
                                            : AuthStyle::kApiKey;
}

#if BUILDFLAG(IS_POSIX) || BUILDFLAG(IS_WIN)
// compass-mcp talks to the browser over a Unix socket, or a named pipe on
// Windows (the page says MCP isn't supported elsewhere).

#if BUILDFLAG(IS_WIN)
constexpr char kMcpRelayName[] = "compass-mcp.exe";
#else
constexpr char kMcpRelayName[] = "compass-mcp";
#endif

// How apps start Compass's MCP server: the app's compass-mcp, with the user
// data directory when it isn't the default one (development builds).
McpServer McpServerSpec() {
  base::FilePath exe_dir;
  base::PathService::Get(base::DIR_EXE, &exe_dir);
  McpServer server;
  server.command = exe_dir.AppendASCII(kMcpRelayName);
  base::FilePath user_data;
  base::FilePath default_user_data;
  base::PathService::Get(chrome::DIR_USER_DATA, &user_data);
  if (chrome::GetDefaultUserDataDirectory(&default_user_data) &&
      user_data != default_user_data) {
    server.args.push_back("--user-data-dir=" + user_data.AsUTF8Unsafe());
  }
  return server;
}

mojom::FilesAccess ToMojo(prefs::FilesAccess access) {
  switch (access) {
    case prefs::FilesAccess::kSave:
      return mojom::FilesAccess::kSave;
    case prefs::FilesAccess::kFolder:
      return mojom::FilesAccess::kFolder;
    case prefs::FilesAccess::kOff:
      break;
  }
  return mojom::FilesAccess::kOff;
}

prefs::FilesAccess FromMojo(mojom::FilesAccess access) {
  switch (access) {
    case mojom::FilesAccess::kSave:
      return prefs::FilesAccess::kSave;
    case mojom::FilesAccess::kFolder:
      return prefs::FilesAccess::kFolder;
    case mojom::FilesAccess::kOff:
      break;
  }
  return prefs::FilesAccess::kOff;
}

// GetMcpApps(), off the UI thread (file checks).
mojom::McpAppsStatePtr ReadMcpApps(const base::FilePath& claude_code_path) {
  auto state = mojom::McpAppsState::New();
  state->claude_code_found = FindClaudeCode(claude_code_path).has_value();
  state->claude_code_added =
      state->claude_code_found && ConfigHasCompass(ClaudeCodeConfigPath());
  state->claude_desktop_found = ClaudeDesktopInstalled();
  state->claude_desktop_added =
      state->claude_desktop_found &&
      ConfigHasCompass(ClaudeDesktopConfigPath());
  state->config_json = McpConfigJson(McpServerSpec());
  return state;
}

// AddMcpApp(), off the UI thread: the error for the user, or empty.
std::string AddMcpAppNow(mojom::McpApp app,
                         const base::FilePath& claude_code_path) {
  const McpServer server = McpServerSpec();
  if (app == mojom::McpApp::kClaudeDesktop) {
    switch (AddCompassToConfig(ClaudeDesktopConfigPath(), server)) {
      case AddResult::kAdded:
        return std::string();
      case AddResult::kNotJson:
        return l10n_util::GetStringUTF8(
            IDS_COMPASS_SETTINGS_CLAUDE_MCP_DESKTOP_NOT_JSON);
      case AddResult::kCantWrite:
        return l10n_util::GetStringUTF8(
            IDS_COMPASS_SETTINGS_CLAUDE_MCP_DESKTOP_CANT_WRITE);
    }
  }
  const std::optional<base::FilePath> program =
      FindClaudeCode(claude_code_path);
  if (!program) {
    return l10n_util::GetStringUTF8(
        IDS_COMPASS_SETTINGS_CLAUDE_MCP_NO_CLAUDE_CODE);
  }
  // `claude mcp add` refuses a name it has: an older Compass (another path)
  // goes first.
  base::CommandLine remove(*program);
  for (const std::string& arg : ClaudeCodeRemoveArgs()) {
    remove.AppendArg(arg);
  }
  std::string ignored;
  base::GetAppOutputAndError(remove, &ignored);
  base::CommandLine add(*program);
  for (const std::string& arg : ClaudeCodeAddArgs(server)) {
    add.AppendArg(arg);
  }
  std::string output;
  int exit_code = -1;
  base::GetAppOutputWithExitCode(add, &output, &exit_code);
  if (exit_code == 0) {
    return std::string();
  }
  return l10n_util::GetStringFUTF8(
      IDS_COMPASS_SETTINGS_CLAUDE_MCP_CLAUDE_CODE_FAILED,
      base::UTF8ToUTF16(base::TrimWhitespaceASCII(output, base::TRIM_ALL)));
}
#endif  // BUILDFLAG(IS_POSIX) || BUILDFLAG(IS_WIN)

}  // namespace

ClaudeSettingsHandler::ClaudeSettingsHandler(
    Profile* profile,
    mojo::PendingReceiver<mojom::SettingsHandler> receiver)
    : profile_(profile), receiver_(this, std::move(receiver)) {}

ClaudeSettingsHandler::~ClaudeSettingsHandler() {
  if (folder_dialog_) {
    folder_dialog_->ListenerDestroyed();
  }
}

namespace {

// Settings usage: a change in the AI pane (docs/design/analytics.md).
void CountAiSettingChange() {
  if (g_browser_process && g_browser_process->local_state()) {
    reports::CountSettingsChange(*g_browser_process->local_state(), "ai");
  }
}

}  // namespace

void ClaudeSettingsHandler::SetWebContents(content::WebContents* web_contents) {
  web_contents_ = web_contents ? web_contents->GetWeakPtr() : nullptr;
}

void ClaudeSettingsHandler::SetLoaderFactoryForTesting(
    scoped_refptr<network::SharedURLLoaderFactory> factory) {
  loader_factory_ = std::move(factory);
}

void ClaudeSettingsHandler::GetState(GetStateCallback callback) {
  const PrefService* prefs = profile_->GetPrefs();
  const AIProvider provider = prefs::CurrentProvider(*prefs);
  // The provider's own setting of |name| (its key, base URL, models).
  const auto current = [prefs](const char* name) {
    return prefs->GetString(prefs::CurrentPref(*prefs, name));
  };
  auto state = mojom::SettingsState::New();
  state->provider = std::string(ProviderId(provider));
  for (AIProvider choice : kAllProviders) {
    state->providers.push_back(
        mojom::Provider::New(std::string(ProviderId(choice)),
                             std::string(ProviderDisplayName(choice))));
  }
  state->privacy_note = std::string(PrivacyNote(provider));
  state->key_placeholder = std::string(KeyPlaceholder(provider));
  state->default_base_url = std::string(DefaultBaseUrl(provider));
  // Claude Code is Claude's: another provider's chat runs on its API.
  state->backend = provider == AIProvider::kAnthropic &&
                           prefs->GetInteger(prefs::kBackend) ==
                               static_cast<int>(Backend::kClaudeCode)
                       ? mojom::Backend::kClaudeCode
                       : mojom::Backend::kApiKey;
  state->claude_code_path = prefs->GetString(prefs::kClaudeCodePath);
#if BUILDFLAG(IS_POSIX) || BUILDFLAG(IS_WIN)
  state->claude_code_tools = true;
#endif
  state->has_key = ClaudeCredentials::HasApiKey(profile_);
  state->key_hint = ClaudeCredentials::GetApiKeyHint(profile_);
  state->set_up = ClaudeCredentials::IsSetUp(*prefs);
  state->chatgpt_signed_in = ChatGPTAccount::IsSignedIn(*prefs);
  state->chatgpt_email = ChatGPTAccount::AccountEmail(*prefs);
  if (provider == AIProvider::kOpenAI) {
    ChatGPTAccount* account = ChatGPTAccount::ForProfile(profile_);
    state->chatgpt_note = state->chatgpt_signed_in
                              ? account->last_token_error()
                              : account->ended_reason();
  }
  state->base_url = current(prefs::kBaseUrl);
  state->auth_style = ToMojo(EndpointFromPrefs(*prefs).auth_style);
  state->model = current(prefs::kModel);
  state->browser_scope = prefs->GetBoolean(prefs::kBrowserScope);
  state->accept_token_risks = prefs->GetBoolean(prefs::kAcceptTokenRisks);
#if BUILDFLAG(IS_POSIX) || BUILDFLAG(IS_WIN)
  state->mcp_supported = true;
#endif
  state->mcp_enabled = prefs->GetBoolean(prefs::kMcpEnabled);
  state->memory_supported = ClaudeMemory::Get(profile_) != nullptr;
  state->memory_enabled = prefs->GetBoolean(prefs::kMemoryEnabled);
  state->memory_save = prefs->GetBoolean(prefs::kMemorySave);
  state->files_access = ToMojo(GetFilesConfig(profile_).access);
  state->files_folder = prefs->GetString(prefs::kFilesFolder);
  state->default_save_folder = DefaultSaveFolder(profile_).AsUTF8Unsafe();
  state->claude_code_own_tools = prefs->GetBoolean(prefs::kClaudeCodeOwnTools);
  state->devtools = prefs->GetBoolean(prefs::kDevTools);
  state->boosts = prefs->GetBoolean(prefs::kBoosts);
  state->plugins = prefs->GetBoolean(prefs::kPlugins);
  state->god_mode = prefs->GetBoolean(prefs::kGodMode);
  state->god_mode_always_allowed = static_cast<int32_t>(
      prefs->GetList(prefs::kGodModeAlwaysAllowed).size());
  state->sidebar_supported = ClaudeQuick::Get(profile_) != nullptr;
  state->name_link_folders = prefs->GetBoolean(prefs::kNameLinkFolders);
  state->name_link_folders_model = current(prefs::kNameLinkFoldersModel);
  state->tidy_today = prefs->GetBoolean(prefs::kTidyToday);
  state->tidy_today_model = current(prefs::kTidyTodayModel);
  state->short_tab_titles = prefs->GetBoolean(prefs::kShortTabTitles);
  state->short_tab_titles_model = current(prefs::kShortTabTitlesModel);
  state->command_bar_ask = prefs->GetBoolean(prefs::kCommandBarAsk);
  state->command_bar_ask_model = current(prefs::kCommandBarAskModel);
#if BUILDFLAG(IS_MAC)
  state->on_device_supported =
      state->sidebar_supported && OnDeviceModel::Get() != nullptr;
#endif
  state->sidebar_on_device =
      state->on_device_supported && prefs->GetBoolean(prefs::kSidebarOnDevice);
  for (const base::Value& client : prefs->GetList(prefs::kMcpAllowedClients)) {
    if (client.is_string()) {
      state->mcp_allowed_clients.push_back(client.GetString());
    }
  }
  std::move(callback).Run(std::move(state));
}

void ClaudeSettingsHandler::SetProvider(const std::string& provider) {
  CountAiSettingChange();
  if (const std::optional<AIProvider> parsed = ParseProvider(provider)) {
    profile_->GetPrefs()->SetString(prefs::kProvider,
                                    std::string(ProviderId(*parsed)));
  }
}

void ClaudeSettingsHandler::SetApiKey(const std::string& key,
                                      SetApiKeyCallback callback) {
  CountAiSettingChange();
  ClaudeCredentials::SetApiKey(profile_, key, std::move(callback));
}

void ClaudeSettingsHandler::SignInWithChatGPT(
    SignInWithChatGPTCallback callback) {
  SignInWithChatGPTInTab(profile_, std::move(callback));
}

void ClaudeSettingsHandler::SignOutOfChatGPT(
    SignOutOfChatGPTCallback callback) {
  ChatGPTAccount::ForProfile(profile_)->SignOut(std::move(callback));
}

void ClaudeSettingsHandler::SetEndpoint(const std::string& base_url,
                                        mojom::AuthStyle auth_style,
                                        SetEndpointCallback callback) {
  CountAiSettingChange();
  PrefService* prefs = profile_->GetPrefs();
  const AIProvider provider = prefs::CurrentProvider(*prefs);
  const std::string pref = prefs::ProviderPref(prefs::kBaseUrl, provider);
  const std::string_view trimmed =
      base::TrimWhitespaceASCII(base_url, base::TRIM_ALL);
  // An OpenAI-compatible server has no URL of its own: empty clears it
  // (there's no server until one is given) rather than being refused.
  std::optional<GURL> url;
  if (!trimmed.empty() || provider != AIProvider::kCompatible) {
    url = ParseBaseUrl(trimmed, provider);
    if (!url) {
      std::move(callback).Run(false);
      return;
    }
  }
  // The provider's own API is the default, kept as no URL.
  if (!url || trimmed.empty() || *url == GURL(DefaultBaseUrl(provider))) {
    prefs->ClearPref(pref);
  } else {
    prefs->SetString(pref, url->spec());
  }
  // The auth style is Anthropic's (gateways); another provider sends a
  // bearer token.
  if (provider == AIProvider::kAnthropic) {
    prefs->SetInteger(prefs::kAuthStyle,
                      static_cast<int>(FromMojo(auth_style)));
  }
  std::move(callback).Run(true);
}

void ClaudeSettingsHandler::SetModel(const std::string& model) {
  CountAiSettingChange();
  SetProviderModel(prefs::kModel, model);
}

void ClaudeSettingsHandler::SetBackend(mojom::Backend backend) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetInteger(
      prefs::kBackend, static_cast<int>(backend == mojom::Backend::kClaudeCode
                                            ? Backend::kClaudeCode
                                            : Backend::kApiKey));
}

void ClaudeSettingsHandler::SetClaudeCodePath(const std::string& path) {
  CountAiSettingChange();
  const std::string_view trimmed =
      base::TrimWhitespaceASCII(path, base::TRIM_ALL);
  if (trimmed.empty()) {
    profile_->GetPrefs()->ClearPref(prefs::kClaudeCodePath);
  } else {
    profile_->GetPrefs()->SetString(prefs::kClaudeCodePath,
                                    std::string(trimmed));
  }
}

void ClaudeSettingsHandler::SetBrowserScope(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kBrowserScope, enabled);
}

void ClaudeSettingsHandler::SetAcceptTokenRisks(bool accepted) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kAcceptTokenRisks, accepted);
}

void ClaudeSettingsHandler::SetMcpEnabled(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kMcpEnabled, enabled);
}

void ClaudeSettingsHandler::ForgetMcpClient(const std::string& client) {
  CountAiSettingChange();
  ScopedListPrefUpdate update(profile_->GetPrefs(), prefs::kMcpAllowedClients);
  update->EraseValue(base::Value(client));
}

void ClaudeSettingsHandler::GetMcpApps(GetMcpAppsCallback callback) {
#if BUILDFLAG(IS_POSIX) || BUILDFLAG(IS_WIN)
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ReadMcpApps,
                     base::FilePath::FromUTF8Unsafe(
                         profile_->GetPrefs()->GetString(
                             prefs::kClaudeCodePath))),
      std::move(callback));
#else
  std::move(callback).Run(mojom::McpAppsState::New());
#endif
}

void ClaudeSettingsHandler::AddMcpApp(mojom::McpApp app,
                                      AddMcpAppCallback callback) {
#if BUILDFLAG(IS_POSIX) || BUILDFLAG(IS_WIN)
  // An app with Compass in its list gets an error until MCP clients are
  // allowed: adding one is asking for that too.
  profile_->GetPrefs()->SetBoolean(prefs::kMcpEnabled, true);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&AddMcpAppNow, app,
                     base::FilePath::FromUTF8Unsafe(
                         profile_->GetPrefs()->GetString(
                             prefs::kClaudeCodePath))),
      std::move(callback));
#else
  std::move(callback).Run(std::string());
#endif
}

void ClaudeSettingsHandler::SetMemoryEnabled(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kMemoryEnabled, enabled);
}

void ClaudeSettingsHandler::SetMemorySave(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kMemorySave, enabled);
}

void ClaudeSettingsHandler::SetDevTools(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kDevTools, enabled);
}

void ClaudeSettingsHandler::SetBoosts(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kBoosts, enabled);
}

void ClaudeSettingsHandler::SetPlugins(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kPlugins, enabled);
}

void ClaudeSettingsHandler::SetGodMode(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kGodMode, enabled);
}

void ClaudeSettingsHandler::ForgetGodModeAnswers() {
  CountAiSettingChange();
  profile_->GetPrefs()->ClearPref(prefs::kGodModeAlwaysAllowed);
}

void ClaudeSettingsHandler::GetSpaces(GetSpacesCallback callback) {
  std::vector<mojom::SpaceSettingsPtr> result;
  SidebarSpaces* spaces = SidebarSpaces::Get(profile_);
  if (!spaces) {
    std::move(callback).Run(std::move(result));
    return;
  }
  const PrefService& prefs = *profile_->GetPrefs();
  for (const auto& space : spaces->space_list().spaces()) {
    const base::Uuid& id = space->id();
    auto on = [&](const char* pref) {
      return prefs::GetSpaceValue(prefs, id, pref).GetBool();
    };
    auto settings = mojom::SpaceSettings::New();
    settings->id = id.AsLowercaseString();
    settings->name = base::UTF16ToUTF8(space->name());
    switch (prefs::GetSpaceMode(prefs, id)) {
      case prefs::SpaceMode::kProfile:
        settings->mode = mojom::SpaceMode::kProfile;
        break;
      case prefs::SpaceMode::kOwn:
        settings->mode = mojom::SpaceMode::kOwn;
        break;
      case prefs::SpaceMode::kOff:
        settings->mode = mojom::SpaceMode::kOff;
        break;
    }
    settings->god_mode = on(prefs::kGodMode);
    settings->browser_scope = on(prefs::kBrowserScope);
    settings->devtools = on(prefs::kDevTools);
    settings->boosts = on(prefs::kBoosts);
    settings->plugins = on(prefs::kPlugins);
    settings->memory_enabled = on(prefs::kMemoryEnabled);
    settings->memory_save = on(prefs::kMemorySave);
    settings->files_access = ToMojo(static_cast<prefs::FilesAccess>(
        prefs::GetSpaceValue(prefs, id, prefs::kFilesAccess).GetInt()));
    result.push_back(std::move(settings));
  }
  std::move(callback).Run(std::move(result));
}

void ClaudeSettingsHandler::SetSpaceMode(const std::string& id,
                                         mojom::SpaceMode mode) {
  CountAiSettingChange();
  prefs::SpaceMode value = prefs::SpaceMode::kProfile;
  if (mode == mojom::SpaceMode::kOwn) {
    value = prefs::SpaceMode::kOwn;
  } else if (mode == mojom::SpaceMode::kOff) {
    value = prefs::SpaceMode::kOff;
  }
  prefs::SetSpaceMode(profile_->GetPrefs(), base::Uuid::ParseLowercase(id),
                      value);
}

void ClaudeSettingsHandler::SetSpaceSwitch(const std::string& id,
                                           mojom::SpaceSwitch which,
                                           bool enabled) {
  CountAiSettingChange();
  const char* pref = nullptr;
  switch (which) {
    case mojom::SpaceSwitch::kGodMode:
      pref = prefs::kGodMode;
      break;
    case mojom::SpaceSwitch::kBrowserScope:
      pref = prefs::kBrowserScope;
      break;
    case mojom::SpaceSwitch::kDevTools:
      pref = prefs::kDevTools;
      break;
    case mojom::SpaceSwitch::kBoosts:
      pref = prefs::kBoosts;
      break;
    case mojom::SpaceSwitch::kPlugins:
      pref = prefs::kPlugins;
      break;
    case mojom::SpaceSwitch::kMemoryEnabled:
      pref = prefs::kMemoryEnabled;
      break;
    case mojom::SpaceSwitch::kMemorySave:
      pref = prefs::kMemorySave;
      break;
  }
  prefs::SetSpaceValue(profile_->GetPrefs(), base::Uuid::ParseLowercase(id),
                       pref, base::Value(enabled));
}

void ClaudeSettingsHandler::SetSpaceFilesAccess(const std::string& id,
                                                mojom::FilesAccess access) {
  CountAiSettingChange();
  prefs::SetSpaceValue(profile_->GetPrefs(), base::Uuid::ParseLowercase(id),
                       prefs::kFilesAccess,
                       base::Value(static_cast<int>(FromMojo(access))));
}

void ClaudeSettingsHandler::SetNameLinkFolders(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kNameLinkFolders, enabled);
}

void ClaudeSettingsHandler::SetNameLinkFoldersModel(
    const std::string& model) {
  CountAiSettingChange();
  SetProviderModel(prefs::kNameLinkFoldersModel, model);
}

void ClaudeSettingsHandler::SetTidyToday(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kTidyToday, enabled);
}

void ClaudeSettingsHandler::SetTidyTodayModel(const std::string& model) {
  CountAiSettingChange();
  SetProviderModel(prefs::kTidyTodayModel, model);
}

void ClaudeSettingsHandler::SetShortTabTitles(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kShortTabTitles, enabled);
}

void ClaudeSettingsHandler::SetShortTabTitlesModel(const std::string& model) {
  CountAiSettingChange();
  SetProviderModel(prefs::kShortTabTitlesModel, model);
}

void ClaudeSettingsHandler::SetCommandBarAsk(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kCommandBarAsk, enabled);
}

void ClaudeSettingsHandler::SetCommandBarAskModel(const std::string& model) {
  CountAiSettingChange();
  SetProviderModel(prefs::kCommandBarAskModel, model);
}

void ClaudeSettingsHandler::SetSidebarOnDevice(bool on_device) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kSidebarOnDevice, on_device);
}

void ClaudeSettingsHandler::CheckOnDevice(CheckOnDeviceCallback callback) {
#if BUILDFLAG(IS_MAC)
  if (OnDeviceModel* model = OnDeviceModel::Get()) {
    model->CheckAvailability(base::BindOnce(
        [](CheckOnDeviceCallback callback,
           OnDeviceAvailability availability) {
          std::move(callback).Run(DescribeOnDeviceAvailability(availability));
        },
        std::move(callback)));
    return;
  }
#endif
  std::move(callback).Run(l10n_util::GetStringUTF8(
      IDS_COMPASS_CLAUDE_APPLE_INTELLIGENCE_UNAVAILABLE));
}

void ClaudeSettingsHandler::SetProviderModel(const char* name,
                                             const std::string& model) {
  const std::string pref = prefs::CurrentPref(*profile_->GetPrefs(), name);
  const std::string_view trimmed =
      base::TrimWhitespaceASCII(model, base::TRIM_ALL);
  if (trimmed.empty()) {
    profile_->GetPrefs()->ClearPref(pref);
  } else {
    profile_->GetPrefs()->SetString(pref, std::string(trimmed));
  }
}

void ClaudeSettingsHandler::SetFilesAccess(mojom::FilesAccess access) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetInteger(prefs::kFilesAccess,
                                   static_cast<int>(FromMojo(access)));
}

void ClaudeSettingsHandler::ChooseFilesFolder(
    ChooseFilesFolderCallback callback) {
  if (folder_dialog_ || !web_contents_) {
    // One at a time; none without the page's window.
    std::move(callback).Run(std::string());
    return;
  }
  folder_callback_ = std::move(callback);
  folder_dialog_ = ui::SelectFileDialog::Create(
      this, std::make_unique<ChromeSelectFilePolicy>(web_contents_.get()));
  const FilesConfig config = GetFilesConfig(profile_);
  folder_dialog_->SelectFile(
      ui::SelectFileDialog::SELECT_FOLDER,
      l10n_util::GetStringUTF16(IDS_COMPASS_CLAUDE_FOLDER_DIALOG_TITLE),
      config.folder.empty() ? DefaultSaveFolder(profile_) : config.folder,
      /*file_types=*/nullptr, /*file_type_index=*/0,
      /*default_extension=*/base::FilePath::StringType(),
      web_contents_->GetTopLevelNativeWindow());
}

void ClaudeSettingsHandler::FileSelected(const ui::SelectedFileInfo& file,
                                         int index) {
  folder_dialog_.reset();
  const std::string folder = file.path().AsUTF8Unsafe();
  profile_->GetPrefs()->SetString(prefs::kFilesFolder, folder);
  if (folder_callback_) {
    std::move(folder_callback_).Run(folder);
  }
}

void ClaudeSettingsHandler::FileSelectionCanceled() {
  folder_dialog_.reset();
  if (folder_callback_) {
    std::move(folder_callback_).Run(std::string());
  }
}

void ClaudeSettingsHandler::ClearFilesFolder() {
  profile_->GetPrefs()->ClearPref(prefs::kFilesFolder);
}

void ClaudeSettingsHandler::SetClaudeCodeOwnTools(bool enabled) {
  CountAiSettingChange();
  profile_->GetPrefs()->SetBoolean(prefs::kClaudeCodeOwnTools, enabled);
}

void ClaudeSettingsHandler::GetMemories(GetMemoriesCallback callback) {
  ClaudeMemory* memory = ClaudeMemory::Get(profile_);
  if (!memory) {
    std::move(callback).Run({});
    return;
  }
  memory->WhenLoaded(base::BindOnce(
      [](base::WeakPtr<ClaudeMemory> memory, GetMemoriesCallback callback) {
        std::vector<mojom::MemoryPtr> memories;
        if (memory) {
          for (const MemoryEntry& entry : memory->entries()) {
            memories.push_back(mojom::Memory::New(entry.id, entry.text));
          }
        }
        std::move(callback).Run(std::move(memories));
      },
      memory->GetWeakPtr(), std::move(callback)));
}

void ClaudeSettingsHandler::AddMemory(const std::string& text,
                                      AddMemoryCallback callback) {
  ClaudeMemory* memory = ClaudeMemory::Get(profile_);
  if (!memory) {
    std::move(callback).Run(
        l10n_util::GetStringUTF8(IDS_COMPASS_CLAUDE_MEMORY_UNAVAILABLE));
    return;
  }
  base::expected<MemoryEntry, std::string> added = memory->Add(text);
  std::move(callback).Run(added.has_value() ? std::string() : added.error());
}

void ClaudeSettingsHandler::UpdateMemory(const std::string& id,
                                         const std::string& text,
                                         UpdateMemoryCallback callback) {
  ClaudeMemory* memory = ClaudeMemory::Get(profile_);
  if (!memory) {
    std::move(callback).Run(
        l10n_util::GetStringUTF8(IDS_COMPASS_CLAUDE_MEMORY_UNAVAILABLE));
    return;
  }
  base::expected<MemoryEntry, std::string> updated = memory->Update(id, text);
  std::move(callback).Run(updated.has_value() ? std::string()
                                              : updated.error());
}

void ClaudeSettingsHandler::RemoveMemory(const std::string& id) {
  if (ClaudeMemory* memory = ClaudeMemory::Get(profile_)) {
    memory->Remove(id);
  }
}

void ClaudeSettingsHandler::RemoveAllMemories() {
  if (ClaudeMemory* memory = ClaudeMemory::Get(profile_)) {
    memory->RemoveAll();
  }
}

void ClaudeSettingsHandler::TestConnection(TestConnectionCallback callback) {
  const PrefService* prefs = profile_->GetPrefs();
  // Claude Code mode is Anthropic's only.
  if (prefs::CurrentProvider(*prefs) == AIProvider::kAnthropic &&
      prefs->GetInteger(prefs::kBackend) ==
          static_cast<int>(Backend::kClaudeCode)) {
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(
            [](base::FilePath configured) -> std::optional<ClaudeCodeStatus> {
              std::optional<base::FilePath> program =
                  FindClaudeCode(configured);
              if (!program) {
                return std::nullopt;
              }
              return CheckClaudeCode(*program);
            },
            base::FilePath::FromUTF8Unsafe(
                prefs->GetString(prefs::kClaudeCodePath))),
        base::BindOnce(&ClaudeSettingsHandler::OnClaudeCodeChecked,
                       weak_factory_.GetWeakPtr(), std::move(callback)));
    return;
  }
  ClaudeCredentials::GetApiKey(
      profile_, base::BindOnce(&ClaudeSettingsHandler::OnKeyForTest,
                               weak_factory_.GetWeakPtr(), std::move(callback)));
}

void ClaudeSettingsHandler::OnKeyForTest(TestConnectionCallback callback,
                                         std::optional<std::string> key) {
  auto result = mojom::ConnectionResult::New();
  if (!key) {
    if (UsesChatGPT(*profile_->GetPrefs())) {
      result->error = ClaudeCredentials::MissingKeyMessage(profile_);
    } else if (ClaudeCredentials::HasApiKey(profile_)) {
      result->error =
          l10n_util::GetStringUTF8(IDS_COMPASS_CLAUDE_KEY_UNREADABLE);
    } else if (prefs::CurrentProvider(*profile_->GetPrefs()) ==
               AIProvider::kCompatible) {
      // A key may not be needed, but the server's URL is.
      result->error =
          l10n_util::GetStringUTF8(IDS_COMPASS_CLAUDE_ENTER_BASE_URL);
    } else {
      result->error =
          l10n_util::GetStringUTF8(IDS_COMPASS_CLAUDE_ENTER_API_KEY);
    }
    std::move(callback).Run(std::move(result));
    return;
  }
  Endpoint endpoint = EndpointFromPrefs(*profile_->GetPrefs());
  endpoint.api_key = std::move(*key);
  if (NeedsTokenRisksAccepted(endpoint)) {
    result->error = l10n_util::GetStringUTF8(IDS_COMPASS_AI_TOKEN_RISKS);
    std::move(callback).Run(std::move(result));
    return;
  }
  scoped_refptr<network::SharedURLLoaderFactory> factory =
      loader_factory_ ? loader_factory_
                      : profile_->GetDefaultStoragePartition()
                            ->GetURLLoaderFactoryForBrowserProcess();
  client_ = std::make_unique<ClaudeClient>(std::move(factory),
                                           std::move(endpoint));
  client_->ListModels(base::BindOnce(&ClaudeSettingsHandler::OnModels,
                                     weak_factory_.GetWeakPtr(),
                                     std::move(callback)));
}

void ClaudeSettingsHandler::OnModels(
    TestConnectionCallback callback,
    base::expected<std::vector<ModelInfo>, std::string> models) {
  auto result = mojom::ConnectionResult::New();
  if (!models.has_value()) {
    result->error = models.error();
  } else {
    result->ok = true;
    for (const ModelInfo& model : *models) {
      result->models.push_back(
          mojom::Model::New(model.id, model.display_name));
    }
  }
  std::move(callback).Run(std::move(result));
}

void ClaudeSettingsHandler::OnClaudeCodeChecked(
    TestConnectionCallback callback,
    std::optional<ClaudeCodeStatus> status) {
  auto result = mojom::ConnectionResult::New();
  if (!status) {
    result->error =
        profile_->GetPrefs()->GetString(prefs::kClaudeCodePath).empty()
            ? l10n_util::GetStringUTF8(
                  IDS_COMPASS_CLAUDE_CODE_NOT_INSTALLED_SET_PATH)
            : l10n_util::GetStringUTF8(IDS_COMPASS_CLAUDE_CODE_NOT_AT_PATH);
  } else if (!status->ok) {
    result->error = std::move(status->text);
  } else {
    result->ok = true;
    result->detail = std::move(status->text);
  }
  std::move(callback).Run(std::move(result));
}

}  // namespace compass::claude
