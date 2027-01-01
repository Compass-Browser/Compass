// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/prefs/compass_prefs.h"

#include <algorithm>
#include <string>
#include <utility>

#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/common/pref_names.h"
#include "compass/browser/claude/claude_prefs.h"
#include "compass/browser/window_sync/tab_hibernation_hooks.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

namespace compass {

void RegisterCompassProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterStringPref(prefs::kArcImportProfileDir, std::string());
  registry->RegisterListPref(prefs::kArcImportSpaces);
  registry->RegisterStringPref(prefs::kBrowserImportProfile, std::string());
  registry->RegisterBooleanPref(prefs::kPipOnLeavingWindow, true);
  registry->RegisterBooleanPref(prefs::kWebKitPlayerEnabled, true);
  registry->RegisterDictionaryPref(prefs::kWebKitPlayerSites);
  registry->RegisterDictionaryPref(prefs::kWebKitPlayerAutoSites);
  registry->RegisterDictionaryPref(prefs::kWidevineHelperSites);
  registry->RegisterBooleanPref(prefs::kRemoveTrackingFromCopiedLinks, true);
  registry->RegisterIntegerPref(prefs::kHistoryKeepDays, 90);
  registry->RegisterBooleanPref(prefs::kBangsEnabled, true);
  registry->RegisterBooleanPref(prefs::kSiteSearchEnabled, true);
  registry->RegisterListPref(prefs::kDarkModeHosts);
  registry->RegisterIntegerPref(prefs::kDarkModeAllSites, 0);
  registry->RegisterListPref(prefs::kDarkModeExcludedHosts);
  registry->RegisterBooleanPref(prefs::kBoostsInIncognito, false);
  registry->RegisterBooleanPref(prefs::kDownloadsOpenOnHover, true);
  // On for local development servers until the user takes them off
  // (docs/design/dev-mode.md, "The sites").
  registry->RegisterListPref(
      prefs::kDevModeHosts,
      base::ListValue().Append(prefs::kDevModeDefaultHost));
  registry->RegisterBooleanPref(prefs::kTabPreviewsEnabled, true);
  registry->RegisterBooleanPref(prefs::kCtrlTabRecent, true);
  registry->RegisterBooleanPref(prefs::kBrowserShortcutsFirst, false);
  registry->RegisterBooleanPref(prefs::kAutoHideTitleBar, false);
  // compass::kDefaultContentFrameInset, which this target can't include.
  registry->RegisterIntegerPref(prefs::kFrameWidth, 8);
  registry->RegisterBooleanPref(prefs::kNoFrameInFullScreen, false);
  registry->RegisterBooleanPref(prefs::kToolbarActionsInSiteInfo, true);
  // Nothing is pinned to the address for a new profile; older ones keep
  // what they had (MigrateCompassProfilePrefs()).
  registry->RegisterBooleanPref(prefs::kShowReaderButton, false);
  registry->RegisterListPref(prefs::kAddressActions);
  registry->RegisterBooleanPref(prefs::kDownloadsInRow, false);
  registry->RegisterBooleanPref(prefs::kCompactFavorites, false);
  registry->RegisterIntegerPref(prefs::kFavoritesPerRow, 0);
  registry->RegisterBooleanPref(prefs::kFavoritesPerSpace, false);
  registry->RegisterBooleanPref(prefs::kMiniPlayers, true);
  registry->RegisterBooleanPref(prefs::kCompactMiniPlayers, false);
  registry->RegisterBooleanPref(prefs::kMiniPlayersOnTop, false);
  registry->RegisterIntegerPref(
      prefs::kActiveTabLook,
      static_cast<int>(prefs::ActiveTabLook::kAutomatic));
  registry->RegisterIntegerPref(prefs::kFolderStyle,
                                static_cast<int>(prefs::FolderStyle::kPlain));
  registry->RegisterBooleanPref(prefs::kCompactToolbar, false);
  registry->RegisterIntegerPref(prefs::kToolbarColor, 0);
  registry->RegisterBooleanPref(prefs::kToolbarSiteNameOnly, false);
  registry->RegisterBooleanPref(prefs::kToolbarCenterAddress, false);
  registry->RegisterBooleanPref(prefs::kShowToolbar, false);
  registry->RegisterBooleanPref(prefs::kSidebarOnRight, false);
  registry->RegisterIntegerPref(
      prefs::kSidebarHoverReveal,
      static_cast<int>(prefs::SidebarHoverReveal::kDefault));
  registry->RegisterIntegerPref(
      prefs::kIncognitoWindows,
      static_cast<int>(prefs::IncognitoWindows::kFocusOpen));
  registry->RegisterIntegerPref(
      prefs::kTabsFromPage, static_cast<int>(prefs::TabsFromPage::kTabTree));
  registry->RegisterBooleanPref(prefs::kPinnedLinksInNewTab, false);
  registry->RegisterBooleanPref(prefs::kPeekRememberBounds, false);
  registry->RegisterDictionaryPref(prefs::kPeekBounds);
  registry->RegisterBooleanPref(prefs::kLittleWindowRememberBounds, false);
  registry->RegisterDictionaryPref(prefs::kLittleWindowBounds);
  registry->RegisterIntegerPref(
      prefs::kCommandBarCentering,
      static_cast<int>(prefs::CommandBarCentering::kPage));
  registry->RegisterBooleanPref(prefs::kCommandBarCompact, false);
  registry->RegisterBooleanPref(prefs::kNewTabOpensTab, false);
  registry->RegisterIntegerPref(prefs::kNewTabPage,
                                static_cast<int>(prefs::NewTabPage::kEmpty));
  registry->RegisterStringPref(prefs::kNewTabImage, std::string());
  registry->RegisterStringPref(prefs::kNewTabURL, std::string());
  registry->RegisterStringPref(prefs::kNewTabExtension, std::string());
  registry->RegisterDictionaryPref(prefs::kTabPreviewPlugins);
  claude::prefs::RegisterProfilePrefs(registry);
  // Sharing: "Your name for sharing" (compass::rooms::kDisplayNamePref,
  // browser/rooms/room_service.h). Here rather than with RoomService's
  // factory, which is built after profiles' prefs are.
  registry->RegisterStringPref("compass.rooms.display_name", std::string());
}

