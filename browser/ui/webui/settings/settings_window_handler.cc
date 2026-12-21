// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/settings/settings_window_handler.h"

#include <algorithm>
#include <iterator>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/lifetime/application_lifetime.h"
#include "chrome/browser/profile_resetter/profile_resetter.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/search_engines/keyword_editor_controller.h"
#include "chrome/browser/ui/zoom/chrome_zoom_level_prefs.h"
#include "chrome/common/pref_names.h"
#include "chrome/common/webui_url_constants.h"
#include "compass/browser/adblock/adblock_prefs.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/translate/translation_pack_installer.h"
#include "components/on_device_translation/public/language_pack.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/settings_window/settings_window.h"
#include "compass/browser/ui/webui/settings/settings_catalog.h"
#include "compass/browser/updates/update_hooks.h"
#include "compass/browser/window_sync/space_service.h"
#include "components/autofill/core/common/autofill_prefs.h"
#include "components/browsing_data/core/pref_names.h"
#include "components/content_settings/core/common/pref_names.h"
#include "components/language/core/browser/pref_names.h"
#include "components/live_caption/pref_names.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/performance_manager/public/user_tuning/prefs.h"
#include "components/prefs/pref_service.h"
#include "components/safe_browsing/core/common/safe_browsing_prefs.h"
#include "components/spellcheck/browser/pref_names.h"
#include "components/translate/core/browser/translate_pref_names.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"
#include "compass/components/compass_reports/analytics_prefs.h"

