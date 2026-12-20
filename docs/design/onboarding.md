# First-run onboarding

Status: done on desktop (Mac, Windows, Linux), iOS and Android.

## Goal

Compass turns off Chromium's own first run on every platform (privacy.md),
and a new user used to land in an empty window, with Spaces, sync, ad
blocking, AI and import reachable only from Settings. The onboarding is a
short card of steps shown once, on a fresh install, that sets those up or
opens the page that does.

Decisions:

- **Fresh installs only.** The trigger is the platform's own first-run
  signal; an update never shows it, so existing users need no migration.
- **Every step can be skipped**, and "Skip setup" under the card ends it,
  except that the analytics question ("Help improve Compass", its switch
  off) shows first if it hasn't yet, with Done (analytics.md). Finishing or
  skipping marks it done for good.
- **No logic of its own.** A step changes a setting the settings window
  also changes, or opens the settings window where that's done already.
- **AI is provider-neutral.** The step names no assistant; it lists the
  providers (ai-providers.md) and opens the AI section. Whole-browser
  access, MCP and God mode stay off and aren't mentioned.

## Steps

1. **Welcome:** the user's name ("Your name", below), then Get started, or
   Skip setup.
2. **Import** (desktop): only when Arc or another browser has something to
   import (`arc::HasImportSources()`, arc-import.md, browser-import.md).
   Opens compass://settings/importArc.
3. **Default browser:** says so when Compass is the default; otherwise a
   button asks the system (`shell_integration::DefaultBrowserWorker`, as the
   settings window does). Left out when the system or a policy won't let
   Compass be the default.
4. **Your first space:** renames the window's space and picks its color
   from the space menu's palette (`RenameSpace()`, `SetSpaceColor()` in
   `space_mojo.h`).
5. **Sync:** opens compass://settings/sync, which starts a chain or joins one
   (sync.md).
6. **Ad blocking:** the `compass.adblock.enabled` switch, on by default
   (ad-blocker.md).
7. **AI:** opens the settings window's AI pane (the `claude` sub-page).
8. **Done:** Start browsing.

Import, sync and AI say Skip until their page was opened, then Continue.

### Your name

The first step asks the user's name (desktop). Moving on with one saves it
(`welcome.mojom` `SetUserName()`): Local State's `compass.user_name`, with
when (`compass.user_name_time`, `compass::SetUserName()`), and the window's
profile takes it as its name (`profiles::UpdateProfileName()`). Settings ›
You's card shows it, the profile's name until there is one, and edits it in
place (the settings catalog's `compass.user_name`, whose writes go through
`settings::SetPref()`, so they're timed too); that changes only the name,
not the profile's.

The first window also records when Compass was first used
(`compass.first_use_time`, `EnsureFirstUseTime()`), for anniversaries
later: installs from before it take their install date (metrics'
`uninstall_metrics.installation_date2`).

Both sync with every profile's account (`CompassUser`, sync.md): the later
name wins, and the earliest first use, so a new device keeps the original
date.

## Desktop

- **Page:** compass://welcome (`browser/ui/webui/welcome/`,
  `resources/sidebar/welcome/`), in the sidebar's pak and What's new's look
  (whats-new.md). Upstream's own welcome page is gone from Chromium.
- **Trigger:** `onboarding::MaybeOpenOnboarding()`
  (`browser/ui/onboarding/onboarding.cc`), posted by `CompassSidebarView`
  once a window is built. The process's first normal window decides: on
  `first_run::IsChromeFirstRun()`, unless the Local State pref
  `compass.onboarding.done` is set, it opens compass://welcome in a dialog
  over that window, modal to it (`chrome::ShowWebDialog()`, no title bar).
  The settings window the import, sync and AI steps open is a window of its
  own, so the dialog stays where it was. It took the place of the import
  offer the first run used to open (arc-import.md, "First run").
- **Done:** closing the dialog marks `compass.onboarding.done`, however it
  closes: the page's Finish() (Start browsing, or Skip setup) closes it,
  and so does Escape.
- **Trying it:** `--compass-force-onboarding` opens it over the first
  window of any run.
- **Tests:** `browser/ui/onboarding/onboarding_browsertest.cc` (first run,
  first window only, later runs, done, and the steps in the dialog, the
  name included); `CompassPrefsTest.UserNameAndFirstUse`;
  `CompassSpacesSyncBridgeTest.UserSyncs`; the You card's name in
  `SettingsWindowBrowserTest.SubpageRows`.

## Android