void RegisterCompassLocalStatePrefs(PrefRegistrySimple* registry) {
  registry->RegisterStringPref(prefs::kUserName, std::string());
  registry->RegisterTimePref(prefs::kUserNameTime, base::Time());
  registry->RegisterTimePref(prefs::kFirstUseTime, base::Time());
  registry->RegisterIntegerPref(prefs::kCardHue, -1);
  registry->RegisterTimePref(prefs::kCardHueTime, base::Time());
#if BUILDFLAG(IS_MAC)
  registry->RegisterStringPref(prefs::kAppIcon, std::string());
  registry->RegisterBooleanPref(prefs::kAppIconPreferGlass, false);
#endif
  // Sync's switches, for every profile of this device
  // (compass::sync::prefs::kDisabledTypes, components/sync/pref_names.h;
  // docs/design/sync.md, "Per profile or device-wide"). By name here: this
  // target stays clear of sync's.
  registry->RegisterListPref("compass.sync.disabled_types");
  // Downloads of translation models, agreed to once for the whole
  // browser (compass::translate::kModelDownloadsAllowed,
  // browser/translate/translation_pack_installer.h; docs/design/
  // translation.md, "Asking first"). By name, as above.
  registry->RegisterBooleanPref("compass.translate.model_downloads_allowed",
                                false);
  registry->RegisterBooleanPref(prefs::kWidevineHelperAllowed, false);
  registry->RegisterStringPref(prefs::kWidevineHelperVersion, std::string());
  // The first-run onboarding was finished or skipped.
  registry->RegisterBooleanPref(prefs::kOnboardingDone, false);
  // Optional analytics: off until the user turns it on
  // (docs/design/analytics.md).
  compass::reports::RegisterAnalyticsPrefs(registry);
  // When Memory Saver hibernates tabs, and which it leaves
  // (docs/design/sidebar.md, "Hibernating").
  registry->RegisterIntegerPref(kHibernateAfterMinutes, 0);
  registry->RegisterBooleanPref(kKeepPinnedTabsActive, false);
}

