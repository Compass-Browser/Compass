// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/settings/compass_settings_ui.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "build/build_config.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/select_file_policy/chrome_select_file_policy.h"
#include "chrome/browser/ui/webui/theme_source.h"
#include "compass/browser/boosts/boost_share.h"
#include "compass/browser/boosts/boost_store.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "compass/browser/dev_mode/dev_mode.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/shortcuts/shortcut_settings.h"
#include "compass/browser/sidebar/link_rules.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/webui/localized_strings/localized_strings.h"
#include "compass/browser/ui/webui/settings/settings_sections.h"
#include "compass/browser/ui/webui/settings/settings_window_handler.h"
#include "compass/browser/window_sync/link_routing.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/grit/compass_sidebar_resources.h"
#include "compass/grit/compass_sidebar_resources_map.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/url_data_source.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/shell_dialogs/selected_file_info.h"
#include "ui/webui/webui_util.h"

#if BUILDFLAG(IS_MAC)
#include "compass/browser/ui/cocoa/shortcuts_mac.h"
#elif BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
#include "chrome/browser/ui/accelerator_table.h"  // nogncheck
#include "compass/browser/shortcuts/shortcuts_table.h"
#include "compass/browser/ui/views/frame/browser_view_accelerators.h"
#endif

namespace compass {

namespace {

ui::Accelerator ToAccelerator(const sidebar::mojom::ShortcutKeys& keys) {
  if (keys.key_code <= 0 || keys.key_code > 0xFF) {
    return ui::Accelerator();
  }
  int modifiers = 0;
  if (keys.shift) {
    modifiers |= ui::EF_SHIFT_DOWN;
  }
  if (keys.ctrl) {
    modifiers |= ui::EF_CONTROL_DOWN;
  }
  if (keys.alt) {
    modifiers |= ui::EF_ALT_DOWN;
  }
  if (keys.meta) {
    modifiers |= ui::EF_COMMAND_DOWN;
  }
  return ui::Accelerator(static_cast<ui::KeyboardCode>(keys.key_code),
                         modifiers);
}

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
// Names for the keys upstream's text leaves blank on Windows and Linux (it
// names only F1, F4, F6 and F11 among the function keys, and maps the rest
// through the keyboard layout, which has no character for them) or writes
// like main keyboard keys (the numpad's).
std::u16string KeyName(ui::KeyboardCode key) {
  if (key >= ui::VKEY_F1 && key <= ui::VKEY_F24) {
    return u"F" + base::NumberToString16(key - ui::VKEY_F1 + 1);
  }
  if (key >= ui::VKEY_NUMPAD0 && key <= ui::VKEY_NUMPAD9) {
    return u"Num " + base::NumberToString16(key - ui::VKEY_NUMPAD0);
  }
  switch (key) {
    case ui::VKEY_ADD:
      return u"Num +";
    case ui::VKEY_SUBTRACT:
      return u"Num -";
    case ui::VKEY_MULTIPLY:
      return u"Num *";
    case ui::VKEY_DIVIDE:
      return u"Num /";
    case ui::VKEY_DECIMAL:
      return u"Num .";
    case ui::VKEY_BROWSER_BACK:
      return u"Browser Back";
    case ui::VKEY_BROWSER_FORWARD:
      return u"Browser Forward";
    case ui::VKEY_BROWSER_REFRESH:
      return u"Browser Refresh";
    case ui::VKEY_BROWSER_STOP:
      return u"Browser Stop";
    case ui::VKEY_BROWSER_SEARCH:
      return u"Browser Search";
    case ui::VKEY_BROWSER_FAVORITES:
      return u"Browser Favorites";
    case ui::VKEY_BROWSER_HOME:
      return u"Browser Home";
    default:
      return std::u16string();
  }
}
#endif

std::string ToText(const ui::Accelerator& accelerator) {
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
  const std::u16string name = KeyName(accelerator.key_code());
  if (!name.empty()) {
    // Upstream's modifiers, before a key that has a name of its own.
    std::vector<std::u16string> parts =
        ui::Accelerator(ui::VKEY_A, accelerator.modifiers())
            .GetShortcutVectorRepresentation();
    parts.back() = name;
    return base::UTF16ToUTF8(base::JoinString(parts, u"+"));
  }
#endif
  return base::UTF16ToUTF8(accelerator.GetShortcutText());
}

std::vector<std::string> ToTexts(
    const std::vector<ui::Accelerator>& accelerators) {
  std::vector<std::string> texts;
  for (const ui::Accelerator& accelerator : accelerators) {
    texts.push_back(ToText(accelerator));
  }
  return texts;
}

const ListedShortcut* FindListed(const std::vector<ListedShortcut>& listed,
                                 std::string_view id) {
  auto it = std::ranges::find(listed, id, &ListedShortcut::id);
  return it == listed.end() ? nullptr : &*it;
}

// What giving |id| |accelerator| would do: why it can't (error), or which
// listed shortcut has it now (conflict).
struct Check {
  std::string error;
  raw_ptr<const ListedShortcut> conflict = nullptr;
};

Check CheckKeys(const std::vector<ListedShortcut>& listed,
                std::string_view id,
                const ui::Accelerator& accelerator) {
  Check check;
  if (!FindListed(listed, id)) {
    check.error = l10n_util::GetStringUTF8(IDS_COMPASS_SHORTCUTS_ERROR_NO_SUCH);
    return check;
  }
  if (!IsValidShortcut(accelerator)) {
#if BUILDFLAG(IS_MAC)
    // Command, Control or Option.
    check.error =
        l10n_util::GetStringUTF8(IDS_COMPASS_SHORTCUTS_ERROR_MODIFIERS_MAC);
#else
    check.error =
        l10n_util::GetStringUTF8(IDS_COMPASS_SHORTCUTS_ERROR_MODIFIERS);
#endif
    return check;
  }
#if BUILDFLAG(IS_WIN)
  // Click-through is a global hot key, and those can't take the Windows key
  // here (PipWindows::UpdateListening()).
  if (id == kPipClickThroughShortcutId && accelerator.IsCmdDown()) {
    check.error =
        l10n_util::GetStringUTF8(IDS_COMPASS_SHORTCUTS_ERROR_WINDOWS_KEY);
    return check;
  }
#endif
  for (const ListedShortcut& shortcut : listed) {
    if (shortcut.id != id &&
        std::ranges::contains(shortcut.keys, accelerator)) {
      check.conflict = &shortcut;
      return check;
    }
  }
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
  if (std::optional<std::u16string> built_in =
          FindBuiltInShortcut(accelerator)) {
    check.error = l10n_util::GetStringFUTF8(IDS_COMPASS_SHORTCUTS_ERROR_IN_USE,
                                            *built_in);
  }
#endif
  return check;
}

// The id of a shortcut's group, which the settings window shows as a page
// of its own (Shortcuts › Tabs, docs/design/settings-window.md).
std::string CategoryOf(int section_id) {
  switch (section_id) {
    case IDS_COMPASS_SHORTCUTS_SECTION_TABS:
      return "tabs";
    case IDS_COMPASS_SHORTCUTS_SECTION_PAGES:
      return "pages";
    case IDS_COMPASS_SHORTCUTS_SECTION_WINDOWS:
      return "windows";
    case IDS_COMPASS_SHORTCUTS_SECTION_BROWSER:
      return "browser";
    case IDS_COMPASS_SHORTCUTS_SECTION_DEVELOPER:
      return "developer";
    case IDS_COMPASS_SHORTCUTS_SECTION_SPACES:
      return "spaces";
    default:
      return "compass";
  }
}

}  // namespace

ListedShortcut::ListedShortcut() = default;
ListedShortcut::ListedShortcut(const ListedShortcut&) = default;
ListedShortcut& ListedShortcut::operator=(const ListedShortcut&) = default;
ListedShortcut::~ListedShortcut() = default;

std::vector<ListedShortcut> ListShortcuts() {
  ShortcutSettings& settings = ShortcutSettings::Get();
  std::vector<ListedShortcut> listed;
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
  // The table's first load keeps the defaults (AdjustAcceleratorList()).
  GetAcceleratorList();
#endif
  for (const CustomizableCommand& command : GetCustomizableCommands()) {
    ListedShortcut& shortcut = listed.emplace_back();
    shortcut.id = command.id;
    shortcut.section = l10n_util::GetStringUTF8(command.section_id);
    shortcut.category = CategoryOf(command.section_id);
    shortcut.label = l10n_util::GetStringUTF8(command.label_id);
    shortcut.keys = GetAccelerators(command.command);
    shortcut.default_keys = GetDefaultAccelerators(command.command);
    shortcut.customized = settings.IsCustomized(command.id);
  }
#endif
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
  {
    ListedShortcut& shortcut = listed.emplace_back();
    shortcut.id = kPipClickThroughShortcutId;
    shortcut.section =
        l10n_util::GetStringUTF8(IDS_COMPASS_SHORTCUTS_SECTION_COMPASS);
    shortcut.category = CategoryOf(IDS_COMPASS_SHORTCUTS_SECTION_COMPASS);
    shortcut.label =
        l10n_util::GetStringUTF8(IDS_COMPASS_SHORTCUTS_PIP_CLICK_THROUGH);
    shortcut.keys = GetPipClickThroughAccelerators();
    shortcut.default_keys = {GetDefaultPipClickThroughAccelerator()};
    shortcut.customized = settings.IsCustomized(shortcut.id);
  }
#endif
  for (int n = 0; n < kSpaceShortcutCount; ++n) {
    ListedShortcut& shortcut = listed.emplace_back();
    shortcut.id = SpaceShortcutId(n);
    shortcut.section =
        l10n_util::GetStringUTF8(IDS_COMPASS_SHORTCUTS_SECTION_SPACES);
    shortcut.category = CategoryOf(IDS_COMPASS_SHORTCUTS_SECTION_SPACES);
    shortcut.label = l10n_util::GetStringFUTF8(
        IDS_COMPASS_SHORTCUTS_SWITCH_TO_SPACE, base::NumberToString16(n + 1));
    shortcut.keys = GetSpaceAccelerators(n);
    shortcut.default_keys = {GetDefaultSpaceAccelerator(n)};
    shortcut.customized = settings.IsCustomized(shortcut.id);
  }
  return listed;
}

CompassSettingsUIConfig::CompassSettingsUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kSettingsHost) {}

