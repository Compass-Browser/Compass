# Analytics, feedback and crash reports

Status: desktop (Mac, Windows, Linux), iOS and Android. The server is
its own repository, [Compass-Browser/compass-reports](https://github.com/Compass-Browser/compass-reports).

## Goal

Know which features get used and how stable each release is, and let
people report bugs and ideas from inside the browser, without tracking
anyone. Decisions:

- **Nothing is on by default.** Analytics is a switch the user turns on in
  the welcome flow or Settings. Feedback and crash reports are sent only
  when the user presses Send, each time.
- **No identifiers.** No install, device or user ID, no cookie, no account.
  A ping can't be linked to the same install's ping of the day before.
- **Fixed list.** `components/compass_reports/schema/v1.json` is everything
  an app may send. The server has the same file and refuses anything else.
  The two copies are compared in the server's CI.
- **Shown before sent.** "See what's sent" shows the exact report: the next
  ping in the welcome step and in Settings (with the last one sent), and
  the feedback or crash report in its form.

## What is sent

| Report | When | What |
|---|---|---|
| Ping | Once a UTC day at most, 2 to 10 minutes after launch then checked hourly, while analytics is on | Platform, OS major version, Compass version and channel, UI language; spaces, profiles and boosts on now; how many times Peek, the command bar, the AI sidebar, a split view and Little Window were opened and pages translated; sync, ad blocker and default browser on or off; how many crashes |
| Feedback | The user presses Send | Bug or idea, their text, an email only if they typed one, the same client fields; a picture of the active tab and system info (architecture, memory, GPU name, display and extension counts) only if ticked |
| Crash | The user ticks a crash in the prompt and presses Send | The minidump, the crashed process's type, an optional note, the client fields |

A ping that fails is that day's: it isn't retried, and the counts start
over. Turning analytics off clears what was counted and the last ping kept
for Settings.

## The server

`metrics.compassbrowser.org`, a Cloudflare Worker (compass-reports'
README). Pings become one Analytics Engine data point each. Feedback and
crash reports are stored privately (D1, R2) and read in a dashboard behind
Cloudflare Access. From there, one at a time, "Publish to GitHub" turns a
report into an issue on this repo after its text is reviewed; dumps are
never published. Feedback is deleted after 180 days, crash reports after
90. The Worker doesn't read addresses or Cloudflare's location data, and
its logs are off. Feedback and crash reports carry a proof of work
(`SolveChallenge()`, about 2^18 hashes) in place of IP-based rate limits.
The server's build is reproducible and attested; see its README for what
that proves.

## Desktop

- **Shared code:** `components/compass_reports/`: the report format and
  its checks against the schema (`report_format.h`), the uploader (no
  cookies or cache; `report_uploader.h`), the daily schedule
  (`analytics.h`), and the Local State prefs and counting
  (`analytics_prefs.h`): `compass.analytics.enabled` (off),
  `compass.analytics.asked`, `.counts`, `.crashes`, `.last_day`,
  `.last_ping`, and `compass.crash_reports.checked_time`.
- **Browser:** `browser/ui/reports/`. `ReportsService` gives the client
  fields (Compass's version and update channel; "dev" and Chromium's
  version in dev builds) and the current states, and starts the schedule
  at the first window (`onboarding::MaybeOpenOnboarding()`).
  `CountFeatureUse()` is the one line at each feature: `Peek::Show()`,
  `CommandBar::Show()`, `ClaudePanel::Show()`, the user's splits (sidebar
  drag and drop, Peek's split), `CreateEmptyLittleWindow()`, and
  `TranslationTabState` when a page becomes translated.
- **Asking:** the welcome flow has a "Help improve Compass" step after Ad
  blocking, its switch off (`welcome.mojom` `SetAnalyticsEnabled()`,
  `GetAnalyticsPreview()`). Skip setup before that step shows it first,
  with Done, so the question is never skipped (`onSkipSetupClick_()`).
  Closing the welcome dialog any way sets `compass.analytics.asked`. An install from before the step, never asked,
  gets compass://welcome/?analytics at its first window: that step alone,
  with Done. Not in the run that updated it (What's new's,
  `WhatsNew::UpdatedThisRun()`), and not with `--no-first-run`, which
  browser tests and automation pass (`SetStartupQuestionsForTesting()`).
- **Settings:** Privacy › Help improve Compass: the switch (the settings
  catalog's `compass.analytics.enabled`), "See what's sent" (the next and
  last pings, `GetAnalyticsPreview()`), and Send feedback….
- **Feedback:** compass://compass-feedback in a dialog over the newest normal
  window (`ShowFeedbackDialog()`), which captures its active tab first
  (JPEG, at most 1600 px). Bug or idea, text, optional email, then the
  picture and system info, both unticked; "See what's sent" follows the
  form. Opened from Settings for now: upstream's Help menu item and the
  app menu's are compiled out without Chrome branding, and adding Compass's
  means patching them.
- **Crashes:** Crashpad writes a minidump for every crash and, without an
  upload URL, never sends it. At the first window, crashes since
  `compass.crash_reports.checked_time` (the first look only records the
  time) are counted for the ping and, if any, compass://compass-feedback/?crashes
  lists up to five, newest first, with the crashed process (the dump's
  `ptype` annotation), each unticked. Send sends the ticked ones, each
  with the optional note. No "always send". Symbolication uses the
  release's symbols (`tools/compass release`).

## iOS

`ios/CompassKit/Sources/CompassReports/` with the same schema and
endpoints; the welcome step and the once-only question, Settings, the
feedback sheet (Settings and the page menu), and crash reports from
MetricKit's `MXCrashDiagnostic`, asked about at the next launch. Skip
Setup shows the analytics step first, as on the desktop. The version is
the build number (`compass ios archive`'s date and time, like the other
platforms' versions), or the marketing version in a development build.

## Android

The same C++ (`components/compass_reports`), through a bridge, with the
shell's own UI.

- **Bridge:** `browser/android/reports_bridge.cc` and `ReportsBridge.java`
  (`//compass/browser/android:reports_bridge`): the desktop's
  `ReportsService`, crash prompt and feedback form logic, which live in
  desktop-only `browser/ui`. The client fields: Compass's version
  (`updates::CompassVersion()`, else the version the app's versionCode
  stands for, `WhatsNewModel.running`), or Chromium's version and "dev" in
  a development build. Android has no runtime channel, so a release says
  the channel it was built for: `compass_android_channel`
  (`browser/android/BUILD.gn`), which `compass play prepare --channel`
  sets (canary by default; "stable" when empty). Play promotes the same
  build from the closed alpha to the open beta to production, so a
  promoted version keeps saying the channel it first shipped on. The
  language is the application locale.
- **States:** spaces (`SpacesAndroid`), profiles, Boosts on, sync on
  (`CompassSyncServiceFactory`), the ad blocker's pref, and whether Compass
  holds the browser role (`DefaultBrowser.isDefault()`, passed at start).
- **Start:** the process's first window (`OnboardingScreen.maybeShow()`,
  from `CompassBar`) starts the schedule (`ReportsBridge.start()`).
- **Counting:** `ReportsBridge.countFeature()` in `Peek.show()` (Peek, and
  the little window's card from another app's link), `CommandBar.open()`,
  `ClaudeChat.show()` (the AI sheet), `Spaces.onSplit()` (Split With…, Add
  to Split…). Pages translated: Android translates through upstream's
  message UI, not the desktop's pill (`TranslationTabState`), so the bridge
  follows each shown tab's translate driver (`TranslationCounter`,
  `ReportsBridge.watchTranslations()` from `CompassBar`'s tab observer).
- **Asking:** the onboarding's "Help improve Compass" step after Ad blocking
  (`Onboarding.Step.ANALYTICS`), its switch off; "See what's sent" unfolds
  the next ping. Skip setup before that step shows it first, with Done
  (`Onboarding.skipSetupShows()`). Closing the onboarding any way sets
  `compass.analytics.asked`. An install that never answered (onboarding done
  before the step, or never shown) is asked once at the first window of a
  later launch: the step alone, with Done (`Onboarding.analyticsAsk()`, the
  iOS rule). Not in the launch What's new's card is new for
  (`WhatsNewModel.updated()`): that version is recorded
  (`compass_analytics_ask_deferred`), and its next launch asks. Not with
  `--no-first-run` or `--compass-no-startup-questions`.
- **Settings:** Privacy and Security › Help improve Compass: the switch,
  "See what's sent" (the next and last pings), and Send feedback….
- **Feedback:** `FeedbackSheet` and `FeedbackUi.kt`, a Compose sheet like
  the app's others, from Settings and the page menu (Send feedback…). Bug
  or idea, text (≤ 5000), optional email, then "Add a picture of this page"
  (the tab's surface as JPEG, at most 1600 px, taken as the sheet opens;
  offered only for an http(s) page, never in Incognito, and previewed when
  ticked) and "Add system info" (architecture, memory, device model, GPU,
  displays, extensions), both unticked; "See what's sent" follows the form.
  Send shows progress, then thanks or the failure.
- **Crashes:** at the process's first window (not with the onboarding or the
  question, as on the desktop), `ReportsBridge.checkCrashes()` reads
  Crashpad's database on a blocking thread (`FindCrashes()`, since
  `compass.crash_reports.checked_time`; the first look only records the
  time), counts each for the ping, and the sheet lists up to five (process
  and time), each unticked, with the note, "See what's sent" and the memory
  warning; Send is off until one is ticked, Don't send sends nothing.

## Tests

- `CompassReportFormatTest.*`: every report built fits `schema/v1.json`
  (a validator of the same subset the server uses), the features list
  matches the schema's, multipart and proof of work.
- `CompassAnalyticsTest.*`: off sends and counts nothing; once a day with
  what was counted; a failed ping isn't retried; turning off clears.
- Android: `OnboardingTest` (junit: the step's place, and the ask-once
  rule, `analyticsIsAskedOnceLater`, `analyticsAskNowRecordsTheDeferral`).
- The server's own unit and end-to-end tests (compass-reports CI).
