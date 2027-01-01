// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_PREFS_COMPASS_PREFS_H_
#define COMPASS_BROWSER_PREFS_COMPASS_PREFS_H_

#include <stddef.h>

#include <string>

class PrefRegistrySimple;
class PrefService;

namespace compass {

namespace prefs {

inline constexpr char kAppIcon[] = "compass.app_icon";
inline constexpr char kAppIconPreferGlass[] = "compass.app_icon_prefer_glass";

// Local State: the user's name, which the welcome page asks for (and gives
// the first profile) and Settings › You's card shows (docs/design/
// onboarding.md). Empty until then: the card shows the profile's name.
inline constexpr char kUserName[] = "compass.user_name";
// The longest name it takes, in characters.
inline constexpr size_t kMaxUserNameLength = 100;
// When it was set (a time): of two devices' names, the later wins (sync's
// CompassUser).
inline constexpr char kUserNameTime[] = "compass.user_name_time";
// Local State: when Compass was first used (a time), for anniversaries;
// the earliest of the account's devices once they sync. Set at the first
// window (EnsureFirstUseTime()).
inline constexpr char kFirstUseTime[] = "compass.first_use_time";
// Local State: the hue (0 to 359) of Settings › You's card's colors, which
// it picks at random the first time it shows and again when the user
// shuffles them; -1 until then. Synced as kUserName is: the later wins.
inline constexpr char kCardHue[] = "compass.card_hue";
inline constexpr int kMaxCardHue = 359;
// When it was set (a time).
inline constexpr char kCardHueTime[] = "compass.card_hue_time";

// A profile imported from Arc: Arc's profile folder it came from ("Default",
// "Profile 1", ...). Written with the copied preferences, before the profile
// first loads (docs/design/arc-import.md).
inline constexpr char kArcImportProfileDir[] =
    "compass.arc_import.profile_dir";

// The Arc space IDs imported into this profile, so importing again only
// offers Arc's newer spaces (docs/design/arc-import.md, "Importing again").
inline constexpr char kArcImportSpaces[] = "compass.arc_import.spaces";

// A profile copied from another Chromium-based browser's profile: its ID
// ("chrome:Default", browser_import::SourceProfile::id). Written with the
// copied preferences, before the profile first loads
// (docs/design/browser-import.md, "As a profile").
inline constexpr char kBrowserImportProfile[] =
    "compass.browser_import.profile";

// Whether a playing video (or a call) goes into picture-in-picture when its
// window is covered or minimized, or Compass is left for another app, as it
// does when its tab is left (docs/design/picture-in-picture.md). Default on.
inline constexpr char kPipOnLeavingWindow[] = "compass.pip.on_leaving_window";

// Whether protected video on the sites that need FairPlay plays with
// WebKit, presenting as Safari (docs/design/webkit-player.md). macOS, with
// the CompassWebKitPlayer feature. Default on; the way out if a site breaks.
inline constexpr char kWebKitPlayerEnabled[] = "compass.webkit_player.enabled";

// Per-site choices of "Play protected video with WebKit" (the site
// information popup's switch), by registrable domain ("netflix.com"): true
// for a site that isn't built in, false for one that is. Sites not here
// follow the built-in list (webkit_player_pref.h).
inline constexpr char kWebKitPlayerSites[] = "compass.webkit_player.sites";

// Sites moved to the WebKit player on their own: a Widevine session there
// failed (licence refused, keys restricted, no licence within 10 seconds),
// by registrable domain, each with the failure (webkit_player_pref.h,
// MoveToWebKitPlayerAfterWidevineFailure()). The user's switch
// (kWebKitPlayerSites) wins over them.
inline constexpr char kWebKitPlayerAutoSites[] =
    "compass.webkit_player.auto_sites";

// Windows, with the Widevine helper (docs/design/widevine-helper.md): what
// the first protected player on each of its sites had, by registrable
// domain: "audio", which stays in the helper, or "video", which it can't
// show (webkit_player_pref.h, LeaveWidevineHelperForVideo()).
inline constexpr char kWidevineHelperSites[] =
    "compass.webkit_player.helper_sites";
// Local State: the user agreed to download the helper, and the version
// installed, if any (media/webkit/browser/widevine_helper_installer.h).
inline constexpr char kWidevineHelperAllowed[] =
    "compass.widevine_helper.allowed";
inline constexpr char kWidevineHelperVersion[] =
    "compass.widevine_helper.version";

// Whether copying the page's link (Copy URL, the sidebar's Copy Link, and
// Android's Copy URL) leaves out tracking parameters
// (compass::RemoveTrackingParams(); docs/design/shortcuts.md "Clean
// links"). Default on.
inline constexpr char kRemoveTrackingFromCopiedLinks[] =
    "compass.copy.remove_tracking";

// How many days history keeps a visit before deleting it (Privacy › Keep
// history; compass/browser/history/history_retention.h): 90 (upstream's,
// the default), 365, or 0 for as long as the history is there. Not synced:
// each device keeps its own.
inline constexpr char kHistoryKeepDays[] = "compass.history.keep_days";

// Bangs in the command bar and the address field ("!yt cats";
// compass::bangs::kEnabledPref, compass/components/omnibox/bangs.h).
// Default on.
inline constexpr char kBangsEnabled[] = "compass.search.bangs";

// Typing a site's name and pressing Tab in the command bar searches that
// site (compass::site_search::kEnabledPref, docs/design/command-bar.md,
// "Searching a site"). Default on.
inline constexpr char kSiteSearchEnabled[] = "compass.search.site_scopes";

// The sites whose pages Blink darkens (docs/design/dark-mode.md, #21): host
// patterns, as kDevModeHosts keeps them. Not synced.
inline constexpr char kDarkModeHosts[] = "compass.dark_mode.hosts";

// Darkening every site (docs/design/dark-mode.md, "All sites"): 0, only the
// sites in kDarkModeHosts; 1, every site while Compass is dark; 2, every
// site (compass::dark_mode::AllSites). Not synced.
inline constexpr char kDarkModeAllSites[] = "compass.dark_mode.all_sites";

// Sites left out of kDarkModeAllSites: host patterns, as kDarkModeHosts.
inline constexpr char kDarkModeExcludedHosts[] =
    "compass.dark_mode.excluded_hosts";

// Whether the profile's Boosts run on its Incognito pages too
// (docs/design/boosts.md, "In Incognito"). Default off. Not synced: what may
// see Incognito pages is chosen on each device.
inline constexpr char kBoostsInIncognito[] = "compass.boosts.in_incognito";

// Resting the pointer on the downloads button opens the downloads bubble
// (docs/design/downloads-bubble.md, "On hover", #23). Default on.
inline constexpr char kDownloadsOpenOnHover[] =
    "compass.downloads.open_on_hover";

// The sites in development mode (docs/design/dev-mode.md): host patterns
// as compass::dev_mode::NormalizeHost() writes them ("localhost",
// "example.com", "*.example.com"). Not synced: a developer's sites belong
// to the machine they work on.
inline constexpr char kDevModeHosts[] = "compass.dev_mode.hosts";
// kDevModeHosts' default: local development servers at "localhost".
// ("*.localhost" isn't a pattern BoostMatch takes, a single label being too
// wide; 127.0.0.1 is left out because the browser tests' server is there.)
inline constexpr char kDevModeDefaultHost[] = "localhost";

// Whether Ctrl+Tab goes through the window's tabs in recently used order,
// with a row of cards while Ctrl is held, as Arc does (docs/design/sidebar.md,
// "Recent tabs"); off, it's Next tab in sidebar order. Default on.
inline constexpr char kCtrlTabRecent[] = "compass.tabs.ctrl_tab_recent";

// Whether the browser's shortcuts that the shortcuts page lists run before
// the page sees the keys, so a site using the same keys (Ctrl+S in Notion
// and Figma) doesn't take them (#9; docs/design/shortcuts.md "Before the
// page"). Off, as upstream: the page has them first. Default off.
inline constexpr char kBrowserShortcutsFirst[] =
    "compass.keyboard.browser_shortcuts_first";

// Whether the sidebar header keeps the extensions and downloads out of its
// own row and shows them in the site information popup instead, as Zen
// does (docs/design/command-bar.md, "Toolbar actions in site info"). On for
// new profiles; profiles from before it existed keep the row
// (MigrateCompassProfilePrefs()).
inline constexpr char kToolbarActionsInSiteInfo[] =
    "compass.sidebar.toolbar_actions_in_site_info";

// Whether the Reader button shows in the sidebar's address pill on an
// article; off, Reader is a tile in the site information popup instead
// (docs/design/reader-mode.md, "Where Reader shows"). On by default.
inline constexpr char kShowReaderButton[] = "compass.sidebar.show_reader_button";

// The site's actions with a button in the sidebar's address pill as well as
// a tile in site information (docs/design/command-bar.md, "Address
// actions"): a list of ids (pin_tab, screenshot, share, copy_link,
// translate, shield); Reader's is kShowReaderButton. Changed with a right
// click on a tile or button.
inline constexpr char kAddressActions[] = "compass.sidebar.address_actions";

// Whether the Downloads button shows in the row under the sidebar's address
// with the pinned extensions, while site information holds the toolbar
// actions (kToolbarActionsInSiteInfo); off by default, it's then only a tile
// in site information. Changed with a right click (Pin, Unpin).
inline constexpr char kDownloadsInRow[] = "compass.sidebar.downloads_in_row";

// Smaller favorites tiles and icons in the sidebar (#35;
// docs/design/sidebar.md, "Compact favorites"). Off by default.
inline constexpr char kCompactFavorites[] =
    "compass.sidebar.compact_favorites";

// How many favorites tiles share a row in the sidebar: 0 as many as fit
// (the default), else 2, 3 or 4 (#50; docs/design/sidebar.md, "Favorites per
// row").
inline constexpr char kFavoritesPerRow[] = "compass.sidebar.favorites_per_row";
// Whether a favorite added from now on is only its space's, and each space
// shows those and the ones of every space (#77; docs/design/sidebar.md,
// "Favorites per space"). Off (the default), every space shows them all.
inline constexpr char kFavoritesPerSpace[] =
    "compass.sidebar.favorites_per_space";

// Whether the sidebar shows a player for each tab that plays media and isn't
// on screen (docs/design/sidebar.md, "Now playing"). On by default.
inline constexpr char kMiniPlayers[] = "compass.sidebar.mini_players";
// Whether those players are one line each, as tall as a tab. Off by default.
inline constexpr char kCompactMiniPlayers[] =
    "compass.sidebar.compact_mini_players";
// Whether they're at the top of the sidebar, over the favorites, instead of
// at its bottom. Off by default.
inline constexpr char kMiniPlayersOnTop[] =
    "compass.sidebar.mini_players_on_top";

// How the sidebar shows the tab or favorite the window shows (an
// ActiveTabLook; docs/design/sidebar.md, "The active tab's look").
inline constexpr char kActiveTabLook[] = "compass.sidebar.active_tab";
enum class ActiveTabLook {
  // Near-white in light mode, translucent in dark mode (the default).
  kAutomatic = 0,
  // Translucent: the space's color comes through.
  kSoft = 1,
  // White with dark text.
  kSolid = 2,
};

// How the sidebar shows folders (a FolderStyle; docs/design/sidebar.md,
// "Folder style").
inline constexpr char kFolderStyle[] = "compass.sidebar.folder_style";
enum class FolderStyle {
  // No decoration (the default).
  kPlain = 0,
  // A line in the folder's color down its tabs.
  kGuideLine = 1,
  // Each folder on a card tinted with its color.
  kCards = 2,
};

// Whether the sidebar is on the window's right instead of its left (#25;
// docs/design/window-frame.md, "Sidebar on the right"): the other side from
// the UI's leading edge, so the right in left-to-right languages. The page's
// card, the side panel and the macOS caption buttons go with it. Default off.
inline constexpr char kSidebarOnRight[] = "compass.sidebar.on_right";

// How soon a collapsed sidebar opens when the pointer rests on it (#41;
// docs/design/sidebar.md, "Opening on hover"): SidebarHoverReveal.
inline constexpr char kSidebarHoverReveal[] = "compass.sidebar.hover_reveal";
enum class SidebarHoverReveal {
  // Upstream's heuristic: after the pointer slows down inside the strip,
  // longer near its inner edge.
  kDefault = 0,
  // A shorter wait and a looser speed check.
  kFast = 1,
  // As soon as the pointer is on the strip.
  kInstant = 2,
};

// What Cmd+Shift+N (New Incognito Window) does while an incognito window
// of the profile is open (#52; docs/design/sidebar.md, "Incognito"):
// IncognitoWindows.
inline constexpr char kIncognitoWindows[] = "compass.incognito.windows";
enum class IncognitoWindows {
  // Brings the open incognito window forward, with a new tab.
  kFocusOpen = 0,
  // Opens another one, with tabs of its own: each incognito window shows a
  // space no other window shows, and the space goes with it.
  kSeparate = 1,
};

// Where a Today page's background links go (#45; docs/design/sidebar.md,
// "Tree-style tabs"): TabsFromPage.
inline constexpr char kTabsFromPage[] = "compass.tabs.from_page";
enum class TabsFromPage {
  // Under the page, in a tab tree.
  kTabTree = 0,
  // Beside it, at its level, as in Chrome and Arc.
  kFlatList = 1,
};

// Whether a click on a link to another site, in a pinned tab or favorite on
// its own site, opens a new tab instead of navigating it (#39;
// docs/design/peek.md, "Links to other sites"). Default off.
inline constexpr char kPinnedLinksInNewTab[] =
    "compass.tabs.pinned_links_in_new_tab";

// Whether Peek's card opens at the size and place it was last dragged to
// (#78; docs/design/peek.md, "Moving and resizing"), instead of centered at
// the default size. Default off.
inline constexpr char kPeekRememberBounds[] = "compass.peek.remember_bounds";
// A dictionary, where the card was put last, while that's on: "x", "y",
// "width" and "height" in the content area, in DIPs. Not a setting itself.
inline constexpr char kPeekBounds[] = "compass.peek.bounds";
// Whether a little window opens with the size and place the last one was
// given; off, centered at the default size.
inline constexpr char kLittleWindowRememberBounds[] =
    "compass.little_window.remember_bounds";
// Those bounds, on the screen in DIPs: x, y, width and height.
inline constexpr char kLittleWindowBounds[] = "compass.little_window.bounds";

// Whether the window keeps upstream's toolbar (back, forward, reload, the
// address field, extensions, the app menu) across the top beside the
// sidebar, instead of the sidebar header holding them under the pill
// (docs/design/command-bar.md, "Toolbar on top"). The sidebar header then
// keeps only its top row. Default off.
inline constexpr char kShowToolbar[] = "compass.toolbar.show";

// With the toolbar shown: a shorter toolbar, with smaller buttons and
// address field (#50; docs/design/command-bar.md, "Compact toolbar"). Default
// off.
inline constexpr char kCompactToolbar[] = "compass.toolbar.compact";

// With the toolbar shown, its color: 0 the space's (the default), 1 the
// page's, from its theme color, else its background (#50;
// docs/design/command-bar.md, "Toolbar color").
inline constexpr char kToolbarColor[] = "compass.toolbar.color";

// With the toolbar shown, its address field: only the site's name, as the
// sidebar's, instead of the whole address; and in the middle of the field
// instead of at its start (docs/design/command-bar.md, "Site name only and
// centered address"). Default off.
inline constexpr char kToolbarSiteNameOnly[] =
    "compass.toolbar.site_name_only";
inline constexpr char kToolbarCenterAddress[] =
    "compass.toolbar.center_address";

// Whether New Tab opens a tab, a "New Tab" entry in Today showing the empty
// page (and the start page set below), instead of the command bar with no tab
// until a result is picked (docs/design/command-bar.md, "Start page"). Default
// off.
inline constexpr char kNewTabOpensTab[] = "compass.new_tab.opens_tab";
// What that tab, and a window's own empty page, show while kNewTabOpensTab is
// on: NewTabPage.
inline constexpr char kNewTabPage[] = "compass.new_tab.page";
enum class NewTabPage {
  // The empty page: the space's tint.
  kEmpty = 0,
  // The empty page with kNewTabImage over it.
  kImage = 1,
  // kNewTabURL, loaded in the new tab.
  kWebsite = 2,
  // The new tab page of the extension kNewTabExtension; the empty page while
  // it's off or gone.
  kExtension = 3,
};
// The start page's picture: a file name in the profile's folder, copied there
// when picked (NewTabPage::kImage). Empty for none.
inline constexpr char kNewTabImage[] = "compass.new_tab.image";
// The website a new tab loads (NewTabPage::kWebsite).
inline constexpr char kNewTabURL[] = "compass.new_tab.url";
// The ID of the extension whose new tab page a new tab shows
// (NewTabPage::kExtension).
inline constexpr char kNewTabExtension[] = "compass.new_tab.extension";

// What the command bar centers itself on (#12; docs/design/command-bar.md,
// "Placement"): CommandBarCentering. Default the page.
inline constexpr char kCommandBarCentering[] = "compass.command_bar.centering";
// Whether the command bar is compact (#12; docs/design/command-bar.md,
// "Compact"): a shorter field and denser rows. Default off.
inline constexpr char kCommandBarCompact[] = "compass.command_bar.compact";
enum class CommandBarCentering {
  // The page, beside the sidebar.
  kPage = 0,
  // The whole window, sidebar included.
  kWindow = 1,
};

// Windows and Linux (and macOS with the sidebar on the right): whether the
// caption buttons (minimize, maximize, close) hide until
// the pointer is at the window's top edge, so the page goes up to the frame's
// top (compass::TitleBarAutoHide; docs/design/window-frame.md, "Auto-hiding
// the title bar"). Default off.
inline constexpr char kAutoHideTitleBar[] =
    "compass.window.auto_hide_title_bar";

// How far the page's card is from the window's edges, in DIP: one of
// compass::kContentFrameInsets (0, 2, 4, 8, 12; content_frame.h), others read
// as the default, 8. General › Appearance › "Page frame"
// (docs/design/window-frame.md, "Frame width").
inline constexpr char kFrameWidth[] = "compass.window.frame_width";

// Whether the page has no frame while its window is in full screen, whatever
// kFrameWidth says. General › Appearance › "No page frame in full screen"
// (docs/design/window-frame.md, "Frame width"; #40). Default off.
inline constexpr char kNoFrameInFullScreen[] =
    "compass.window.no_frame_in_full_screen";

// Whether sidebar hover cards show plugins' tab previews
// (docs/design/live-folders.md, "Tab previews"). Default on.
inline constexpr char kTabPreviewsEnabled[] = "compass.tab_previews.enabled";

// Each preview plugin's settings: {<plugin id>: {"enabled": bool, "config":
// {...}, "session_granted": bool, "session_hosts": [...]}}. Built-ins are on
// unless turned off; installed plugins are off until turned on. A session
// grant is for the related hosts it lists, so an update adding hosts asks
// again. Not synced: the grant is for this device's sessions.
inline constexpr char kTabPreviewPlugins[] = "compass.tab_previews.plugins";

// Local State: the first-run onboarding (compass://welcome,
// docs/design/onboarding.md) was finished or skipped, so it never opens
// again. Only a first run opens it at all.
inline constexpr char kOnboardingDone[] = "compass.onboarding.done";

}  // namespace prefs

// Compass's own Local State prefs that have no home of their own nearer
// upstream's registration. Called by upstream's RegisterLocalState()
// (patches/chrome-browser-prefs-browser_prefs.cc.patch).
void RegisterCompassLocalStatePrefs(PrefRegistrySimple *registry);

// Sets the user's name (kUserName, trimmed by the caller) and when
// (kUserNameTime), so sync knows which of two names is newer.
void SetUserName(PrefService& local_state, const std::string& name);

// Sets the card's hue (kCardHue, 0 to kMaxCardHue) and when (kCardHueTime).
void SetCardHue(PrefService& local_state, int hue);

// Sets kFirstUseTime if it isn't: this install's date for installs that
// predate it (the metrics' install date), else now.
void EnsureFirstUseTime(PrefService& local_state);

// Compass's own profile prefs. Called by upstream's RegisterProfilePrefs()
// (patches/chrome-browser-prefs-browser_prefs.cc.patch).
void RegisterCompassProfilePrefs(PrefRegistrySimple* registry);

// Moves Compass's profile prefs whose names changed. Called by upstream's
// MigrateObsoleteProfilePrefs() (see
// patches/chrome-browser-prefs-browser_prefs.cc.patch) as a profile loads.
void MigrateCompassProfilePrefs(PrefService* prefs);

}  // namespace compass

#endif  // COMPASS_BROWSER_PREFS_COMPASS_PREFS_H_