CompassSettingsUI::CompassSettingsUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui),
      sections_(SettingsSections::CreateHandlers(web_ui)) {
  Profile* profile = Profile::FromWebUI(web_ui);
  content::WebUIDataSource* source =
      content::WebUIDataSource::CreateAndAdd(profile, kSettingsHost);
  // Shares the sidebar's resource pak. Every path that isn't a file
  // (/boosts, /sync?...) is the settings window's page, which shows the pane
  // it names.
  webui::SetupWebUIDataSource(source, kCompassSidebarResources,
                              IDR_COMPASS_SIDEBAR_SETTINGS_WINDOW_HTML);
  AddSidebarPakLocalizedStrings(source);
  // General's "Play protected video with WebKit" (macOS,
  // docs/design/webkit-player.md) or "with PlayReady" (Windows,
  // docs/design/present-as-edge.md).
  source->AddBoolean("webkitPlayerAvailable",
                     compass::webkit::IsProtectedVideoSitesAvailable());

  content::URLDataSource::Add(profile, std::make_unique<ThemeSource>(profile));
}

CompassSettingsUI::~CompassSettingsUI() = default;

void CompassSettingsUI::BindInterface(
    mojo::PendingReceiver<sidebar::mojom::SettingsWindowHandlerFactory>
        receiver) {
  window_factory_receiver_.reset();
  window_factory_receiver_.Bind(std::move(receiver));
}

