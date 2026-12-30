// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/settings/settings_catalog.h"

#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "compass/browser/adblock/adblock_prefs.h"
#include "compass/browser/claude/claude_prefs.h"
#include "compass/browser/dark_mode/dark_mode.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/new_tab/new_tab_page.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/updates/update_hooks.h"
#include "compass/browser/window_sync/tab_hibernation_hooks.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "components/autofill/core/common/autofill_prefs.h"
#include "components/browsing_data/core/pref_names.h"
#include "components/content_settings/core/common/pref_names.h"
#include "components/crx_file/id_util.h"
#include "components/language/core/browser/pref_names.h"
#include "components/live_caption/pref_names.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/performance_manager/public/user_tuning/prefs.h"
#include "components/prefs/pref_service.h"
#include "components/safe_browsing/core/common/safe_browsing_prefs.h"
#include "components/spellcheck/browser/pref_names.h"
#include "components/translate/core/browser/translate_pref_names.h"

namespace compass::settings {

namespace {

using Type = base::Value::Type;

constexpr CatalogPref kCatalog[] = {
    // General › Downloads.
    {::prefs::kDownloadDefaultDirectory, Type::STRING, false,
     "Folder downloads are saved to (absolute path)."},
    {::prefs::kPromptForDownload, Type::BOOLEAN, false,
     "Ask where to save each download."},
    // General › Appearance and fonts.
    {::prefs::kWebKitDefaultFontSize, Type::INTEGER, false,
     "Default font size for pages, in pixels (9–72)."},
    {::prefs::kWebKitDefaultFixedFontSize, Type::INTEGER, false,
     "Default monospace font size, in pixels."},
    {::prefs::kWebKitMinimumFontSize, Type::INTEGER, false,
     "Minimum font size pages may use, in pixels (0 for none)."},
    {"webkit.webprefs.fonts.standard.Zyyy", Type::STRING, false,
     "Standard font family."},
    {"webkit.webprefs.fonts.serif.Zyyy", Type::STRING, false,
     "Serif font family."},
    {"webkit.webprefs.fonts.sansserif.Zyyy", Type::STRING, false,
     "Sans-serif font family."},
    {"webkit.webprefs.fonts.fixed.Zyyy", Type::STRING, false,
     "Monospace font family."},
    // General › Languages.
    {::language::prefs::kAcceptLanguages, Type::STRING, false,
     "Preferred languages sent to sites, comma-separated (\"en-US,en,it\")."},
    {::translate::prefs::kOfferTranslateEnabled, Type::BOOLEAN, false,
     "Offer to translate pages in other languages."},
    {::spellcheck::prefs::kSpellCheckEnable, Type::BOOLEAN, false,
     "Check spelling in text fields."},
    // General › System.
    {::prefs::kHardwareAccelerationModeEnabled, Type::BOOLEAN, true,
     "Use graphics acceleration. Takes effect after a restart.", true},
    // Privacy.
    {::prefs::kCookieControlsMode, Type::INTEGER, false,
     "Third-party cookies: 0 allow, 1 block in private windows, 2 block.",
     true},
    {::prefs::kEnableDoNotTrack, Type::BOOLEAN, false,
     "Send a Do Not Track request with browsing traffic.", true},
    {::prefs::kHttpsOnlyModeEnabled, Type::BOOLEAN, false,
     "Always use secure connections (warn before HTTP sites).", true},
    {::prefs::kDnsOverHttpsMode, Type::STRING, true,
     "Secure DNS: \"automatic\" or \"off\".", true},
    // Read here; set with SetSafeBrowsingLevel().
    {::prefs::kSafeBrowsingEnabled, Type::BOOLEAN, false,
     "Safe Browsing protection (read-only here).", true},
    // Passwords.
    {::password_manager::prefs::kCredentialsEnableService, Type::BOOLEAN, false,
     "Offer to save passwords.", true},
    {::password_manager::prefs::kCredentialsEnableAutosignin, Type::BOOLEAN,
     false, "Sign in to sites automatically with saved passwords.", true},
    {::autofill::prefs::kAutofillCreditCardEnabled, Type::BOOLEAN, false,
     "Save and fill payment methods.", true},
    {::autofill::prefs::kAutofillProfileEnabled, Type::BOOLEAN, false,
     "Save and fill addresses.", true},
    // Compass's own.
    {compass::prefs::kPipOnLeavingWindow, Type::BOOLEAN, false,
     "Playing video goes into picture-in-picture when the window is left or "
     "covered."},
    {compass::prefs::kWebKitPlayerEnabled, Type::BOOLEAN, false,
     "macOS: play protected video (FairPlay sites) with WebKit. Windows: "
     "protected video sites present as Edge and use PlayReady."},
    {compass::prefs::kAutoHideTitleBar, Type::BOOLEAN, false,
     "Windows, Linux, and macOS with the sidebar on the right: hide the title "
     "bar's buttons until the pointer is at the top edge."},
    {compass::prefs::kFrameWidth, Type::INTEGER, false,
     "How far the page is from the window's edges, in DIP: 0 (none), 2, 4, 8 "
     "(the default) or 12."},
    {compass::prefs::kNoFrameInFullScreen, Type::BOOLEAN, false,
     "No page frame while the window is in full screen, whatever the frame "
     "width."},
    {compass::prefs::kToolbarActionsInSiteInfo, Type::BOOLEAN, false,
     "Show extensions and downloads in the site information popup instead "
     "of the sidebar header."},
    {compass::prefs::kUserName, Type::STRING, true,
     "The user's name, which Settings > You shows (empty: the profile's)."},
    {compass::prefs::kFirstUseTime, Type::STRING, true,
     "When the user first used Compass (microseconds since 1601, as a "
     "string), whose anniversaries Settings > You's card stamps. Read-only."},
    {compass::prefs::kCardHue, Type::INTEGER, true,
     "The hue (0 to 359) of Settings > You's card's colors; -1 until the "
     "card picks one at random."},
    {compass::prefs::kCompactFavorites, Type::BOOLEAN, false,
     "Smaller favorites tiles and icons in the sidebar."},
    {compass::prefs::kFavoritesPerSpace, Type::BOOLEAN, false,
     "Separate favorites for each space: a favorite added now shows only in "
     "the space it's added in; off, every space shows them all."},
    {compass::prefs::kMiniPlayers, Type::BOOLEAN, false,
     "Show players in the sidebar for tabs that play media and aren't on "
     "screen."},
    {compass::prefs::kCompactMiniPlayers, Type::BOOLEAN, false,
     "Smaller players in the sidebar: one line each."},
    {compass::prefs::kMiniPlayersOnTop, Type::BOOLEAN, false,
     "Show the players at the top of the sidebar instead of its bottom."},
    {compass::prefs::kActiveTabLook, Type::INTEGER, false,
     "How the sidebar highlights the active tab: 0 automatic (white in light "
     "mode, translucent in dark mode), 1 soft (translucent), 2 solid (white "
     "with dark text)."},
    {compass::prefs::kFolderStyle, Type::INTEGER, false,
     "How the sidebar shows folders: 0 plain, 1 guide line (a line in the "
     "folder's color beside its tabs), 2 cards (each folder on a card tinted "
     "with its color)."},
    {compass::prefs::kShowReaderButton, Type::BOOLEAN, false,
     "Show the Reader button in the sidebar's address on articles; Reader "
     "is always in the site information popup too."},
    {compass::prefs::kShowToolbar, Type::BOOLEAN, false,
     "Show the toolbar (back, forward, address field, extensions, menu) "
     "across the top beside the sidebar, as in Chrome, instead of in the "
     "sidebar's header."},
    {compass::prefs::kSidebarOnRight, Type::BOOLEAN, false,
     "Show the sidebar on the window's right instead of its left; the side "
     "panel (AI chat, extensions) moves to the left."},
    {compass::prefs::kSidebarHoverReveal, Type::INTEGER, false,
     "How soon a collapsed sidebar opens when the pointer rests on it: 0 "
     "the default wait, 1 fast, 2 instant."},
    {compass::prefs::kFavoritesPerRow, Type::INTEGER, false,
     "How many favorites share a row in the sidebar: 0 as many as fit, or "
     "2, 3 or 4."},
    {compass::prefs::kCompactToolbar, Type::BOOLEAN, false,
     "With the toolbar shown: a shorter toolbar, with smaller buttons and "
     "address field."},
    {compass::prefs::kToolbarColor, Type::INTEGER, false,
     "With the toolbar shown, its color: 0 the space's, 1 the page's."},
    {compass::prefs::kToolbarSiteNameOnly, Type::BOOLEAN, false,
     "With the toolbar shown, the address field shows only the site's name; "
     "clicking it shows the whole address."},
    {compass::prefs::kToolbarCenterAddress, Type::BOOLEAN, false,
     "With the toolbar shown, the address is in the middle of its field "
     "instead of at its start."},
    {compass::prefs::kIncognitoWindows, Type::INTEGER, false,
     "What New Incognito Window does with an incognito window open: 0 "
     "brings that window forward with a new tab, 1 opens a separate one "
     "with its own tabs."},
    {compass::prefs::kTabsFromPage, Type::INTEGER, false,
     "Where a Today page's background links go: 0 under it in a tab tree, "
     "1 beside it in a flat list."},
    {compass::prefs::kPeekRememberBounds, Type::BOOLEAN, false,
     "Peek opens with the size and position the last one was given; off, "
     "always centered over the page."},
    {compass::prefs::kLittleWindowRememberBounds, Type::BOOLEAN, false,
     "Little windows (links from other apps) open with the size and position "
     "the last one was given; off, always centered."},
    {compass::prefs::kPinnedLinksInNewTab, Type::BOOLEAN, false,
     "Links to other sites clicked in a pinned tab or favorite open a new "
     "tab, and the pinned one stays on its site."},
    {compass::prefs::kCommandBarCentering, Type::INTEGER, false,
     "What the command bar is centered on: 0 the page beside the sidebar, 1 "
     "the whole window."},
    {compass::prefs::kCommandBarCompact, Type::BOOLEAN, false,
     "Compact command bar: a shorter field and denser result rows."},
    {compass::prefs::kNewTabOpensTab, Type::BOOLEAN, false,
     "New Tab opens a tab, a New Tab entry showing the start page, instead "
     "of only the command bar (a tab opens once a result is picked)."},
    {compass::prefs::kNewTabPage, Type::INTEGER, false,
     "With New Tab opening a tab, what the start page is: 0 the empty page, "
     "1 the user's picture (chosen in Settings), 2 a website "
     "(compass.new_tab.url), 3 an extension's new tab page "
     "(compass.new_tab.extension)."},
    {compass::prefs::kNewTabURL, Type::STRING, false,
     "The website new tabs load when the start page is a website "
     "(compass.new_tab.page 2): an http(s) URL."},
    {compass::prefs::kNewTabExtension, Type::STRING, false,
     "The ID of the extension whose new tab page new tabs show when the start "
     "page is an extension's (compass.new_tab.page 3)."},
    {compass::prefs::kNewTabImage, Type::STRING, false,
     "The start page's picture, a file in the profile's folder; set by "
     "choosing one in Settings, read only."},
    {compass::prefs::kRemoveTrackingFromCopiedLinks, Type::BOOLEAN, false,
     "Leave tracking parameters out of copied links."},
    {compass::prefs::kDownloadsOpenOnHover, Type::BOOLEAN, false,
     "Resting the pointer on the downloads button opens the downloads "
     "list, so a file can be dragged out without a click."},
    {compass::prefs::kBangsEnabled, Type::BOOLEAN, false,
     "Bangs: \"!yt cats\" (or \"cats !yt\") in the command bar or the "
     "address field searches that site; site search shortcuts work as "
     "\"!shortcut\" too."},
    {compass::prefs::kDarkModeAllSites, Type::INTEGER, false,
     "Dark mode for websites: 0, only the sites picked in site information; "
     "1, every site while Compass is dark; 2, every site."},
    {compass::prefs::kSiteSearchEnabled, Type::BOOLEAN, false,
     "Typing a site's name in the command bar and pressing Tab searches "
     "that site; sites searched before count too, while in history."},
    {compass::prefs::kHistoryKeepDays, Type::INTEGER, false,
     "How many days history keeps visits: 90 (the default), 365, or 0 to "
     "keep them all."},
    // Tabs & Links › Tabs has them too (docs/design/settings-window.md).
    {compass::prefs::kTabPreviewsEnabled, Type::BOOLEAN, false,
     "Sidebar hover cards show plugins' tab previews."},
    {compass::prefs::kCtrlTabRecent, Type::BOOLEAN, false,
     "Ctrl+Tab goes through tabs in recently used order (off: sidebar "
     "order)."},
    {compass::prefs::kBrowserShortcutsFirst, Type::BOOLEAN, false,
     "The browser's listed shortcuts (sidebar, copy link, find, ...) run "
     "before sites that use the same keys (off: sites have them first).",
     false, /*ai_only=*/true},
    // Privacy › Help improve Compass: the daily anonymous ping
    // (docs/design/analytics.md). Only the user turns it on.
    {compass::reports::prefs::kAnalyticsEnabled, Type::BOOLEAN, true,
     "Send anonymous daily usage counts (off by default).", true},
    // The ad blocker's switch (Privacy), for every profile.
    {compass::adblock::prefs::kEnabled, Type::BOOLEAN, true,
     "Block ads and trackers (every profile)."},
    // Advanced.
    {::performance_manager::user_tuning::prefs::kMemorySaverModeState,
     Type::INTEGER, true,
     "Hibernate inactive tabs (Memory Saver): 0 never, 2 on (when: "
     "compass.tabs.hibernate_after_minutes)."},
    {compass::kHibernateAfterMinutes, Type::INTEGER, true,
     "With Memory Saver on, minutes a tab stays out of sight before it "
     "hibernates (1–1440), or 0 for automatically (after a few hours)."},
    {compass::kKeepPinnedTabsActive, Type::BOOLEAN, true,
     "Pinned tabs and favorites never hibernate on their own."},
    {::performance_manager::user_tuning::prefs::kBatterySaverModeState,
     Type::INTEGER, true,
     "Energy Saver: 0 off, 1 when unplugged and low, 2 when unplugged, 3 "
     "always."},
    {::prefs::kLiveCaptionEnabled, Type::BOOLEAN, false,
     "Live Caption for media audio."},
    {::prefs::kAccessibilityFocusHighlightEnabled, Type::BOOLEAN, false,
     "Highlight the focused element."},
    {::prefs::kCaretBrowsingEnabled, Type::BOOLEAN, false,
     "Navigate pages with a text cursor."},
    {updates::kUpdateChannelPref, Type::STRING, true,
     "Update channel: \"stable\", \"beta\" or \"canary\".", true},
    {updates::kUpdateSidebarNoticePref, Type::BOOLEAN, true,
     "Show a notice in the sidebar when an update is ready."},
    // Privacy › Clear browsing data: the choices, kept for next time.
    {::browsing_data::prefs::kDeleteTimePeriod, Type::INTEGER, false,
     "Clear browsing data: the time range chosen last.", true},
    {::browsing_data::prefs::kDeleteBrowsingHistory, Type::BOOLEAN, false,
     "Clear browsing data: history is checked.", true},
    {::browsing_data::prefs::kDeleteDownloadHistory, Type::BOOLEAN, false,
     "Clear browsing data: download history is checked.", true},
    {::browsing_data::prefs::kDeleteCookies, Type::BOOLEAN, false,
     "Clear browsing data: cookies are checked.", true},
    {::browsing_data::prefs::kDeleteCache, Type::BOOLEAN, false,
     "Clear browsing data: cache is checked.", true},
    {::browsing_data::prefs::kDeletePasswords, Type::BOOLEAN, false,
     "Clear browsing data: passwords are checked.", true},
    {::browsing_data::prefs::kDeleteFormData, Type::BOOLEAN, false,
     "Clear browsing data: autofill data is checked.", true},
    {::browsing_data::prefs::kDeleteSiteSettings, Type::BOOLEAN, false,
     "Clear browsing data: site settings are checked.", true},
    // Claude in the sidebar (docs/design/ai-sidebar.md): its features, not
    // its permissions.
    {claude::prefs::kNameLinkFolders, Type::BOOLEAN, false,
     "Claude names link folders.", false, /*ai_only=*/true},
    {claude::prefs::kTidyToday, Type::BOOLEAN, false,
     "Today's header and the command bar offer Tidy (Claude groups Today's "
     "entries).",
     false, /*ai_only=*/true},
    {claude::prefs::kShortTabTitles, Type::BOOLEAN, false,
     "The sidebar shows Claude's shorter titles for long tab titles.", false,
     /*ai_only=*/true},
    {claude::prefs::kCommandBarAsk, Type::BOOLEAN, false,
     "Questions typed in the command bar get an Ask Claude row.", false,
     /*ai_only=*/true},
};

}  // namespace

base::span<const CatalogPref> Catalog() {
  return kCatalog;
}

const CatalogPref* FindPref(std::string_view name) {
  for (const CatalogPref& pref : kCatalog) {
    if (name == pref.name) {
      return &pref;
    }
  }
  return nullptr;
}

bool IsValidValue(std::string_view name, const base::Value& value) {
  if (name == compass::prefs::kUserName) {
    return base::UTF8ToUTF16(value.GetString()).size() <=
           compass::prefs::kMaxUserNameLength;
  }
  if (name == compass::prefs::kCardHue) {
    return value.GetInt() >= 0 && value.GetInt() <= compass::prefs::kMaxCardHue;
  }
  if (name == updates::kUpdateChannelPref) {
    const std::string& channel = value.GetString();
    return channel == updates::kChannelStable ||
           channel == updates::kChannelBeta ||
           channel == updates::kChannelCanary;
  }
  if (name ==
      ::performance_manager::user_tuning::prefs::kMemorySaverModeState) {
    // Off or on (the middle value is deprecated).
    return value.GetInt() == 0 || value.GetInt() == 2;
  }
  if (name == compass::kHibernateAfterMinutes) {
    return value.GetInt() >= 0 &&
           value.GetInt() <= compass::kMaxHibernateAfterMinutes;
  }
  if (name ==
      ::performance_manager::user_tuning::prefs::kBatterySaverModeState) {
    return value.GetInt() >= 0 && value.GetInt() <= 3;
  }
  if (name == ::prefs::kCookieControlsMode) {
    return value.GetInt() >= 0 && value.GetInt() <= 2;
  }
  if (name == compass::prefs::kDarkModeAllSites) {
    return compass::dark_mode::IsValidAllSites(value.GetInt());
  }
  if (name == compass::prefs::kHistoryKeepDays) {
    // compass::history::IsValidKeepDays().
    return value.GetInt() == 0 || value.GetInt() == 90 ||
           value.GetInt() == 365;
  }
  if (name == compass::prefs::kNewTabPage) {
    return value.GetInt() >= 0 && value.GetInt() <= 3;
  }
  if (name == compass::prefs::kActiveTabLook ||
      name == compass::prefs::kFolderStyle ||
      name == compass::prefs::kSidebarHoverReveal) {
    return value.GetInt() >= 0 && value.GetInt() <= 2;
  }
  if (name == compass::prefs::kFavoritesPerRow) {
    return value.GetInt() == 0 ||
           (value.GetInt() >= 2 && value.GetInt() <= 4);
  }
  if (name == compass::prefs::kTabsFromPage ||
      name == compass::prefs::kIncognitoWindows ||
      name == compass::prefs::kToolbarColor) {
    return value.GetInt() == 0 || value.GetInt() == 1;
  }
  if (name == compass::prefs::kFrameWidth) {
    return SanitizeContentFrameInset(value.GetInt()) == value.GetInt();
  }
  if (name == compass::prefs::kNewTabExtension) {
    return value.GetString().empty() ||
           crx_file::id_util::IdIsValid(value.GetString());
  }
  if (name == compass::prefs::kNewTabURL) {
    return value.GetString().empty() ||
           FixupNewTabURL(value.GetString()).has_value();
  }
  if (name == ::prefs::kDnsOverHttpsMode) {
    // Only on (automatic) or off; a custom provider is upstream's to set.
    return value.GetString() == "off" || value.GetString() == "automatic";
  }
  return true;
}

bool IsReadOnly(std::string_view name) {
  // The start page's picture: chosen with a file picker, which copies it in.
  // The first use: recorded once (compass::EnsureFirstUseTime()).
  return name == ::prefs::kSafeBrowsingEnabled ||
         name == compass::prefs::kNewTabImage ||
         name == compass::prefs::kFirstUseTime;
}

PrefService* ServiceFor(const CatalogPref& pref, Profile* profile) {
  return pref.local_state ? g_browser_process->local_state()
                          : profile->GetPrefs();
}

void SetPref(const CatalogPref& pref, Profile* profile, base::Value value) {
  PrefService* service = ServiceFor(pref, profile);
  if (std::string_view(pref.name) == compass::prefs::kUserName &&
      value.is_string()) {
    compass::SetUserName(*service, value.GetString());
    return;
  }
  if (std::string_view(pref.name) == compass::prefs::kCardHue &&
      value.is_int()) {
    compass::SetCardHue(*service, value.GetInt());
    return;
  }
  service->Set(pref.name, std::move(value));
}

}  // namespace compass::settings
