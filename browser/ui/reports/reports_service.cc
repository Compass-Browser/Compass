// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/reports/reports_service.h"

#include <algorithm>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/shell_integration.h"
#include "components/version_info/version_info.h"
#include "compass/browser/adblock/adblock_prefs.h"
#include "compass/browser/boosts/boost_store.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sync/compass_sync_service.h"
#include "compass/browser/sync/compass_sync_service_factory.h"
#include "compass/browser/updates/update_hooks.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/claude/claude_prefs.h"
#include "compass/browser/claude/claude_credentials.h"
#include "compass/browser/claude/ai_provider.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "compass/browser/updates/update_prefs.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/components/compass_reports/analytics.h"
#include "compass/components/compass_reports/report_uploader.h"
#include "components/prefs/pref_service.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace compass {
namespace {

// Compass's version and update channel; a dev build (no Compass version)
// says Chromium's version and "dev".
reports::ClientInfo MakeClient() {
  const std::string compass_version = updates::CompassVersion();
  if (compass_version.empty()) {
    return reports::MakeClientInfo(version_info::GetVersionNumber(), "dev",
                                   g_browser_process->GetApplicationLocale());
  }
  return reports::MakeClientInfo(
      compass_version,
      updates::UpdateChannel(*g_browser_process->local_state()),
      g_browser_process->GetApplicationLocale());
}

}  // namespace

// static
ReportsService& ReportsService::Get() {
  static base::NoDestructor<ReportsService> service;
  return *service;
}

ReportsService::ReportsService()
    : client_(MakeClient()),
      uploader_(std::make_unique<reports::ReportUploader>(
          g_browser_process->shared_url_loader_factory(),
          reports::ReportsServer())),
      analytics_(std::make_unique<reports::AnalyticsService>(
          *g_browser_process->local_state(),
          g_browser_process->shared_url_loader_factory(),
          client_,
          base::BindRepeating(&ReportsService::CurrentStates,
                              base::Unretained(this)))) {}

ReportsService::~ReportsService() = default;

void ReportsService::Start() {
  if (started_) {
    return;
  }
  started_ = true;
  base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
      ->StartCheckIsDefault(base::BindOnce(
          [](shell_integration::DefaultWebClientState state) {
            ReportsService::Get().OnDefaultBrowser(
                state == shell_integration::IS_DEFAULT);
          }));
  analytics_->Start();
}

void ReportsService::OnDefaultBrowser(bool is_default) {
  default_browser_ = is_default;
}

base::DictValue ReportsService::NextPing() {
  return analytics_->NextPing();
}

reports::FeatureStates ReportsService::CurrentStates() {
  reports::FeatureStates states;
  ProfileManager* manager = g_browser_process->profile_manager();
  if (manager) {
    states.profiles = static_cast<int>(
        manager->GetProfileAttributesStorage().GetNumberOfProfiles());
    int spaces = 0;
    int boosts = 0;
    bool sync = false;
    for (Profile* profile : manager->GetLoadedProfiles()) {
      if (profile->IsOffTheRecord()) {
        continue;
      }
      if (SpaceService* service = SpaceService::GetIfExists(profile)) {
        spaces += static_cast<int>(service->space_list().spaces().size());
      }
      if (boosts::BoostStore* store = boosts::BoostStore::Get(profile)) {
        boosts += static_cast<int>(std::ranges::count_if(
            store->boosts(), [](const boosts::Boost& b) { return b.enabled; }));
      }
      if (sync::CompassSyncService* service =
              sync::CompassSyncServiceFactory::GetForProfileIfExists(
                  profile)) {
        sync |= service->GetStatus().state != sync::SyncState::kOff;
      }
    }
    states.spaces = spaces;
    states.boosts = boosts;
    states.sync_enabled = sync;
  }
  states.adblock_enabled =
      g_browser_process->local_state()->GetBoolean(adblock::prefs::kEnabled);
  states.default_browser = default_browser_;
  AddMoreStates(states);
  return states;
}

// ping.states: the front window's profile for AI and look, its space for
// theme and auto-archive; counts over every loaded profile.
void ReportsService::AddMoreStates(reports::FeatureStates& states) {
  ProfileManager* manager = g_browser_process->profile_manager();
  if (!manager) {
    return;
  }
  int rules = 0;
  int live = 0;
  bool translucent = false;
  bool mcp = false;
  for (Profile* profile : manager->GetLoadedProfiles()) {
    if (profile->IsOffTheRecord()) {
      continue;
    }
    mcp |= profile->GetPrefs()->GetBoolean(claude::prefs::kMcpEnabled);
    SpaceService* service = SpaceService::GetIfExists(profile);
    if (!service) {
      continue;
    }
    rules += static_cast<int>(service->space_list().link_rules().size());
    for (const auto& space : service->space_list().spaces()) {
      translucent |= space->translucency() > 0;
      auto walk = [&live](auto& self, const SidebarNode& node) -> void {
        if (node.is_live_folder()) {
          ++live;
        }
        for (const auto& child : node.children()) {
          self(self, *child);
        }
      };
      walk(walk, *space->pinned_root());
      walk(walk, *space->today_root());
    }
  }
  states.link_routing_rules = rules;
  states.live_folders = live;
  states.translucent = translucent;
  states.mcp_enabled = mcp;

  BrowserWindowInterface* front = nullptr;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&front](BrowserWindowInterface* browser) {
        WindowFeatures* features = WindowFeatures::From(browser);
        if (browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
            !browser->GetProfile()->IsOffTheRecord() && features &&
            !features->is_parking_window()) {
          front = browser;
          return false;
        }
        return true;
      });
  if (!front) {
    return;
  }
  const PrefService& profile_prefs = *front->GetProfile()->GetPrefs();
  if (profile_prefs.GetInteger(claude::prefs::kBackend) == 1) {
    states.ai_provider = "claude_code";
  } else if (!claude::ClaudeCredentials::IsSetUp(profile_prefs)) {
    states.ai_provider = "none";
  } else {
    switch (claude::prefs::CurrentProvider(profile_prefs)) {
      case claude::AIProvider::kAnthropic:
        states.ai_provider = "anthropic";
        break;
      case claude::AIProvider::kOpenAI:
        states.ai_provider = "openai";
        break;
      case claude::AIProvider::kGemini:
        states.ai_provider = "gemini";
        break;
      case claude::AIProvider::kCompatible:
        states.ai_provider = "compatible";
        break;
    }
  }
  states.ai_memory = profile_prefs.GetBoolean(claude::prefs::kMemoryEnabled);
  states.god_mode = profile_prefs.GetBoolean(claude::prefs::kGodMode);
  states.toolbar_shown = profile_prefs.GetBoolean(prefs::kShowToolbar);
  states.sidebar_side =
      profile_prefs.GetBoolean(prefs::kSidebarOnRight) ? "right" : "left";
  if (WindowFeatures* features = WindowFeatures::From(front)) {
    const SpaceModel& space = features->space_model();
    switch (space.appearance()) {
      case SpaceAppearance::kAuto:
        states.theme = "system";
        break;
      case SpaceAppearance::kLight:
        states.theme = "light";
        break;
      case SpaceAppearance::kDark:
        states.theme = "dark";
        break;
    }
    states.auto_archive_hours =
        static_cast<int>(space.archive_after().InHours());
  }
}

void CountFeatureUse(std::string_view feature) {
  if (g_browser_process && g_browser_process->local_state()) {
    reports::CountFeature(*g_browser_process->local_state(), feature);
  }
}

}  // namespace compass
