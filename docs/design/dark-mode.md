# Dark mode for sites

Status: desktop (Mac, Windows, Linux), 12 December 2026. Based on Chromium
157.0.8103.51. Issue #21.

## Goal

Darken a site that has no dark theme of its own, site by site or every
site, without an extension. Extensions that do this repaint pages with their own style sheets
and get many sites wrong; Blink already has an auto dark mode (the one
behind `chrome://flags/#enable-force-dark`) that darkens while painting, and
keeps images as they are.

## The sites

`compass.dark_mode.hosts` (`browser/prefs/compass_prefs.h`): host patterns,
kept and matched as development mode keeps its own (dev-mode.md, "The
sites"): `example.com` is the site on any port and scheme, `www.` included.
Per profile, not synced.

`compass::dark_mode` (`browser/dark_mode/dark_mode.{h,cc}`): `CanEnable()`
(http and https pages), `IsEnabledFor()`, `SetEnabledFor()` (on adds the
page's host; off removes every pattern matching the page, so it's off there
afterwards even if a wider pattern had turned it on).

## All sites

General › Appearance › **Dark mode for websites**
(`compass.dark_mode.all_sites`, `dark_mode::AllSites`; on Claude's settings
catalog):

- **Only sites you choose** (0, the default): the sites above.
- **All sites when Compass is dark** (1): every web page whose preferred
  color scheme (upstream's, from the window's appearance) is dark.
- **All sites** (2): every web page.

Sites turned off in site information while every site may be darkened go in
`compass.dark_mode.excluded_hosts` (the same patterns) and are left out;
turning one on again takes it out of that list and adds it to the picked
sites, so it stays dark under any choice. Turning a site off with only the
picked sites leaves nothing out.

## Darkening

Blink's auto dark mode is the web preference `force_dark_mode_enabled`.
Upstream sets it from the global `webkit.webprefs.force_dark_mode_enabled`
pref; Compass's patch of `ChromeContentBrowserClient` then calls
`compass::dark_mode::OverrideWebPreferences()`, once the preferred color
scheme is worked out, in `OverrideWebPreferences()` (a page's preferences
being computed) and `OverrideWebPreferencesAfterNavigation()` (every
navigation: a tab going to another site gets them changed). For a darkened
page it turns auto dark mode on and sets the preferred color scheme to dark:
a site with a dark theme of its own (`prefers-color-scheme`, or
`color-scheme: dark`, which Blink then doesn't darken over) shows it, and
Blink darkens the rest. It never turns the global setting off. Android's
night mode sets the same preference; "Android" below says how they agree.

Turning a site on or off (`compass::SetDarkModeForSite()`,
`browser/ui/views/dark_mode/`) updates the pref and asks every tab of the
profile for its preferences again (`WebContents::OnWebPreferencesChanged()`),
so open pages of the site change at once, without a reload.

A change of any of the three prefs gives every page of the profile its
preferences again (`DarkModeWatcher`, a keyed service made with the
profile's first page, which finds them through their render widget hosts),
so the choice shows at once. The site information tile and the command
bar read a page's state from its preferences
(`dark_mode::IsEnabledFor(contents)`).

## Where it's turned on and off

- **The site information popup**: a tile among its actions, after Compass
  Shield (`SiteActionsView`, `kDarkModeTileElementId`). A moon turns dark
  mode on for the site, a sun turns it off; the tooltip is the command
  bar's text. It's disabled where dark mode can't apply. The icons are
  Solar's moon and sun, drawn as vector icons in `dark_mode_page_info.cc`
  (`GetDarkModeTileIcon()`). Test:
  `SidebarHeaderSiteActionsBrowserTest.DarkModeTileTogglesTheSite`.
- **The command bar**: "Dark Mode for This Site" and "Turn Off Dark Mode
  for This Site" (command-bar.md, the `dark_mode` symbol).

## Android

The same sites, prefs and code (`compass::dark_mode`), in Compass for
Android.

- **With upstream's night mode.** Upstream's Java
  (`WebContentsDarkModeController`) can darken pages by itself: a tab's
  `night_mode::WebContentsThemeClient` says whether to
  (`IsForceDarkWebContentEnabled()`), and which color scheme the window has.
  Compass's calls come right after upstream's, in the same two places, and
  pass that answer as the global setting: they only ever darken more. "While
  Compass is dark" is the scheme the theme client gave, Compass's own (the
  system's, or the Theme page's). Contents without a theme client are left
  alone.
- **One setting.** Chrome's own "Darken websites" checkbox
  (`kDarkenWebsitesCheckboxInThemesSetting`, off upstream too) is turned off
  in `browser/feature_overrides.cc`, so it can't come back with an update
  next to Compass's.
- **Settings › General › Dark Mode for Websites**: the desktop's three
  choices (`DarkSitesDialog` in `CompassSettingsUi.kt`).
- **Site Settings** (the page menu's sheet, `SiteSheet.java`): Dark Mode,
  after Ad Blocker, for the site shown. The page changes at once behind the
  sheet.
- `DarkModeBridge.java` and `browser/android/dark_mode_bridge.cc` are the
  bridge.

The lists aren't synced on any platform.

## Not yet

- A list of the sites in Settings, as development mode's.
- iOS.
- A darker or lighter choice: Blink's algorithm has one strength.

## Tests

`DarkModeTest.*` (the list, every site, left-out sites, the choices),
`DarkModeBrowserTest.DarkensTheSite` (on at once, only for the site, after
navigations, off again), `AllSites` (every site at once, the page asked for
its dark scheme, one site left out, while Compass is dark, off).
