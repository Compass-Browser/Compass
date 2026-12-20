// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/welcome/welcome_ui.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profiles_state.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/common/pref_names.h"
#include "compass/browser/adblock/adblock_prefs.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/reports/reports_service.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/arc_import/arc_importer.h"
#include "compass/browser/ui/webui/localized_strings/localized_strings.h"
#include "compass/browser/ui/webui/settings/settings_sections.h"
#include "compass/browser/ui/webui/sidebar/space_mojo.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "compass/components/compass_reports/report_format.h"
#include "compass/grit/compass_sidebar_resources.h"
#include "compass/grit/compass_sidebar_resources_map.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/webui/webui_util.h"

namespace compass {
namespace {

bool DefaultBrowserDisabledByPolicy() {
  const PrefService::Preference* pref =
      g_browser_process->local_state()->FindPreference(
          ::prefs::kDefaultBrowserSettingEnabled);
  return pref && pref->IsManaged() && !pref->GetValue()->GetBool();
}

}  // namespace

GURL WelcomeUrl() {
  return GURL(
      base::StrCat({content::kChromeUIScheme, "://", kWelcomeHost, "/"}));
}

GURL WelcomeAnalyticsUrl() {
  return GURL(base::StrCat(
      {content::kChromeUIScheme, "://", kWelcomeHost, "/?analytics"}));
}

WelcomeUIConfig::WelcomeUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kWelcomeHost) {}

WelcomeUI::WelcomeUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui) {
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      Profile::FromWebUI(web_ui), kWelcomeHost);
  // Shares the sidebar's resource pak; only the default page differs.
  webui::SetupWebUIDataSource(source, kCompassSidebarResources,
                              IDR_COMPASS_SIDEBAR_WELCOME_HTML);
  AddSidebarPakLocalizedStrings(source);
  // The website's typefaces, from the pak (fonts/), as on What's new.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FontSrc, "font-src 'self';");
}

WelcomeUI::~WelcomeUI() = default;

void WelcomeUI::BindInterface(
    mojo::PendingReceiver<welcome::mojom::PageHandler> receiver) {
  receiver_.reset();
  receiver_.Bind(std::move(receiver));
}

void WelcomeUI::GetState(GetStateCallback callback) {
  // The default browser, then what there is to import; both off this
  // thread.
  base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
      ->StartCheckIsDefault(base::BindOnce(
          &WelcomeUI::OnDefaultBrowserState, weak_factory_.GetWeakPtr(),
          base::BindOnce(
              [](base::WeakPtr<WelcomeUI> ui, GetStateCallback callback,
                 sidebar::mojom::DefaultBrowserStatePtr default_browser) {
                if (!ui) {
                  return;
                }
                arc::HasImportSources(base::BindOnce(
                    [](base::WeakPtr<WelcomeUI> ui, GetStateCallback callback,
                       sidebar::mojom::DefaultBrowserStatePtr default_browser,
                       bool has_import_sources) {
                      if (!ui) {
                        return;
                      }
                      auto state = welcome::mojom::State::New();
                      state->user_name =
                          g_browser_process->local_state()->GetString(
                              prefs::kUserName);
                      state->has_import_sources = has_import_sources;
                      state->default_browser = std::move(default_browser);
                      if (SpaceModel* space = ui->WindowSpace()) {
                        state->space_id = space->id().AsLowercaseString();
                        state->space_name = base::UTF16ToUTF8(space->name());
                        state->space_color = ToMojoColor(space->color());
                        state->space_icon = ToMojoIcon(space->icon());
                      }
                      state->ad_block_enabled =
                          g_browser_process->local_state()->GetBoolean(
                              adblock::prefs::kEnabled);
                      state->analytics_enabled =
                          g_browser_process->local_state()->GetBoolean(
                              reports::prefs::kAnalyticsEnabled);
                      state->analytics_only =
                          ui->web_ui()
                              ->GetWebContents()
                              ->GetLastCommittedURL()
                              .query() == "analytics";
                      std::move(callback).Run(std::move(state));
                    },
                    ui, std::move(callback), std::move(default_browser)));
              },
              weak_factory_.GetWeakPtr(), std::move(callback))));
}

void WelcomeUI::SetUserName(const std::string& name) {
  std::u16string trimmed;
  base::TrimWhitespace(base::UTF8ToUTF16(name), base::TRIM_ALL, &trimmed);
  if (trimmed.empty() || trimmed.size() > prefs::kMaxUserNameLength) {
    return;
  }
  ::compass::SetUserName(*g_browser_process->local_state(),
                         base::UTF16ToUTF8(trimmed));
  // The profile is named after its user (upstream's path: its shortcuts
  // too).
  profiles::UpdateProfileName(Profile::FromWebUI(web_ui()), trimmed);
}