void CompassSettingsUI::CreateHandler(
    mojo::PendingRemote<sidebar::mojom::SettingsWindowPage> page,
    mojo::PendingReceiver<sidebar::mojom::SettingsWindowHandler> handler) {
  window_handler_.reset();
  window_handler_ = std::make_unique<SettingsWindowHandler>(
      Profile::FromWebUI(web_ui()), web_ui()->GetWebContents(), std::move(page),
      std::move(handler));
}

void CompassSettingsUI::BindInterface(
    mojo::PendingReceiver<sidebar::mojom::SettingsHandler> receiver) {
  sections_->Bind(std::move(receiver));
}

void CompassSettingsUI::BindInterface(
    mojo::PendingReceiver<sidebar::mojom::ArcImportHandler> receiver) {
  sections_->Bind(std::move(receiver));
}

void CompassSettingsUI::BindInterface(
    mojo::PendingReceiver<sync::mojom::PageHandlerFactory> receiver) {
  sections_->Bind(std::move(receiver));
}

void CompassSettingsUI::BindInterface(
    mojo::PendingReceiver<claude::mojom::SettingsHandler> receiver) {
  sections_->Bind(std::move(receiver));
}

ShortcutsPageHandler::ShortcutsPageHandler(
    Profile* profile,
    content::WebContents* web_contents,
    mojo::PendingReceiver<sidebar::mojom::SettingsHandler> receiver)
    : profile_(profile),
      web_contents_(web_contents),
      receiver_(this, std::move(receiver)) {
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
  // The windows follow what changes here.
  BrowserViewAccelerators::Watch();
#endif
}

