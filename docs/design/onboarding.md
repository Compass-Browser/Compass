# First-run onboarding

Status: desktop done (Mac, Windows, Linux). Android and iOS are designed
below and not built yet.

## Goal

Compass turns off Chromium's own first run on every platform (privacy.md),
and a new user used to land in an empty window, with Spaces, sync, ad
blocking, AI and import reachable only from Settings. The onboarding is a
short card of steps shown once, on a fresh install, that sets those up or
opens the page that does.

Decisions:

- **Fresh installs only.** The trigger is the platform's own first-run
  signal; an update never shows it, so existing users need no migration.
- **Every step can be skipped**, and "Skip setup" under the card ends it.
  Finishing or skipping marks it done for good.
- **No logic of its own.** A step changes a setting the settings window
  also changes, or opens the settings window where that's done already.
- **AI is provider-neutral.** The step names no assistant; it lists the
  providers (ai-providers.md) and opens the AI section. Whole-browser
  access, MCP and God mode stay off and aren't mentioned.

## Steps

1. **Welcome:** Get started, or Skip setup.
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
  first window only, later runs, done, and the steps in the dialog).

## Android (to do)

- A screen like What's new's (`shell/OnboardingScreen.java`,
  `OnboardingUi.kt`, `OnboardingModel.kt`), shown from `CompassBar` next to
  `OnLaunch.run()` when the SharedPreferences flag
  `compass_onboarding_done` is unset and no What's new version was recorded
  yet (read before `WhatsNew.kt` records the first one).
- Default browser: the `RoleManager.ROLE_BROWSER` request from
  `CompassSettings`, moved to a helper both use. Chrome's own
  default-browser promo (`TabbedRootUiCoordinator`, from the third launch)
  goes, with a patch.
- No import step (Android has no import).

## iOS (to do)

- The decision in CompassKit (`CompassModel/Onboarding.swift`), the flag
  `OnboardingDone` in UserDefaults; fresh means What's new recorded its
  first version and `AppServices` created the default space.
- A `fullScreenCover` in `WindowRoot`, first window only, never with
  What's new; `-CompassOnboarding YES` opens it in debug builds.
- Default browser: Settings (`openSettingsURLString`); on iOS 18.2+,
  `isDefault(.webBrowser)` says when it's done already.
