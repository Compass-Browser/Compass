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
  return states;
}

void CountFeatureUse(std::string_view feature) {
  if (g_browser_process && g_browser_process->local_state()) {
    reports::CountFeature(*g_browser_process->local_state(), feature);
  }
}

}  // namespace compass
