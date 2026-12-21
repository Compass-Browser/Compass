// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/compass_reports/analytics_prefs.h"

#include <algorithm>
#include <string>

#include "base/strings/strcat.h"
#include "base/time/time.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace compass::reports {

void RegisterAnalyticsPrefs(PrefRegistrySimple* registry) {
  registry->RegisterBooleanPref(prefs::kAnalyticsEnabled, false);
  registry->RegisterBooleanPref(prefs::kAnalyticsAsked, false);
  registry->RegisterDictionaryPref(prefs::kAnalyticsCounts);
  registry->RegisterIntegerPref(prefs::kAnalyticsCrashes, 0);
  registry->RegisterStringPref(prefs::kAnalyticsLastDay, std::string());
  registry->RegisterStringPref(prefs::kAnalyticsLastPing, std::string());
  registry->RegisterTimePref(prefs::kCrashReportsCheckedTime, base::Time());
}

namespace {

constexpr std::string_view kSettingsOpens = "settings.opens";
constexpr std::string_view kSettingsPanesPrefix = "settings.panes.";
constexpr std::string_view kSettingsChangesPrefix = "settings.changes.";

bool IsPaneCount(std::string_view key, std::string_view prefix) {
  return key.starts_with(prefix) &&
         std::ranges::contains(kSettingsPanes, key.substr(prefix.size()));
}

}  // namespace

bool IsDayCount(std::string_view feature) {
  return std::ranges::contains(kDayCounts, feature) ||
         std::ranges::contains(kUseCounts, feature) ||
         feature == kSettingsOpens ||
         IsPaneCount(feature, kSettingsPanesPrefix) ||
         IsPaneCount(feature, kSettingsChangesPrefix);
}

void CountFeature(PrefService& local_state, std::string_view feature) {
  if (!local_state.GetBoolean(prefs::kAnalyticsEnabled) ||
      !IsDayCount(feature)) {
    return;
  }
  ScopedDictPrefUpdate update(&local_state, prefs::kAnalyticsCounts);
  const int n = update->FindInt(feature).value_or(0);
  update->Set(feature, std::min(n + 1, kMaxCount));
}

void CountSettingsOpen(PrefService& local_state) {
  CountFeature(local_state, kSettingsOpens);
}

void CountSettingsPane(PrefService& local_state, std::string_view pane) {
  CountFeature(local_state, base::StrCat({kSettingsPanesPrefix, pane}));
}

void CountSettingsChange(PrefService& local_state, std::string_view pane) {
  CountFeature(local_state, base::StrCat({kSettingsChangesPrefix, pane}));
}

void CountCrash(PrefService& local_state) {
  if (!local_state.GetBoolean(prefs::kAnalyticsEnabled)) {
    return;
  }
  local_state.SetInteger(
      prefs::kAnalyticsCrashes,
      std::min(local_state.GetInteger(prefs::kAnalyticsCrashes) + 1,
               kMaxCount));
}

}  // namespace compass::reports
