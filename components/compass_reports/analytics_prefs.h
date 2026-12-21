// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_COMPONENTS_COMPASS_REPORTS_ANALYTICS_PREFS_H_
#define COMPASS_COMPONENTS_COMPASS_REPORTS_ANALYTICS_PREFS_H_

#include <array>
#include <string_view>

class PrefRegistrySimple;
class PrefService;

// Analytics' Local State prefs and counting (analytics.h), apart so the
// prefs target and the features' code can use them without the rest.
namespace compass::reports {

namespace prefs {
// Local State. Whether the daily ping is sent. Off by default.
inline constexpr char kAnalyticsEnabled[] = "compass.analytics.enabled";
// The user was asked (the welcome flow's step, or its one-off for
// installs from before it), whatever they answered.
inline constexpr char kAnalyticsAsked[] = "compass.analytics.asked";
// Day counts since the last ping: {feature: n}.
inline constexpr char kAnalyticsCounts[] = "compass.analytics.counts";
// Crashes since the last ping.
inline constexpr char kAnalyticsCrashes[] = "compass.analytics.crashes";
// The UTC day ("2026-12-20") of the last ping, sent or not.
inline constexpr char kAnalyticsLastDay[] = "compass.analytics.last_day";
// The last ping sent, as JSON, for "See what's sent".
inline constexpr char kAnalyticsLastPing[] = "compass.analytics.last_ping";
// When crashes were last looked for (crash_prompt.h): the prompt asks only
// about newer ones. Unset until the first look, which asks about none.
inline constexpr char kCrashReportsCheckedTime[] =
    "compass.crash_reports.checked_time";
}  // namespace prefs

void RegisterAnalyticsPrefs(PrefRegistrySimple* registry);

// The ping's features (schema: ping.features), in the schema's order.
// Day counts end in _opens (and translations); the others are states read
// at send time.
inline constexpr std::string_view kFeatureSpaces = "spaces";
inline constexpr std::string_view kFeatureProfiles = "profiles";
inline constexpr std::string_view kFeatureBoosts = "boosts";
inline constexpr std::string_view kFeaturePeekOpens = "peek_opens";
inline constexpr std::string_view kFeatureCommandBarOpens =
    "command_bar_opens";
inline constexpr std::string_view kFeatureAiSidebarOpens = "ai_sidebar_opens";
inline constexpr std::string_view kFeatureSplitViewOpens = "split_view_opens";
inline constexpr std::string_view kFeatureLittleWindowOpens =
    "little_window_opens";
inline constexpr std::string_view kFeatureTranslations = "translations";
inline constexpr std::string_view kFeatureSyncEnabled = "sync_enabled";
inline constexpr std::string_view kFeatureAdBlockEnabled = "adblock_enabled";
inline constexpr std::string_view kFeatureDefaultBrowser = "default_browser";

// The largest count the schema takes.
inline constexpr int kMaxCount = 100000;

inline constexpr std::array<std::string_view, 6> kDayCounts = {
    kFeaturePeekOpens,         kFeatureCommandBarOpens,
    kFeatureAiSidebarOpens,    kFeatureSplitViewOpens,
    kFeatureLittleWindowOpens, kFeatureTranslations,
};

// More day counts (schema: ping.uses), in the schema's order.
inline constexpr std::string_view kUseReaderOpens = "reader_opens";
inline constexpr std::string_view kUseFindOpens = "find_opens";
inline constexpr std::string_view kUseTabSwitcher = "tab_switcher_uses";
inline constexpr std::string_view kUsePipOpens = "pip_opens";
inline constexpr std::string_view kUseScreenshots = "screenshots";
inline constexpr std::string_view kUseTextFromImage = "text_from_image";
inline constexpr std::string_view kUseDrmPlays = "drm_plays";
inline constexpr std::string_view kUseAiMessages = "ai_messages";
inline constexpr std::string_view kUseCommandBarAnswers = "command_bar_answers";
inline constexpr std::string_view kUseTidyTodayRuns = "tidy_today_runs";
inline constexpr std::string_view kUseAiTabNames = "ai_tab_names";
inline constexpr std::string_view kUseMcpCalls = "mcp_calls";

inline constexpr std::array<std::string_view, 12> kUseCounts = {
    kUseReaderOpens,  kUseFindOpens,     kUseTabSwitcher,
    kUsePipOpens,     kUseScreenshots,   kUseTextFromImage,
    kUseDrmPlays,     kUseAiMessages,    kUseCommandBarAnswers,
    kUseTidyTodayRuns, kUseAiTabNames,   kUseMcpCalls,
};

// Settings usage (schema: ping.settings): the desktop settings window's
// panes, which the phones map their sections to.
inline constexpr std::array<std::string_view, 10> kSettingsPanes = {
    "you",        "profiles", "design",    "tabs",      "ai",
    "shortcuts",  "extensions", "privacy", "passwords", "system",
};

// The day counts CountFeature() takes: kDayCounts, kUseCounts, and the
// settings counts ("settings.opens", "settings.panes.<pane>",
// "settings.changes.<pane>").
bool IsDayCount(std::string_view feature);

// Counts one use of |feature| (one of kDayCounts) for the next ping.
// Nothing while analytics is off. On the UI thread.
void CountFeature(PrefService& local_state, std::string_view feature);
// Counts a crash (only the number is ever sent).
void CountCrash(PrefService& local_state);

// Settings usage: the settings opened, one of kSettingsPanes opened, and a
// setting of |pane| changed. Unknown panes count nothing.
void CountSettingsOpen(PrefService& local_state);
void CountSettingsPane(PrefService& local_state, std::string_view pane);
void CountSettingsChange(PrefService& local_state, std::string_view pane);

}  // namespace compass::reports

#endif  // COMPASS_COMPONENTS_COMPASS_REPORTS_ANALYTICS_PREFS_H_