- **Decision:** `Onboarding.shows()` (`shell/Onboarding.kt`, with the
  steps' order and "Step n of m"). Fresh means the package was never
  updated (its `firstInstallTime` is its `lastUpdateTime`) and no What's
  new version was recorded before this launch (`WhatsNewModel.seenAtLaunch`).
  The SharedPreferences flag `compass_onboarding_done` stops it for good.
- **Screen:** `shell/OnboardingScreen.java` and `OnboardingUi.kt`, a Compose
  card over the space's tint in Chrome's coordinator, as What's new's.
  `CompassBar` makes it with each window; the process's first window shows
  it, in place of On Launch's sidebar (a sheet in its own window, which
  would be over it).
- **Steps:** as the desktop's (Help improve Compass after Ad blocking,
  analytics.md), without import (Android has none). Default
  browser asks Android for the browser role, or opens Default apps when it
  won't ask (`DefaultBrowser.java`, which Settings → Default Browser uses
  too). The space step renames the window's space on leaving the step
  (`editSpace()`, keeping its emoji), and sets a palette color and one of
  the desktop's symbols at once. Sync opens the Sync screen and AI the AI
  sheet, over the card; the sync step says so once sync is on. Ad blocking
  is the ad blocker's switch (`AdBlockBridge`). Help improve Compass is
  the analytics switch, off (`ReportsBridge`), with "See what's sent".
- **Done:** Start browsing, Skip setup, or Back on the first step. Any of
  them also sets `compass.analytics.asked`.
- **Analytics alone:** an install that was never asked gets the analytics
  step on its own at the first window of a later launch (no Back, Skip setup
  or "Step n of m"; Done), not in the launch What's new's card is new for,
  nor with `--no-first-run` or `--compass-no-startup-questions`
  (`Onboarding.analyticsAsk()`; analytics.md, "Android").
- **Trying it:** `--compass-force-onboarding` in Chrome's command-line file
  (`/data/local/tmp/chrome-command-line` on a debuggable device), as on
  the desktop.
- **Tests:** `junit/.../OnboardingTest.java` (when it shows, the steps, the
  analytics question once).
- **Chrome's promos:** its own default-browser dialog (from the third
  launch) and message banner never show: a patch to
  `DefaultBrowserPromoUtils` turns them off (patches/README.md).

## iOS

- **Decision:** `Onboarding.shows()` in CompassKit
  (`CompassModel/Onboarding.swift`, with the steps' order and "Step n of
  m"). Fresh means no What's new version was recorded before this launch
  (`WhatsNewModel.seenAtLaunch`) and the sidebar was empty, so `AppServices`
  made the first space (not when a debug flag such as -CompassFreshStore or
  -CompassDemo emptied it). The UserDefaults flag `OnboardingDone` stops it
  for good.
- **View:** `App/Views/OnboardingView.swift`, a `fullScreenCover` from
  `RootView`, over the space's tint. `WindowRoot` gives it to the first
  window of the launch only (`AppServices.takeOnboarding()`), never with
  What's new.
- **Steps:** as the desktop's, without import. Default browser opens Settings ›
  Apps › Default Apps on iOS 18.3+ (`openDefaultApplicationsSettingsURLString`),
  else the app's page in Settings (`openSettingsURLString`), where Default
  Browser App is (the simulator's unsigned build has no `web-browser`
  entitlement, and both links land on Settings' main page there); on iOS 18.2+ `UIApplication.isDefault(.webBrowser)`
  says when that's done (asked when the step shows and on coming back,
  since iOS rate-limits it). The space step renames the window's space on
  leaving the step, and sets a palette color and an icon at once
  (`SpaceStore.setIcon()`): the desktop's 28 symbols of old in a row
  (`SpaceIcon.quickGlyphs`), and a glyph button that opens every space
  glyph, searchable (`SpaceGlyphPicker`, ios.md, "Space icons"). Sync
  opens Settings scrolled to Sync (`SettingsView(scrollTo: "sync")`), and
  says so when sync is on already; AI opens Settings › AI; ad blocking is
  Global Site Settings' Block Ads and Trackers (`SiteSettings`, `.blockAds`).
- **Done:** `AppServices.finishOnboarding()`, from Start Browsing or Skip
  Setup, and when the cover goes away any other way.
- **Trying it:** `-CompassOnboarding YES` (debug builds) on any launch,
  with `-CompassOnboardingStep <step>` to open on one (`space`, `ai`…).
- **Tests:** `CompassModelTests/OnboardingTests.swift`, and `setIcon` in
  `SpaceStoreTests`.