ShortcutsPageHandler::~ShortcutsPageHandler() {
  // The page went away while recording.
  SetRecording(false);
  if (file_dialog_) {
    file_dialog_->ListenerDestroyed();
  }
}

void ShortcutsPageHandler::GetShortcuts(GetShortcutsCallback callback) {
  std::vector<sidebar::mojom::ShortcutPtr> result;
  for (const ListedShortcut& listed : ListShortcuts()) {
    auto shortcut = sidebar::mojom::Shortcut::New();
    shortcut->id = listed.id;
    shortcut->section = listed.section;
    shortcut->category = listed.category;
    shortcut->label = listed.label;
    shortcut->keys = ToTexts(listed.keys);
    shortcut->default_keys = ToTexts(listed.default_keys);
    shortcut->customized = listed.customized;
    result.push_back(std::move(shortcut));
  }
  std::move(callback).Run(std::move(result));
}

void ShortcutsPageHandler::SetRecording(bool recording) {
  if (recording_ == recording) {
    return;
  }
  recording_ = recording;
  ShortcutSettings::Get().SetRecording(recording);
}

void ShortcutsPageHandler::CheckShortcut(const std::string& id,
                                         sidebar::mojom::ShortcutKeysPtr keys,
                                         CheckShortcutCallback callback) {
  const ui::Accelerator accelerator = ToAccelerator(*keys);
  const std::vector<ListedShortcut> listed = ListShortcuts();
  const Check check = CheckKeys(listed, id, accelerator);
  auto result = sidebar::mojom::ShortcutCheck::New();
  result->text = accelerator.key_code() == ui::VKEY_UNKNOWN
                     ? std::string()
                     : ToText(accelerator);
  result->error = check.error;
  if (check.conflict) {
    result->conflict_id = check.conflict->id;
    result->conflict_label = check.conflict->label;
  }
  std::move(callback).Run(std::move(result));
}

void ShortcutsPageHandler::SetShortcut(const std::string& id,
                                       sidebar::mojom::ShortcutKeysPtr keys,
                                       SetShortcutCallback callback) {
  const ui::Accelerator accelerator = ToAccelerator(*keys);
  const std::vector<ListedShortcut> listed = ListShortcuts();
  const Check check = CheckKeys(listed, id, accelerator);
  if (!check.error.empty()) {
    std::move(callback).Run();
    return;
  }
  ShortcutSettings& settings = ShortcutSettings::Get();
  if (check.conflict) {
    // It keeps its next keys, if it has others (next tab has several).
    std::vector<ui::Accelerator> rest = check.conflict->keys;
    std::erase(rest, accelerator);
    settings.SetCustom(check.conflict->id,
                       rest.empty() ? ui::Accelerator() : rest.front());
  }
  const ListedShortcut* shortcut = FindListed(listed, id);
  if (shortcut->default_keys == std::vector<ui::Accelerator>{accelerator}) {
    // Its own default: not a change.
    settings.SetCustom(id, std::nullopt);
  } else {
    settings.SetCustom(id, accelerator);
  }
  std::move(callback).Run();
}

void ShortcutsPageHandler::RemoveShortcut(const std::string& id,
                                          RemoveShortcutCallback callback) {
  const std::vector<ListedShortcut> listed = ListShortcuts();
  if (const ListedShortcut* shortcut = FindListed(listed, id)) {
    ShortcutSettings::Get().SetCustom(
        id, shortcut->default_keys.empty()
                ? std::nullopt
                : std::optional<ui::Accelerator>(ui::Accelerator()));
  }
  std::move(callback).Run();
}

void ShortcutsPageHandler::ResetShortcut(const std::string& id,
                                         ResetShortcutCallback callback) {
  const std::vector<ListedShortcut> listed = ListShortcuts();
  const ListedShortcut* shortcut = FindListed(listed, id);
  if (shortcut) {
    // Its defaults come back: other shortcuts given them since lose them.
    for (const ui::Accelerator& accelerator : shortcut->default_keys) {
      for (const ListedShortcut& other : listed) {
        if (other.id != id && other.customized &&
            std::ranges::contains(other.keys, accelerator)) {
          RemoveShortcut(other.id, base::DoNothing());
        }
      }
    }
    ShortcutSettings::Get().SetCustom(id, std::nullopt);
  }
  std::move(callback).Run();
}

