// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_CLAUDE_CLAUDE_PREFS_H_
#define COMPASS_BROWSER_CLAUDE_CLAUDE_PREFS_H_

#include "base/values.h"

class PrefRegistrySimple;
class PrefService;

namespace base {
class Uuid;
}  // namespace base

// The Claude settings of a profile (docs/design/claude.md, "Settings"). None
// of them sync: a key belongs to the device it was typed on. (The memories
// themselves sync, with the spaces.)
namespace compass::claude::prefs {

// Who answers, and the per-provider names of the settings below (the key, its
// hint, the base URL and the models): ai_provider.h, prefs::kProvider,
// ProviderPref(). Read those through CurrentPref().
//
// The API key, encrypted with the OS's safe storage (os_crypt_async), in
// base64. Empty when none is set. Read and written by ClaudeCredentials only.
inline constexpr char kApiKey[] = "compass.claude.api_key";
// What settings show of the key (KeyHint()).
inline constexpr char kApiKeyHint[] = "compass.claude.api_key_hint";
// The base URL, as ParseBaseUrl() normalized it; empty for the Claude API.
inline constexpr char kBaseUrl[] = "compass.claude.base_url";
// How the key is sent (AuthStyle).
inline constexpr char kAuthStyle[] = "compass.claude.auth_style";
// What the chat runs on (claude_code.h Backend): 0, the Claude API (or the
// gateway) with the key; 1, the user's Claude Code, signed in with their
// Claude subscription (docs/design/claude.md, D8).
inline constexpr char kBackend[] = "compass.claude.backend";
// Claude Code's path; empty to look in the usual places (FindClaudeCode()).
inline constexpr char kClaudeCodePath[] = "compass.claude.claude_code_path";
// The model the chat uses.
inline constexpr char kModel[] = "compass.claude.model";
// "Let Claude use the whole browser": other tabs and windows, not only the
// current tab.
inline constexpr char kBrowserScope[] = "compass.claude.browser_scope";
// "Accept the risks of subscription tokens": a token from `claude
// setup-token` may be used as the key (IsOAuthToken()). Off, such a key is
// refused before anything is sent.
inline constexpr char kAcceptTokenRisks[] = "compass.claude.accept_token_risks";
// "Allow MCP clients": Claude Code and other MCP clients may use Claude's
// tools on this profile, through compass-mcp (docs/design/claude.md, D6).
inline constexpr char kMcpEnabled[] = "compass.claude.mcp_enabled";
// The MCP clients the user always allows, by the name they declare.
inline constexpr char kMcpAllowedClients[] =
    "compass.claude.mcp_allowed_clients";

// "Use memory": what Claude saved about the user goes into each new chat
// (docs/design/claude.md, "Memory"). Off, the memory tools aren't sent
// either; the memories stay.
inline constexpr char kMemoryEnabled[] = "compass.claude.memory_enabled";
// "Let Claude save memories": the memory tools are sent (with kMemoryEnabled).
inline constexpr char kMemorySave[] = "compass.claude.memory_save";

// Files (docs/design/claude.md, "Files"): FilesAccess's value. Off, the file
// tools refuse.
inline constexpr char kFilesAccess[] = "compass.claude.files_access";
// The folder for "Save files" (empty: Downloads) and "Use a folder" (empty:
// none chosen, as off), as a UTF-8 path.
inline constexpr char kFilesFolder[] = "compass.claude.files_folder";
// Claude Code mode with "Use a folder": Claude Code's own tools (files,
// shell, web) in the folder, each change asking the user.
inline constexpr char kClaudeCodeOwnTools[] =
    "compass.claude.claude_code_own_tools";

// "Let Claude use developer tools" (docs/design/claude.md, "Developer
// tools"): the devtools tools (network, styles, storage, performance,
// emulation) on the tab Claude acts on. Off by default; doesn't sync.
inline constexpr char kDevTools[] = "compass.claude.devtools";
// "Let Claude make Boosts" (docs/design/boosts.md): the Boost tools
// (list_boosts, save_boost, delete_boost). Off by default; doesn't sync.
// Boosts the user makes by hand don't depend on it.
inline constexpr char kBoosts[] = "compass.claude.boosts";
// "Let Claude make plugins" (docs/design/claude.md, "Plugins"): the plugin
// tools (list_plugins, get_plugin, test_plugin, save_plugin, delete_plugin)
// for live folders and tab previews. Off by default; doesn't sync.
inline constexpr char kPlugins[] = "compass.claude.plugins";
// "God mode" (docs/design/claude.md, "God mode"): every tool group as if its
// own switch were on (whole browser, developer tools, Boosts, plugins; files
// as "Save files" when off), plus the god tools: settings, extensions and
// extensions' code, workers and pages. The other switches keep their values,
// so turning it off restores them. Off by default; doesn't sync.
inline constexpr char kGodMode[] = "compass.claude.god_mode";
// The god tools' approvals the user answered "Don't ask again" (each an
// ApprovalRequest::remember_key, as "set_setting:<pref>").
inline constexpr char kGodModeAlwaysAllowed[] =
    "compass.claude.god_mode_always_allowed";
// The endpoint (its base URL) that refused the usual cache breakpoints (a
// gateway adding its own), and the CacheLevel that got through with it
// (CacheLevelFor()). Empty for none; another URL doesn't use it.
inline constexpr char kCacheLevelUrl[] = "compass.claude.cache_level_url";
inline constexpr char kCacheLevel[] = "compass.claude.cache_level";

// Claude in the sidebar (docs/design/ai-sidebar.md): each feature has its
// own switch, off by default, and asks Claude (ClaudeQuick) only while it's
// on. "Name Link Folders": Claude names link folders, and folder menus offer
// "Suggest a Name".
inline constexpr char kNameLinkFolders[] = "compass.claude.name_link_folders";
// The model "Name Link Folders" asks; each feature has its own (the chat
// keeps kModel).
inline constexpr char kNameLinkFoldersModel[] =
    "compass.claude.name_link_folders_model";
// "Tidy Today": Today's header and the command bar offer "Tidy", which asks
// Claude to group Today's loose entries into named folders.
inline constexpr char kTidyToday[] = "compass.claude.tidy_today";
// The model "Tidy Today" asks.
inline constexpr char kTidyTodayModel[] = "compass.claude.tidy_today_model";
// "Shorter Tab Titles": the sidebar shows Claude's short titles for long tab
// titles (display only; ShortTitler).
inline constexpr char kShortTabTitles[] = "compass.claude.short_tab_titles";
// The model "Shorter Tab Titles" asks.
inline constexpr char kShortTabTitlesModel[] =
    "compass.claude.short_tab_titles_model";
// "Answer Questions in the Command Bar": a typed line that reads as a
// question gets an "Ask Claude" row at the top of the command bar, whose
// short answer streams in under the field.
inline constexpr char kCommandBarAsk[] = "compass.claude.command_bar_ask";
// The model it asks: Claude Sonnet by default (kDefaultAskModel), quicker
// than the chat's Opus and better at answers than Haiku.
inline constexpr char kCommandBarAskModel[] =
    "compass.claude.command_bar_ask_model";
// kCommandBarAskModel's default.
inline constexpr char kDefaultAskModel[] = "claude-sonnet-5-5";
// "Answer with" for the sidebar's requests (docs/design/ai-sidebar.md, "On
// this device"): on, Name Link Folders, Tidy Today and Shorter Tab Titles
// ask Apple Intelligence on this Mac (OnDeviceModel), with no key and in
// Claude Code mode; off, the chat's provider. Ask in the command bar stays
// on the chat's provider. Read only where OnDeviceModel::Get() has a model.
inline constexpr char kSidebarOnDevice[] = "compass.claude.sidebar_on_device";

// Sign in with ChatGPT (docs/design/ai-providers.md, "Sign in with
// ChatGPT"): the OpenAI provider on the user's ChatGPT plan instead of a key.
// Signed in, it's used instead of the OpenAI key. The tokens (chatgpt::Session
// as JSON), encrypted with the OS's safe storage like the key, in base64;
// empty when signed out. Read and written by ChatGPTAccount only.
inline constexpr char kChatGPTSession[] =
    "compass.ai_providers.openai.chatgpt_session";
// The account's email, for the settings and the next sign-in's login_hint;
// empty when signed out.
inline constexpr char kChatGPTEmail[] =
    "compass.ai_providers.openai.chatgpt_email";
// This install's ext_agent_host_id, made once, before the first sign-in, and
// kept.
inline constexpr char kChatGPTHostId[] =
    "compass.ai_providers.openai.chatgpt_host_id";
// The client Compass was registered as (oaiapp_…), bound to the account and
// this install: kept after signing out, for the next sign-in.
inline constexpr char kChatGPTClientId[] =
    "compass.ai_providers.openai.chatgpt_client_id";

enum class FilesAccess {
  kOff = 0,
  kSave = 1,
  kFolder = 2,
};

// Whether Claude may use the whole browser: "Let Claude use the whole
// browser" (kBrowserScope), or god mode (kGodMode), which covers it.
bool BrowserScopeOn(const PrefService& prefs);
// Whether a tool group's switch is on: its own pref, or god mode.
bool GroupOn(const PrefService& prefs, const char* pref);

// AI per space (docs/design/claude.md, "Per space"): a space follows the
// profile's settings above, unless it has its own or AI is off in it. A
// dictionary by space id, of dictionaries: "mode" (SpaceMode), and the
// space's own values by pref name (kSpacePrefs). Doesn't sync, as the
// settings it stands in for.
inline constexpr char kSpaces[] = "compass.claude.spaces";

enum class SpaceMode {
  // Follows the profile: no entry.
  kProfile = 0,
  // Its own values of kSpacePrefs.
  kOwn = 1,
  // No AI in the space: no chat, no tools on its tabs, no sidebar features.
  kOff = 2,
};

// What a space can have its own value of: the switches, and kFilesAccess (the
// folder stays the profile's).
inline constexpr const char* kSpacePrefs[] = {
    kBrowserScope, kDevTools, kBoosts,      kPlugins,
    kGodMode,      kMemoryEnabled, kMemorySave, kFilesAccess,
};

SpaceMode GetSpaceMode(const PrefService& prefs, const base::Uuid& space);
// To kOwn, a space without values of its own starts from the profile's; to
// kOff, it keeps them for later; to kProfile, they go.
void SetSpaceMode(PrefService* prefs, const base::Uuid& space, SpaceMode mode);
// |pref|, one of kSpacePrefs, for |space|: its own value if it has any, else
// the profile's. What the settings show; whether it applies, the functions
// below say.
const base::Value& GetSpaceValue(const PrefService& prefs,
                                 const base::Uuid& space,
                                 const char* pref);
// Sets |space|'s own value of |pref|; nothing if it isn't kOwn.
void SetSpaceValue(PrefService* prefs,
                   const base::Uuid& space,
                   const char* pref,
                   base::Value value);
// |space| moved to another profile (as |to_space|): its settings go with it.
void MoveSpace(PrefService* from,
               const base::Uuid& space,
               PrefService* to,
               const base::Uuid& to_space);

// Whether AI may be used in |space|. An invalid id is no space: the
// profile's settings.
bool AiOnIn(const PrefService& prefs, const base::Uuid& space);
// As above, in |space|; all false while AI is off there.
bool SwitchOnIn(const PrefService& prefs,
                const base::Uuid& space,
                const char* pref);
bool GroupOnIn(const PrefService& prefs,
               const base::Uuid& space,
               const char* pref);
bool BrowserScopeOnIn(const PrefService& prefs, const base::Uuid& space);
FilesAccess FilesAccessIn(const PrefService& prefs, const base::Uuid& space);
// GroupOn() in the profile, or in any space with its own settings: what an
// MCP client may find a tool group on in.
bool GroupOnAnywhere(const PrefService& prefs, const char* pref);

// Called by compass::RegisterCompassProfilePrefs().
void RegisterProfilePrefs(PrefRegistrySimple* registry);

// Moves other providers' settings from the names they had before to
// ProviderPref()'s, and drops what that left in Anthropic's (see
// ProviderPref()). Called by compass::MigrateCompassProfilePrefs().
void MigrateProviderPrefs(PrefService* prefs);

}  // namespace compass::claude::prefs

#endif  // COMPASS_BROWSER_CLAUDE_CLAUDE_PREFS_H_