void WelcomeUI::OpenImport() {
  ShowSettingsSubPage(kArcImportSettingsSubPage);
}

void WelcomeUI::SetAsDefaultBrowser(SetAsDefaultBrowserCallback callback) {
  if (DefaultBrowserDisabledByPolicy()) {
    base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
        ->StartCheckIsDefault(base::BindOnce(&WelcomeUI::OnDefaultBrowserState,
                                             weak_factory_.GetWeakPtr(),
                                             std::move(callback)));
    return;
  }
  base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
      ->StartSetAsDefault(base::BindOnce(&WelcomeUI::OnDefaultBrowserState,
                                         weak_factory_.GetWeakPtr(),
                                         std::move(callback)));
}

void WelcomeUI::RenameSpace(const std::string& id, const std::string& name) {
  if (SpaceModel* space = FindEditableSpace(id)) {
    compass::RenameSpace(*space, name);
  }
}

void WelcomeUI::SetSpaceColor(const std::string& id,
                              sidebar::mojom::SpaceColorPtr color) {
  if (SpaceModel* space = FindEditableSpace(id)) {
    compass::SetSpaceColor(*space, color);
  }
}

void WelcomeUI::SetSpaceIcon(const std::string& id,
                             sidebar::mojom::SpaceIconPtr icon) {
  if (SpaceModel* space = FindEditableSpace(id)) {
    compass::SetSpaceIcon(*space, icon);
  }
}

void WelcomeUI::OpenSync() {
  ShowSettingsSubPage(kSyncSettingsSubPage);
}

void WelcomeUI::SetAdBlockEnabled(bool enabled) {
  // AdBlockService follows the pref.
  g_browser_process->local_state()->SetBoolean(adblock::prefs::kEnabled,
                                               enabled);
}

void WelcomeUI::SetAnalyticsEnabled(bool enabled) {
  // AnalyticsService follows the pref (and clears its counts when off).
  g_browser_process->local_state()->SetBoolean(
      reports::prefs::kAnalyticsEnabled, enabled);
}

void WelcomeUI::GetAnalyticsPreview(GetAnalyticsPreviewCallback callback) {
  std::move(callback).Run(
      reports::ToPrettyJson(ReportsService::Get().NextPing()));
}

void WelcomeUI::OpenAiSettings() {
  ShowSettingsSubPage(kClaudeSettingsSubPage);
}

void WelcomeUI::Finish() {
  g_browser_process->local_state()->SetBoolean(prefs::kOnboardingDone, true);
  g_browser_process->local_state()->SetBoolean(reports::prefs::kAnalyticsAsked,
                                               true);
  // Closes the tab as its close button would; the page goes with it.
  web_ui()->GetWebContents()->ClosePage();
}

SpaceModel* WelcomeUI::WindowSpace() {
  Profile* profile = Profile::FromWebUI(web_ui());
  if (tabs::TabInterface* tab =
          tabs::TabInterface::MaybeGetFromContents(web_ui()->GetWebContents())) {
    if (BrowserWindowInterface* browser = tab->GetBrowserWindowInterface()) {
      if (WindowFeatures* features = WindowFeatures::From(browser)) {
        return &features->space_model();
      }
    }
  }
  SpaceService* service = SpaceService::GetIfExists(profile);
  return service ? &service->space_list().active_space() : nullptr;
}

SpaceModel* WelcomeUI::FindEditableSpace(const std::string& id) {
  Profile* profile = Profile::FromWebUI(web_ui());
  SpaceService* service = SpaceService::GetIfExists(profile);
  if (!service) {
    return nullptr;
  }
  SpaceModel* space =
      service->space_list().FindSpace(base::Uuid::ParseLowercase(id));
  return space && !IsViewOnlySpace(profile, *space) ? space : nullptr;
}

void WelcomeUI::ShowSettingsSubPage(const char* sub_page) {
  chrome::ShowSettingsSubPageForProfile(Profile::FromWebUI(web_ui()),
                                        sub_page);
}

void WelcomeUI::OnDefaultBrowserState(
    base::OnceCallback<void(sidebar::mojom::DefaultBrowserStatePtr)> callback,
    shell_integration::DefaultWebClientState state) {
  std::move(callback).Run(sidebar::mojom::DefaultBrowserState::New(
      state == shell_integration::IS_DEFAULT,
      shell_integration::CanSetAsDefaultBrowser(),
      state == shell_integration::UNKNOWN_DEFAULT,
      DefaultBrowserDisabledByPolicy()));
}

WEB_UI_CONTROLLER_TYPE_IMPL(WelcomeUI)

}  // namespace compass
