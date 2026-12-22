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
| Ping | Once a UTC day at most, 2 to 10 minutes after launch then checked hourly, while analytics is on | Platform, OS major version, Compass version and channel, UI language; spaces, profiles and boosts on now; how many times Peek, the command bar, the AI sidebar, a split view and Little Window were opened and pages translated; sync, ad blocker and default browser on or off; how many crashes. Then three groups, each only when it has something: **uses** (day counts of Reader, find in page, the Ctrl+Tab switcher, picture in picture, screenshots, text from an image, protected (DRM) media, AI chat messages, command bar answers, Tidy Today runs, AI names and shorter titles, MCP tool calls), **states** (the AI provider's kind, AI memory, MCP clients, god mode, toolbar, translucency, theme, sidebar side, auto-archive hours, link routing rules, live folders), **settings** (the settings opened, each pane shown, and the changes made in each pane; never which setting) |
| Feedback | The user presses Send | Bug or idea, their text, an email only if they typed one, the same client fields; system info (architecture, memory, GPU name, display and extension counts) unless unticked; a picture of the window (desktop) or page (phones) only if ticked, and the images they add |
| Crash | The user ticks a crash in the prompt and presses Send | The minidump, the crashed process's type, an optional note, the client fields |

**Where they're counted (desktop).** Uses: `ReaderMode::Toggle()` on
entering, `FindBar::Show()` when it wasn't showing, `TabSwitcher::Commit()`,
`PipWindows::AddWindow()` (every picture-in-picture window), the easel
capture's save and copy, text from an image once it's copied,
`WebKitCdmFactory::Create()` in the renderer for any key system but Clear
Key (through `ProtectedVideoHost.OnProtectedMediaStarted()`), the chat's
`StartTask()` (once per message the user sends), a command bar answer,
`TodayTidier::Tidy()`, a folder named and each title shortened by AI, and
MCP `tools/call` from a client (not a chat's own Claude Code). States, as
the ping is made (`ReportsService::AddMoreStates()`): the front normal
window's profile for the AI and look prefs and its space for theme and
auto-archive (appearance and archive period are per space); MCP, any
space translucent, rules and live folders over every loaded profile.
Settings: `SettingsWindowHandler`'s constructor (opens),
`PaneShown()` from the page's `showPath_()` (a pane, once per switch), and
its setters, which count a change in the pane shown; the AI pane's own
handler (`ClaudeSettingsHandler`) counts each of its setters as an AI
change. Changes made in other handlers of older sections (Boosts, links)
aren't counted.

**The server** stores each group as data points of their own (`index1`
`uses`, `states`, `settings`, `settings.2`: at most 20 doubles a point;
enums as blobs after the 5 client blobs; `ping.ts` `dataPoints()`), so a
ping is one to five of the free plan's 100,000 data points a day, which
the dashboard's warning counts.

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
  with Done, already in the run that updated it. Not with `--no-first-run`,
  which browser tests and automation pass (`SetStartupQuestionsForTesting()`).
  Turning analytics on or off anywhere also sets it (`OnEnabledChanged()`),
  so an install that chose in Settings isn't asked.
- **Settings:** Privacy › Help improve Compass: the switch (the settings
  catalog's `compass.analytics.enabled`), "See what's sent" (the next and
  last pings, `GetAnalyticsPreview()`), and Send feedback….
- **Feedback:** compass://compass-feedback in a window of its own, not
  modal (`ShowFeedbackDialog()`, `FeedbackWindow`, with the newest normal
  window's profile; asked again, the open one comes to the front; the
  crash prompt too), built as the settings window: on macOS no title bar
  of its own, the traffic lights on the page's top row
  (`feedback_window_mac.mm`), and the page's margins (app-region: drag)
  move the window; Windows and Linux keep the frame. It first pictures the whole window
  the form came from (the browser window, or the settings window from
  Settings; the key window from the Help menu), sidebar and frame
  included: a copy of the widget's layer from its own compositor, so no
  screen recording permission (JPEG, at most 1600 px). Bug or idea, text,
  optional email, then "Add a picture of this window" (unticked), up to
  four images of the user's own ("Add images…", pasted or dropped) and system info (ticked). The server keeps one picture a
  report, so the page joins them, the window's first, one under the other
  in one JPEG (`feedback/pictures.ts`: at most 1600 px a side each, without
  the files' metadata); "See what's sent" follows the form. Opened from
  Settings › Privacy, Help › Send Feedback… (macOS: first in the menu,
  `help_menu_mac.mm`, its own target) and the app menu's Send feedback…
  after About (`kSendFeedbackCommand`, `app_menu_feedback.h`): upstream's
  items are compiled out without Chrome branding, so the patches add
  Compass's.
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
feedback sheet (Settings and the page menu; the user's own images from the
photo picker, joined as on the desktop, `ReportPictures`), and crash reports from
MetricKit's `MXCrashDiagnostic`, asked about at the next launch. Skip
Setup shows the analytics step first, as on the desktop. The version is
the build number (`compass ios archive`'s date and time, like the other
platforms' versions), or the marketing version in a development build.

The ping's groups (`Analytics.Use`, `Ping.States`, `SettingsPane`), each
only when it has something, as the desktop's `BuildPing()`:

- **Uses:** Reader entered (`toggleReader()`), find in page opened
  (`findOnPage()`, when the find bar wasn't up), any video entering picture
  in picture (the AutoPiP script's `webkitpresentationmodechanged`,
  `pip`), an easel capture saved, text from an image copied, each message
  the user sends in the AI chat (`ClaudeChat.send`, not tool rounds), a
  command bar answer (`CommandBarAsker` answered), Tidy Today run, and each
  folder named (`LinkFolderNamer.onNamed`) or title shortened
  (`TabTitleShortener.onShortened`) by AI. No Ctrl+Tab switcher, MCP or
  protected media count: iOS has no switcher or MCP, and WebKit plays
  FairPlay without the app seeing it.
- **States** (`AppServices.analyticsStates()`): `ai_provider` (the
  provider's kind once it's set up, else "none"), `ai_memory`, the front
  window's space's appearance (`theme`) and archive period in hours
  (`auto_archive_hours`, 0 never), and how many link rules and live
  folders. No MCP, god mode, toolbar, translucency or sidebar side.
- **Settings:** the Settings sheet opening; a pane for each page pushed
  (Global Site Settings, Clear Browsing Data: privacy; Search Engine:
  tabs; Passwords; Translation, Development Mode, Licenses: system; AI;
  Boosts, Extensions: extensions; Archive Inactive Tabs: profiles), and
  for the main list's sections once an open as they show (general, picture
  in picture, links: tabs; Spotlight, about: system; sync: you; privacy).
  Changes: the main list's switches and pickers (`onChange`), AI's
  switches and pickers (not typed fields), Global Site Settings' switches,
  Translation's, the archive period and a link rule saved, each in its
  pane. Never which setting.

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
  Then, as the desktop's `AddMoreStates()`: the AI provider's kind (no
  Claude Code on Android) and AI memory from the front window's profile,
  theme and auto-archive hours from the space it shows
  (`ReportsBridge.windowShown()`, from `CompassBar` as a window resumes or
  switches space; else the first loaded profile and its active space), link
  routing rules and live folders over every loaded profile. MCP, god mode,
  toolbar, translucency and sidebar side don't exist there: unset.
- **Start:** the process's first window (`OnboardingScreen.maybeShow()`,
  from `CompassBar`) starts the schedule (`ReportsBridge.start()`).
- **Counting:** `ReportsBridge.countFeature()` in `Peek.show()` (Peek, and
  the little window's card from another app's link), `CommandBar.open()`,
  `ClaudeChat.show()` (the AI sheet), `Spaces.onSplit()` (Split With…, Add
  to Split…). Pages translated: Android translates through upstream's
  message UI, not the desktop's pill (`TranslationTabState`), so the bridge
  follows each shown tab's translate driver (`TranslationCounter`,
  `ReportsBridge.watchTranslations()` from `CompassBar`'s tab observer).
  Uses: `Reader.show()` (the article shown), `FindBar.show()` when it wasn't
  open, picture in picture as each window opens (`PictureInPictureActivity`
  or `DocumentPictureInPictureActivity` created, `ReportsBridge.start()`'s
  listener; a fullscreen video's turns the window, `CompassBar`'s PiP mode
  listener), `ClaudeChat.send()` (each message the user sends, queued ones
  too), `CommandBar.onAnswerDone()` with an answer, and, from the shared
  C++, Tidy Today, AI folder names and shorter titles. Not on Android: the
  Ctrl+Tab switcher, screenshots (Capture to Easel adds to a board; there's
  no screenshot tool), text from an image, MCP calls, and protected media
  (the CDM hook, `WebKitCdmFactory` and `ProtectedVideoHost`, is bound on
  macOS and Windows only).
- **Settings usage:** `CompassSettings.show()` (opens); each row that opens a
  page, screen or Chrome's settings counts its closest desktop pane
  (`CompassSettings.paneOf()`: Sync and Default browser *you*, Search
  engine and Sites in Spaces *tabs*, Passwords and Autofill *passwords*, AI
  *ai*, Extensions *extensions*, Clear data, site settings, Privacy and the
  ad blocker *privacy*, Downloads, Accessibility, Languages, More, What's
  New and Licenses *system*); its setters count a change in theirs (Little
  Window, On launch, search engine and link rules *tabs*, the sidebar
  button *design*, removing a profile *profiles*, the privacy, site and ad
  blocker pages *privacy*), and the AI sheet's settings setters
  (`ClaudeChat`) *ai* changes, but not the model, which the chat's model
  menu sets too.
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
  ticked; unticked to start), up to four images of the user's own ("Add
  images…", the system's photo picker) and "Add system info" (architecture, memory, device model, GPU,
  displays, extensions), ticked; "See what's sent" follows the form.
  Send shows progress, then thanks or the failure. The images are joined
  with the page's picture as on the desktop (`FeedbackPictures`), and go to
  `ReportsBridge.sendFeedback()` as one JPEG.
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