void ShortcutsPageHandler::GetCtrlTabRecent(GetCtrlTabRecentCallback callback) {
  std::move(callback).Run(
      profile_->GetPrefs()->GetBoolean(prefs::kCtrlTabRecent));
}

void ShortcutsPageHandler::SetCtrlTabRecent(bool enabled,
                                            SetCtrlTabRecentCallback callback) {
  profile_->GetPrefs()->SetBoolean(prefs::kCtrlTabRecent, enabled);
  std::move(callback).Run();
}

void ShortcutsPageHandler::GetBrowserShortcutsFirst(
    GetBrowserShortcutsFirstCallback callback) {
  std::move(callback).Run(
      profile_->GetPrefs()->GetBoolean(prefs::kBrowserShortcutsFirst));
}

void ShortcutsPageHandler::SetBrowserShortcutsFirst(
    bool enabled,
    SetBrowserShortcutsFirstCallback callback) {
  profile_->GetPrefs()->SetBoolean(prefs::kBrowserShortcutsFirst, enabled);
  std::move(callback).Run();
}

void ShortcutsPageHandler::ResetAllShortcuts(
    ResetAllShortcutsCallback callback) {
  ShortcutSettings::Get().ResetAll();
  std::move(callback).Run();
}

WEB_UI_CONTROLLER_TYPE_IMPL(CompassSettingsUI)

namespace {

// Null for grey, as the sidebar page has it.
sidebar::mojom::SpaceColorPtr LinkRuleSpaceColor(SpaceColor color) {
  if (color.is_grey()) {
    return nullptr;
  }
  const SkColor tint = *color.tint();
  return sidebar::mojom::SpaceColor::New(SkColorGetR(tint), SkColorGetG(tint),
                                         SkColorGetB(tint));
}

// Null for none.
sidebar::mojom::SpaceIconPtr LinkRuleSpaceIcon(const SpaceIcon& icon) {
  switch (icon.kind()) {
    case SpaceIcon::Kind::kNone:
      return nullptr;
    case SpaceIcon::Kind::kEmoji:
      return sidebar::mojom::SpaceIcon::NewEmoji(icon.value());
    case SpaceIcon::Kind::kSymbol:
      return sidebar::mojom::SpaceIcon::NewSymbol(icon.value());
  }
  return nullptr;
}

}  // namespace

void ShortcutsPageHandler::GetLinkRules(GetLinkRulesCallback callback) {
  Profile* profile = profile_->GetOriginalProfile();
  std::vector<sidebar::mojom::LinkRulePtr> rules;
  std::vector<ProfileLinkRule> all = compass::GetLinkRules(profile);
  std::ranges::stable_sort(all, {}, [](const ProfileLinkRule& rule) {
    return rule.rule.domain;
  });
  for (const ProfileLinkRule& rule : all) {
    rules.push_back(sidebar::mojom::LinkRule::New(
        rule.rule.domain, rule.rule.space_id.AsLowercaseString(),
        !rule.space.space));
  }
  std::vector<sidebar::mojom::LinkRuleSpacePtr> spaces;
  const std::vector<LinkRuleSpace> targets = GetLinkRuleSpaces(profile);
  const bool several_profiles =
      !targets.empty() &&
      targets.front().entry.profile != targets.back().entry.profile;
  for (const LinkRuleSpace& target : targets) {
    const SpaceModel& space = *target.entry.space;
    spaces.push_back(sidebar::mojom::LinkRuleSpace::New(
        space.id().AsLowercaseString(),
        space.name().empty()
            ? l10n_util::GetStringFUTF8(
                  IDS_COMPASS_SPACE_NUMBERED_NAME,
                  base::NumberToString16(target.index + 1))
            : base::UTF16ToUTF8(space.name()),
        LinkRuleSpaceColor(space.color()), LinkRuleSpaceIcon(space.icon()),
        target.entry.profile->GetBaseName().AsUTF8Unsafe(),
        several_profiles ? base::UTF16ToUTF8(SpaceDirectory::GetProfileName(
                               target.entry.profile))
                         : std::string()));
  }
  std::move(callback).Run(std::move(rules), std::move(spaces));
}