void MigrateCompassProfilePrefs(PrefService* prefs) {
  // Other AI providers' settings (docs/design/ai-providers.md, "Settings").
  claude::prefs::MigrateProviderPrefs(prefs);

  // The extensions and downloads in site info: on for a profile made now,
  // off for one that had the row before the setting existed. Written either
  // way, so a new profile isn't taken for an old one at its next start.
  if (!prefs->HasPrefPath(prefs::kToolbarActionsInSiteInfo)) {
    prefs->SetBoolean(
        prefs::kToolbarActionsInSiteInfo,
        prefs->GetInitializationStatus() ==
            PrefService::INITIALIZATION_STATUS_CREATED_NEW_PREF_STORE);
  }

  // The actions pinned to the address: none for a profile made now; one
  // made before keeps the old defaults (Translate, Shield, Copy Link and
  // Reader) unless it changed them. Written either way, as above.
  const bool new_profile =
      prefs->GetInitializationStatus() ==
      PrefService::INITIALIZATION_STATUS_CREATED_NEW_PREF_STORE;
  if (!prefs->HasPrefPath(prefs::kShowReaderButton)) {
    prefs->SetBoolean(prefs::kShowReaderButton, !new_profile);
  }
  if (!prefs->HasPrefPath(prefs::kAddressActions)) {
    base::ListValue address_actions;
    if (!new_profile) {
      address_actions.Append("translate");
      address_actions.Append("shield");
      address_actions.Append("copy_link");
    }
    prefs->SetList(prefs::kAddressActions, std::move(address_actions));
  }

  // Safe Browsing's Enhanced level is gone (docs/design/privacy.md, "Safe
  // Browsing"): a profile that has it goes to Standard, which
  // safebrowsing.enabled alone means. safe_browsing::prefs'
  // kSafeBrowsingEnhanced, by name (this target stays clear of its).
  if (prefs->FindPreference("safebrowsing.enhanced")) {
    prefs->ClearPref("safebrowsing.enhanced");
  }

  // Tab search and the tab groups menu are removed (IsRemovedCommand(),
  // browser/ui/compass_command_ids.h: the command bar finds tabs, folders
  // are the groups), but a profile can still have them pinned to the
  // sidebar's top row from before, or from Chrome: the combo button showed
  // there, clipped at the sidebar's edge (GitHub #57). Unpinned, upstream
  // hides it. Only where upstream registers them (not on Android, where
  // pref_names.h doesn't declare them either).
#if !BUILDFLAG(IS_ANDROID)
  for (const char* name : {::prefs::kTabSearchPinnedToTabstrip,
                           ::prefs::kEverythingMenuPinnedToTabstrip}) {
    if (prefs->FindPreference(name)) {
      prefs->ClearPref(name);
    }
  }
#endif  // !BUILDFLAG(IS_ANDROID)
}

void SetUserName(PrefService& local_state, const std::string& name) {
  local_state.SetString(prefs::kUserName, name);
  local_state.SetTime(prefs::kUserNameTime, base::Time::Now());
}

void SetCardHue(PrefService& local_state, int hue) {
  local_state.SetInteger(prefs::kCardHue, hue);
  local_state.SetTime(prefs::kCardHueTime, base::Time::Now());
}

void EnsureFirstUseTime(PrefService& local_state) {
  if (!local_state.GetTime(prefs::kFirstUseTime).is_null()) {
    return;
  }
  // metrics::prefs::kInstallDate, by name (this target stays clear of
  // metrics'): seconds since the Unix epoch, as a string.
  base::Time first_use = base::Time::Now();
  if (const PrefService::Preference* install =
          local_state.FindPreference("uninstall_metrics.installation_date2")) {
    int64_t seconds = 0;
    if (install->GetValue()->is_string() &&
        base::StringToInt64(install->GetValue()->GetString(), &seconds) &&
        seconds > 0) {
      first_use =
          std::min(first_use, base::Time::UnixEpoch() + base::Seconds(seconds));
    }
  }
  local_state.SetTime(prefs::kFirstUseTime, first_use);
}

}  // namespace compass
