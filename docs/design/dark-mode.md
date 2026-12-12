# Dark mode for sites

Status: desktop (Mac, Windows, Linux), 12 December 2026. Based on Chromium
157.0.8103.51. Issue #21.

## Goal

Darken a site that has no dark theme of its own, site by site, without an
extension. Extensions that do this repaint pages with their own style sheets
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

## Darkening

Blink's auto dark mode is the web preference `force_dark_mode_enabled`.
Upstream sets it from the global `webkit.webprefs.force_dark_mode_enabled`
pref; Compass's patch of `ChromeContentBrowserClient` then calls
`compass::dark_mode::OverrideWebPreferences()`, which turns it on for a
darkened site's page, in `OverrideWebPreferences()` (a page's preferences
being computed) and `OverrideWebPreferencesAfterNavigation()` (every
navigation: a tab going to another site gets them changed). It never turns
the global setting off. Not on Android, whose night mode sets the same
preference.

Turning a site on or off (`compass::SetDarkModeForSite()`,
`browser/ui/views/dark_mode/`) updates the pref and asks every tab of the
profile for its preferences again (`WebContents::OnWebPreferencesChanged()`),
so open pages of the site change at once, without a reload.

## Where it's turned on and off

- **The site information popup**: a "Dark mode" row with a switch, for web
  pages, after development mode's (`compass::AddDarkModePageInfoRow()`,
  which upstream's `PageInfoMainView` calls; the icon is a crescent drawn
  as a vector icon in the same file).
- **The command bar**: "Dark Mode for This Site" and "Turn Off Dark Mode
  for This Site" (command-bar.md, the `dark_mode` symbol).

## Not yet

- A list of the sites in Settings, as development mode's.
- Android and iOS.
- A darker or lighter choice: Blink's algorithm has one strength.

## Tests

`DarkModeTest.*` (the list), `DarkModeBrowserTest.DarkensTheSite` (on at
once, only for the site, after navigations, off again).