void ShortcutsPageHandler::SetLinkRule(const std::string& domain,
                                       const std::string& space_id,
                                       sidebar::mojom::LinkRulePtr replacing,
                                       SetLinkRuleCallback callback) {
  Profile* profile = profile_->GetOriginalProfile();
  const std::optional<std::string> normalized = NormalizeLinkRuleDomain(domain);
  const base::Uuid id = base::Uuid::ParseLowercase(space_id);
  const std::vector<LinkRuleSpace> spaces = GetLinkRuleSpaces(profile);
  const auto space =
      std::ranges::find_if(spaces, [&](const LinkRuleSpace& target) {
        return target.entry.space->id() == id;
      });
  if (!normalized || space == spaces.end()) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  if (replacing) {
    compass::RemoveLinkRule(profile, replacing->domain,
                            base::Uuid::ParseLowercase(replacing->space_id));
  }
  compass::SetLinkRule(profile, *normalized, space->entry);
  std::move(callback).Run(*normalized);
}

void ShortcutsPageHandler::RemoveLinkRule(const std::string& domain,
                                          const std::string& space_id,
                                          RemoveLinkRuleCallback callback) {
  compass::RemoveLinkRule(profile_->GetOriginalProfile(), domain,
                          base::Uuid::ParseLowercase(space_id));
  std::move(callback).Run();
}

// Development mode ------------------------------------------------------------

void ShortcutsPageHandler::GetDevModeHosts(GetDevModeHostsCallback callback) {
  std::move(callback).Run(dev_mode::Hosts(profile_->GetPrefs()));
}

void ShortcutsPageHandler::AddDevModeHost(const std::string& host,
                                          AddDevModeHostCallback callback) {
  std::move(callback).Run(dev_mode::AddHost(profile_->GetPrefs(), host));
}

void ShortcutsPageHandler::RemoveDevModeHost(
    const std::string& host,
    RemoveDevModeHostCallback callback) {
  dev_mode::RemoveHost(profile_->GetPrefs(), host);
  std::move(callback).Run();
}

// Boosts ----------------------------------------------------------------------

namespace {

sidebar::mojom::BoostPtr ToMojo(const boosts::Boost& boost) {
  return sidebar::mojom::Boost::New(boost.id, boost.name, boost.match,
                                    boost.css, boost.js, boost.js_world,
                                    boost.enabled, boost.author);
}

}  // namespace

boosts::BoostStore* ShortcutsPageHandler::GetBoostStore() {
  // Not off the record: the Boosts are the original profile's.
  Profile* profile = profile_ ? profile_->GetOriginalProfile() : nullptr;
  boosts::BoostStore* store =
      profile ? boosts::BoostStore::Get(profile) : nullptr;
  return store && store->loaded() ? store : nullptr;
}

void ShortcutsPageHandler::GetBoosts(GetBoostsCallback callback) {
  std::vector<sidebar::mojom::BoostPtr> result;
  if (boosts::BoostStore* store = GetBoostStore()) {
    for (const boosts::Boost& boost : store->boosts()) {
      result.push_back(ToMojo(boost));
    }
  }
  std::move(callback).Run(
      std::move(result),
      profile_->GetOriginalProfile()->GetPrefs()->GetBoolean(
          prefs::kBoostsInIncognito));
}

void ShortcutsPageHandler::SetBoostsInIncognito(
    bool enabled,
    SetBoostsInIncognitoCallback callback) {
  profile_->GetOriginalProfile()->GetPrefs()->SetBoolean(
      prefs::kBoostsInIncognito, enabled);
  std::move(callback).Run();
}

void ShortcutsPageHandler::SaveBoost(sidebar::mojom::BoostPtr boost,
                                     SaveBoostCallback callback) {
  boosts::BoostStore* store = GetBoostStore();
  if (!store) {
    std::move(callback).Run(
        nullptr, l10n_util::GetStringUTF8(IDS_COMPASS_BOOSTS_UNAVAILABLE));
    return;
  }
  boosts::Boost edited;
  if (!boost->id.empty()) {
    const boosts::Boost* existing = store->Find(boost->id);
    if (!existing) {
      std::move(callback).Run(
          nullptr, l10n_util::GetStringUTF8(IDS_COMPASS_BOOSTS_DELETED));
      return;
    }
    edited = *existing;
  }
  edited.name = boost->name;
  edited.match = boost->match;
  edited.css = boost->css;
  edited.js = boost->js;
  edited.js_world = boost->js_world;
  edited.enabled = boost->enabled;
  // The user's, unless Claude made it (Save() keeps the author).
  base::expected<boosts::Boost, std::string> saved =
      store->Save(std::move(edited));
  if (!saved.has_value()) {
    std::move(callback).Run(nullptr, saved.error());
    return;
  }
  std::move(callback).Run(ToMojo(*saved), std::string());
}