namespace compass {

namespace {

// Compass's accounts, the About pane's links (SOCIALS in
// resources/sidebar/settings_window/socials.ts): the only web pages the
// window opens.
constexpr std::string_view kSocialUrls[] = {
    "https://github.com/Compass-Browser/Compass",
    "https://www.instagram.com/compassbrowser/",
    "https://fosstodon.org/@compassbrowser",
    "https://www.reddit.com/r/compassbrowser/",
    "https://discord.gg/FGdqyTYhpP",
};

// A pref of the catalog the window's panes may use (not Claude's own).
const settings::CatalogPref* FindAllowed(std::string_view name) {
  const settings::CatalogPref* pref = settings::FindPref(name);
  return pref && !pref->ai_only ? pref : nullptr;
}

}  // namespace

SettingsWindowHandler::SettingsWindowHandler(
    Profile* profile,
    content::WebContents* web_contents,
    mojo::PendingRemote<sidebar::mojom::SettingsWindowPage> page,
    mojo::PendingReceiver<sidebar::mojom::SettingsWindowHandler> receiver)
    : profile_(profile),
      web_contents_(web_contents),
      page_(std::move(page)),
      receiver_(this, std::move(receiver)) {
  if (g_browser_process && g_browser_process->local_state()) {
    reports::CountSettingsOpen(*g_browser_process->local_state());
  }
  if (SpaceList* list = GetSpaceList()) {
    space_observation_.Observe(list);
  }
  if (adblock::AdBlockService* adblock = adblock::AdBlockService::Get()) {
    adblock_observation_.Observe(adblock);
  }
  profile_prefs_.Init(profile_->GetPrefs());
  local_prefs_.Init(g_browser_process->local_state());
#if BUILDFLAG(IS_MAC)
  local_prefs_.Add(
      prefs::kAppIcon,
      base::BindRepeating(
          [](SettingsWindowHandler* handler) {
            handler->page_->AppIconChanged(
                g_browser_process->local_state()->GetString(prefs::kAppIcon));
          },
          base::Unretained(this)));
#endif
  language_prefs_.Init(profile_->GetPrefs());
  // The languages' prefs, for General › Languages.
  for (const char* name : {::language::prefs::kAcceptLanguages,
                           ::translate::prefs::kBlockedLanguages}) {
    language_prefs_.Add(name, base::BindRepeating(
                                  [](SettingsWindowHandler* handler) {
                                    handler->page_->LanguagesChanged();
                                  },
                                  base::Unretained(this)));
  }
  // Page translation's consent and packs, for General › Languages: a pack's
  // path pref changes when it's installed or removed.
  translation_prefs_.Init(g_browser_process->local_state());
  auto translation_changed = base::BindRepeating(
      [](SettingsWindowHandler* handler) { handler->page_->LanguagesChanged(); },
      base::Unretained(this));
  translation_prefs_.Add(compass::translate::kModelDownloadsAllowed,
                         translation_changed);
  for (const auto& [key, config] :
       on_device_translation::kLanguagePackComponentConfigMap) {
    translation_prefs_.Add(on_device_translation::GetComponentPathPrefName(*config),
                           translation_changed);
  }
  if (HostContentSettingsMap* map =
          HostContentSettingsMapFactory::GetForProfile(profile_)) {
    content_settings_observation_.Observe(map);
  }
  if (TemplateURLService* service =
          TemplateURLServiceFactory::GetForProfile(profile_)) {
    template_url_observation_.Observe(service);
  }
  if (autofill::PersonalDataManager* data = GetPersonalDataManager()) {
    personal_data_observation_.Observe(data);
  }
  if (ProfileManager* manager = g_browser_process->profile_manager()) {
    profile_attributes_observation_.Observe(
        &manager->GetProfileAttributesStorage());
  }
  if (SpaceDirectory::IsListable(profile_->GetOriginalProfile())) {
    if (SpaceDirectory* directory = SpaceDirectory::Get()) {
      uses_directory_ = true;
      directory->AddObserver(this);
    }
  }
  if (SettingsWindow* window = SettingsWindow::FromWebContents(web_contents_)) {
    window->SetShowPathCallback(base::BindRepeating(
        &SettingsWindowHandler::ShowPath, weak_factory_.GetWeakPtr()));
  }
}

SettingsWindowHandler::~SettingsWindowHandler() {
  if (SpaceDirectory* directory = this->directory()) {
    directory->RemoveObserver(this);
  }
  if (folder_dialog_) {
    folder_dialog_->ListenerDestroyed();
  }
  if (SettingsWindow* window = SettingsWindow::FromWebContents(web_contents_)) {
    window->SetShowPathCallback({});
  }
}

SpaceList* SettingsWindowHandler::GetSpaceList() {
  // The spaces are the original profile's.
  Profile* profile = profile_ ? profile_->GetOriginalProfile() : nullptr;
  SpaceService* service = profile ? SpaceService::Get(profile) : nullptr;
  return service ? &service->space_list() : nullptr;
}

sidebar::mojom::SpaceColorPtr SettingsWindowHandler::GetAccentColor() {
  SpaceList* list = GetSpaceList();
  if (!list) {
    return nullptr;
  }
  const SpaceColor color = list->active_space().color();
  if (color.is_grey()) {
    return nullptr;
  }
  const SkColor tint = *color.tint();
  return sidebar::mojom::SpaceColor::New(SkColorGetR(tint), SkColorGetG(tint),
                                         SkColorGetB(tint));
}

double SettingsWindowHandler::GetAccentTranslucency() {
#if BUILDFLAG(IS_MAC)
  SpaceList* list = GetSpaceList();
  if (!list || profile_->IsOffTheRecord()) {
    return 0;
  }
  const ThemeService* theme_service =
      ThemeServiceFactory::GetForProfile(profile_);
  if (theme_service && theme_service->UsingExtensionTheme()) {
    return 0;
  }
  return list->active_space().translucency();
#else
  // Windows' backdrop needs the browser window's host (window_frame_win.cc).
  return 0;
#endif
}

void SettingsWindowHandler::GetAccent(GetAccentCallback callback) {
  const double translucency = GetAccentTranslucency();
  if (SettingsWindow* window = SettingsWindow::FromWebContents(web_contents_)) {
    window->SetTranslucent(translucency > 0);
  }
  std::move(callback).Run(GetAccentColor(), translucency);
}

void SettingsWindowHandler::SendAccent() {
  const double translucency = GetAccentTranslucency();
  if (SettingsWindow* window = SettingsWindow::FromWebContents(web_contents_)) {
    window->SetTranslucent(translucency > 0);
  }
  page_->SetAccent(GetAccentColor(), translucency);
}

void SettingsWindowHandler::PaneShown(const std::string& pane) {
  if (pane == shown_pane_ ||
      !std::ranges::contains(reports::kSettingsPanes, std::string_view(pane))) {
    return;
  }
  shown_pane_ = pane;
  if (g_browser_process && g_browser_process->local_state()) {
    reports::CountSettingsPane(*g_browser_process->local_state(), pane);
  }
}

void SettingsWindowHandler::CountChange() {
  if (!shown_pane_.empty() && g_browser_process &&
      g_browser_process->local_state()) {
    reports::CountSettingsChange(*g_browser_process->local_state(),
                                 shown_pane_);
  }
}

#if !BUILDFLAG(IS_MAC)
void SettingsWindowHandler::GetAppIcons(GetAppIconsCallback callback) {
  std::move(callback).Run({}, {});
}

void SettingsWindowHandler::SetAppIcon(const std::string& id,
                                       SetAppIconCallback callback) {
  std::move(callback).Run(false);
}
#endif

void SettingsWindowHandler::SetContentHeight(int32_t height) {
  if (SettingsWindow* window = SettingsWindow::FromWebContents(web_contents_)) {
    window->SetContentHeight(height);
  }
}

void SettingsWindowHandler::OpenUrl(const GURL& url) {
  // Only browser pages (the page links to the password manager and such),
  // and Compass's accounts.
  if (!url.SchemeIs(content::kChromeUIScheme) &&
      std::ranges::find(kSocialUrls, url.spec()) == std::end(kSocialUrls)) {
    return;
  }
  NavigateParams params(profile_.get(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  params.window_action = NavigateParams::WindowAction::kShowWindow;
  Navigate(&params);
}

void SettingsWindowHandler::Close() {
  if (SettingsWindow* window = SettingsWindow::FromWebContents(web_contents_)) {
    window->Close();
  }
}

void SettingsWindowHandler::OnSpaceAdded(SpaceModel& space) {
  // The directory tells of every profile's.
  if (!directory()) {
    SendProfilesAndSpaces();
  }
}

void SettingsWindowHandler::OnSpaceUpdated(const SpaceModel& space) {
  SpaceList* list = GetSpaceList();
  if (list && &list->active_space() == &space) {
    SendAccent();
  }
  if (!directory()) {
    SendProfilesAndSpaces();
  }
}

void SettingsWindowHandler::OnSpaceRemoved() {
  if (!directory()) {
    SendProfilesAndSpaces();
  }
}

void SettingsWindowHandler::OnSpaceMoved(const SpaceModel& space) {
  if (!directory()) {
    SendProfilesAndSpaces();
  }
}

void SettingsWindowHandler::OnActiveSpaceChanged() {
  SendAccent();
}

void SettingsWindowHandler::ShowPath(const std::string& path) {
  page_->ShowPath(path);
}

// Prefs -----------------------------------------------------------------------

PrefService* SettingsWindowHandler::PrefServiceFor(const std::string& name) {
  const settings::CatalogPref* allowed = FindAllowed(name);
  if (!allowed) {
    return nullptr;
  }
  return settings::ServiceFor(*allowed, profile_);
}

sidebar::mojom::SettingsPrefPtr SettingsWindowHandler::DescribePref(
    const std::string& name) {
  PrefService* service = PrefServiceFor(name);
  const PrefService::Preference* pref =
      service ? service->FindPreference(name) : nullptr;
  if (!pref) {
    return nullptr;
  }
  return sidebar::mojom::SettingsPref::New(
      name, base::WriteJson(*pref->GetValue()).value_or("null"),
      pref->IsManaged() || pref->IsExtensionControlled() ||
          !pref->IsUserModifiable());
}

void SettingsWindowHandler::GetPrefs(const std::vector<std::string>& names,
                                     GetPrefsCallback callback) {
  std::vector<sidebar::mojom::SettingsPrefPtr> result;
  for (const std::string& name : names) {
    sidebar::mojom::SettingsPrefPtr pref = DescribePref(name);
    if (!pref) {
      continue;
    }
    PrefChangeRegistrar& registrar =
        FindAllowed(name)->local_state ? local_prefs_ : profile_prefs_;
    if (!registrar.IsObserved(name)) {
      registrar.Add(name,
                    base::BindRepeating(&SettingsWindowHandler::OnPrefChanged,
                                        base::Unretained(this), name));
    }
    result.push_back(std::move(pref));
  }
  std::move(callback).Run(std::move(result));
}

void SettingsWindowHandler::SetPref(const std::string& name,
                                    const std::string& value_json,
                                    SetPrefCallback callback) {
  const settings::CatalogPref* allowed = FindAllowed(name);
  PrefService* service = PrefServiceFor(name);
  const PrefService::Preference* pref =
      service ? service->FindPreference(name) : nullptr;
  std::optional<base::Value> value =
      base::JSONReader::Read(value_json, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  if (!allowed || !pref || !value || value->type() != allowed->type ||
      !pref->IsUserModifiable() || settings::IsReadOnly(name) ||
      !settings::IsValidValue(name, *value)) {
    std::move(callback).Run(false);
    return;
  }
  settings::SetPref(*allowed, profile_, std::move(*value));
  CountChange();
  std::move(callback).Run(true);
}

void SettingsWindowHandler::OnPrefChanged(const std::string& name) {
  if (sidebar::mojom::SettingsPrefPtr pref = DescribePref(name)) {
    page_->PrefChanged(std::move(pref));
  }
}

void SettingsWindowHandler::GetDefaultZoom(GetDefaultZoomCallback callback) {
  // No zoom prefs off the record.
  if (profile_->IsOffTheRecord()) {
    std::move(callback).Run(1.0);
    return;
  }
  std::move(callback).Run(blink::ZoomLevelToZoomFactor(
      profile_->GetZoomLevelPrefs()->GetDefaultZoomLevelPref()));
}

void SettingsWindowHandler::SetDefaultZoom(double factor) {
  CountChange();
  if (profile_->IsOffTheRecord() || factor < 0.25 || factor > 5) {
    return;
  }
  profile_->GetZoomLevelPrefs()->SetDefaultZoomLevelPref(
      blink::ZoomFactorToZoomLevel(factor));
}

void SettingsWindowHandler::Relaunch() {
  chrome::AttemptRestart();
}

}  // namespace compass