void ShortcutsPageHandler::SetBoostEnabled(const std::string& id,
                                           bool enabled,
                                           SetBoostEnabledCallback callback) {
  if (boosts::BoostStore* store = GetBoostStore()) {
    store->SetEnabled(id, enabled);
  }
  std::move(callback).Run();
}

void ShortcutsPageHandler::DeleteBoost(const std::string& id,
                                       DeleteBoostCallback callback) {
  if (boosts::BoostStore* store = GetBoostStore()) {
    store->Remove(id);
  }
  std::move(callback).Run();
}

// Sharing Boosts (docs/design/boosts.md, "Sharing") ---------------------------

namespace {

std::string ReadBoostFile(const base::FilePath& path) {
  // One byte over the limit is enough to refuse it as too big.
  std::string contents;
  base::ReadFileToStringWithMaxSize(path, &contents,
                                    boosts::kMaxSharedBoostBytes + 1);
  return contents;
}

bool WriteBoostFile(const base::FilePath& path, const std::string& json) {
  return base::WriteFile(path, json);
}

}  // namespace

std::string ShortcutsPageHandler::ShareLinkFor(const std::string& id) {
  boosts::BoostStore* store = GetBoostStore();
  const boosts::Boost* boost = store ? store->Find(id) : nullptr;
  if (!boost) {
    return std::string();
  }
  std::string link = boosts::ShareLink(*boost);
  return link.size() > boosts::kMaxShareLinkBytes ? std::string() : link;
}

void ShortcutsPageHandler::GetBoostShareLink(
    const std::string& id,
    GetBoostShareLinkCallback callback) {
  std::move(callback).Run(ShareLinkFor(id));
}

void ShortcutsPageHandler::CopyBoostShareLink(
    const std::string& id,
    CopyBoostShareLinkCallback callback) {
  const std::string link = ShareLinkFor(id);
  if (!link.empty()) {
    ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
        .WriteText(base::UTF8ToUTF16(link));
  }
  std::move(callback).Run(!link.empty());
}

void ShortcutsPageHandler::SaveBoostFile(const std::string& id,
                                         SaveBoostFileCallback callback) {
  boosts::BoostStore* store = GetBoostStore();
  const boosts::Boost* boost = store ? store->Find(id) : nullptr;
  if (!boost || file_dialog_ || !web_contents_) {
    // One dialog at a time; none without the page's window.
    std::move(callback).Run(false);
    return;
  }
  file_json_ = boosts::ToSharedJson(*boost, /*pretty=*/true);
  save_callback_ = std::move(callback);
  ui::SelectFileDialog::FileTypeInfo types;
  types.extensions = {{FILE_PATH_LITERAL("compassboost")}};
  types.extension_description_overrides = {
      l10n_util::GetStringUTF16(IDS_COMPASS_BOOSTS_FILE_TYPE)};
  file_dialog_ = ui::SelectFileDialog::Create(
      this, std::make_unique<ChromeSelectFilePolicy>(web_contents_.get()));
  file_dialog_->SelectFile(
      ui::SelectFileDialog::SELECT_SAVEAS_FILE,
      l10n_util::GetStringUTF16(IDS_COMPASS_BOOSTS_SAVE_DIALOG_TITLE),
      DownloadPrefs::FromBrowserContext(profile_)->DownloadPath().Append(
          base::FilePath::FromUTF8Unsafe(boosts::ShareFileName(*boost))),
      &types, /*file_type_index=*/1, FILE_PATH_LITERAL("compassboost"),
      web_contents_->GetTopLevelNativeWindow());
}

void ShortcutsPageHandler::ChooseBoostFile(ChooseBoostFileCallback callback) {
  if (file_dialog_ || !web_contents_) {
    std::move(callback).Run(std::string(), std::string());
    return;
  }
  choose_callback_ = std::move(callback);
  ui::SelectFileDialog::FileTypeInfo types;
  types.extensions = {{FILE_PATH_LITERAL("compassboost")}};
  types.extension_description_overrides = {
      l10n_util::GetStringUTF16(IDS_COMPASS_BOOSTS_FILE_TYPE)};
  types.include_all_files = true;
  file_dialog_ = ui::SelectFileDialog::Create(
      this, std::make_unique<ChromeSelectFilePolicy>(web_contents_.get()));
  file_dialog_->SelectFile(
      ui::SelectFileDialog::SELECT_OPEN_FILE,
      l10n_util::GetStringUTF16(IDS_COMPASS_BOOSTS_IMPORT_DIALOG_TITLE),
      DownloadPrefs::FromBrowserContext(profile_)->DownloadPath(), &types,
      /*file_type_index=*/1, base::FilePath::StringType(),
      web_contents_->GetTopLevelNativeWindow());
}

void ShortcutsPageHandler::FileSelected(const ui::SelectedFileInfo& file,
                                        int index) {
  file_dialog_.reset();
  if (save_callback_) {
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(&WriteBoostFile, file.path(), std::move(file_json_)),
        std::move(save_callback_));
    file_json_.clear();
    return;
  }
  if (choose_callback_) {
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(&ReadBoostFile, file.path()),
        base::BindOnce(&ShortcutsPageHandler::OnBoostFileRead,
                       weak_factory_.GetWeakPtr()));
  }
}

void ShortcutsPageHandler::FileSelectionCanceled() {
  file_dialog_.reset();
  file_json_.clear();
  if (save_callback_) {
    std::move(save_callback_).Run(false);
  }
  if (choose_callback_) {
    std::move(choose_callback_).Run(std::string(), std::string());
  }
}

void ShortcutsPageHandler::OnBoostFileRead(std::string contents) {
  if (!choose_callback_) {
    return;
  }
  base::expected<boosts::Boost, boosts::ShareError> boost =
      boosts::ParseSharedJson(contents);
  if (!boost.has_value()) {
    std::move(choose_callback_).Run(std::string(), boost.error().message);
    return;
  }
  // The same preview as a link's.
  std::move(choose_callback_)
      .Run(boosts::EncodeShareFragment(*boost), std::string());
}

void ShortcutsPageHandler::PreviewSharedBoost(
    const std::string& payload,
    PreviewSharedBoostCallback callback) {
  boosts::BoostStore* store = GetBoostStore();
  if (!store) {
    std::move(callback).Run(
        nullptr, l10n_util::GetStringUTF8(IDS_COMPASS_BOOSTS_UNAVAILABLE));
    return;
  }
  base::expected<boosts::Boost, boosts::ShareError> boost =
      boosts::DecodeShareFragment(payload);
  if (!boost.has_value()) {
    std::move(callback).Run(nullptr, boost.error().message);
    return;
  }
  if (store->boosts().size() >= boosts::kMaxBoosts) {
    std::move(callback).Run(nullptr, l10n_util::GetPluralStringFUTF8(
                                         IDS_COMPASS_BOOSTS_TOO_MANY,
                                         static_cast<int>(boosts::kMaxBoosts)));
    return;
  }
  std::move(callback).Run(ToMojo(*boost), std::string());
}

void ShortcutsPageHandler::AddSharedBoost(const std::string& payload,
                                          AddSharedBoostCallback callback) {
  boosts::BoostStore* store = GetBoostStore();
  if (!store) {
    std::move(callback).Run(
        nullptr, l10n_util::GetStringUTF8(IDS_COMPASS_BOOSTS_UNAVAILABLE));
    return;
  }
  base::expected<boosts::Boost, boosts::ShareError> boost =
      boosts::DecodeShareFragment(payload);
  if (!boost.has_value()) {
    std::move(callback).Run(nullptr, boost.error().message);
    return;
  }
  // No id: always a new Boost, never one that's there.
  boost->id.clear();
  boost->enabled = true;
  boost->author = boosts::kAuthorShared;
  base::expected<boosts::Boost, std::string> saved =
      store->Save(std::move(*boost));
  if (!saved.has_value()) {
    std::move(callback).Run(nullptr, saved.error());
    return;
  }
  std::move(callback).Run(ToMojo(*saved), std::string());
}

}  // namespace compass
