# Privacy: Google services, first run, startup

Compass is a non-branded Chromium build without Google API keys
(`use_official_google_api_keys = false`, `config/args/common.gn`). That
already turns most of Google's services off. This page lists what Compass
turns off on top, what it keeps on purpose, and where each switch lives.

## No first run, no profile picker

- **First run:** `ShouldOpenFirstRun()` is false
  (`patches/chrome-browser-ui-startup-first_run_service.cc.patch`), so the
  first-run profile picker never opens. `first_run::IsChromeFirstRun()` still
  works, so the sentinel, `initial_preferences` and auto-import behave as
  upstream; Compass's own onboarding opens on it (onboarding.md). The
  macOS first-run dialog is Chrome-branded only. Linux's EULA dialog is
  too: `eula_required` is false unless the build is Google Chrome, and an
  `initial_preferences` file can still ask for it.
- **Profile picker at startup:** off by default (Local State
  `profile.picker_availability_on_startup` = 1, disabled). The
  picker's "Ask on startup" checkbox goes with it. An enterprise policy can
  still turn it on. With spaces of several profiles, startup shows the
  switcher's first space (docs/design/spaces.md, "Startup with several
  profiles"). The profile menu's "Manage profiles" still opens the picker.

## Turned off by Compass

**Field trial testing config.** A non-branded Chromium build applies
`testing/variations/fieldtrial_testing_config.json` at every start: Chromium's
experiments, Gemini among them, override the browser's defaults and
Compass's. `disable_fieldtrial_testing_config = true` (`config/args/common.gn`)
leaves features at their defaults plus Compass's overrides.

| What | Endpoint | Switch |
|---|---|---|
| Network time | `clients2.google.com/time` (plain HTTP) | feature `NetworkTimeServiceQuerying` off (`browser/feature_overrides.cc`) |
| AI Mode eligibility | `www.google.com/async/folae` | feature `AimServerEligibilityEnabled` off |
| Autofill field type predictions | `content-autofill.googleapis.com` | feature `AutofillServerCommunication` off; local heuristics stay |
| Gemini in the browser (Glic) | `gemini.google.com` | feature `Glic` off |
| Google account list at launch | `accounts.google.com/ListAccounts` | feature `AvoidAutoTriggerListAccountsOnStale` on: asked only when a Google cookie changes |
| Password leak check | `passwordsleakcheck-pa.googleapis.com` | profile pref default false (`browser/prefs/pref_defaults.cc`) |
| Error page probes | Google Public DNS, `gstatic.com/generate_204` | profile pref `alternate_error_pages.enabled` default false. Captive portal ("sign in to this Wi-Fi") hints go with it |
| URL-keyed data collection | page URLs to the search engine | never turned on automatically (`patches/components-unified_consent-unified_consent_service.cc.patch`) |
| Browser sign-in (Dice) | `accounts.google.com` | `CanEnableDiceForBuild()` is false (`patches/chrome-browser-signin-account_consistency_mode_manager.cc.patch`), even with an OAuth client from the environment: `signin.allowed` is false at every start and there's no account consistency |
| "Google services settings" in the profile menu | — | removed (`patches/chrome-browser-ui-views-profiles-profile_menu_view.cc.patch`) |
| Page translation's script and language list | `translate.googleapis.com` | Compass's own script, built in (`chromium_src/components/translate/core/browser/translate_script.cc`), and its built-in list of the languages it has models for, never fetched (`translate_language_list.cc` override; docs/design/translation.md) |
| TranslateKit and its language packs | Google's component updater | never registered (`patches/chrome-browser-component_updater-registration.cc.patch`): Compass ships its own library and installs its own packs |
| Page language detection model | Optimization Guide | not used: CLD3, built in (`chromium_src/components/translate/core/common/translate_util.cc`) |

The pref defaults only apply while the user hasn't changed the setting, and
Settings still has them.

## Already off in this build

Without Chrome branding or API keys these never run: UMA and UKM metrics,
crash report upload (dumps stay local), Domain Reliability, the variations
seed, feedback upload, HaTS surveys, the server side of Translate, the
spelling service, Optimization Guide hints and models, Privacy Sandbox APIs.
**Browser sign-in** to a Google account is off too: Dice needs Google's OAuth
client, so `signin.allowed` is forced false at every start. Signing in to
Google websites in a tab works as usual. Compass sync doesn't use a Google
account (docs/design/sync.md).

**"Google API keys are missing".** Chromium shows this bar on the first
window of every launch of a build without Google's API keys. Compass has
none on purpose, so the bar is gone
(`patches/chrome-browser-ui-startup-infobar_utils.cc.patch`).

**"Continue where you left off".** Upstream's bar offering to restore tabs at
every restart (`kSessionRestoreInfobar`) is off (`browser/feature_overrides.cc`):
Compass brings its sidebar back itself (docs/design/sidebar.md, "Today
persistence"). Not a privacy matter, listed here with the other startup bar.

## Kept on purpose

| What | Why |
|---|---|
| Chrome Web Store and extension updates (`clients2.google.com/service/update2/crx`) | Extensions, and their security fixes |
| Web push (GCM/FCM, `mtalk.google.com`) | Sites' notifications while closed. Starts only once a site or extension registers |
| Safe Browsing (`safebrowsing.googleapis.com`), desktop | Phishing and malware protection, with Compass's own key ("Safe Browsing" below) |
| Component updater (`update.googleapis.com`, `edgedl.me.gvt1.com`) | CRLSet revocations, Certificate Transparency logs, file type policies, origin trials. Not Google's subresource filter ruleset: the ad blocker's lists take its place (docs/design/ad-blocker.md) |
| The Android APK's update checks (`updates.compassbrowser.org`, downloads from GitHub) | Security fixes for copies installed from GitHub; the Google Play version has no updater. Every 4 hours at most, while in use; the user agent is only "Compass/<version> (Android)" (docs/design/updates.md) |
| Filter list downloads (`easylist.to`, `secure.fanboy.co.nz`, lists the user adds) | The ad blocker, at most once a day for each list, without cookies; none while it's off (docs/design/ad-blocker.md) |
| Translation languages (`assets.compassbrowser.org/translation/`, Compass's mirror of Firefox's models, on Cloudflare R2) | On-device page translation: a language (about 45 MB) the first time a page or a site needs it, without cookies, and only once the user agreed ("Download translation languages?", or Settings › Languages › Translation; local state `compass.translate.model_downloads_allowed`, off). The server sees the IP address and which language, never the page; translation itself runs on the device (docs/design/translation.md) |
| Google as the default search engine, with suggestions | The user's choice; any engine can be set in Settings |

## Safe Browsing

Chromium downloads Google's lists of dangerous sites and compares addresses
with them on the device. Only when one matches does it ask Google about that
entry, with the start of the address's hash, never the address. Google sees the
IP address of the list downloads, about every half hour.
This is the Standard level. Enhanced is upstream's, which also sends addresses
to Google to check; it hasn't been tested in Compass.

- **The key:** Google answers only with a valid API key, and
  `google_api_key` would turn on every other service that waits for one. So
  Compass has a key for this API alone, `compass_safe_browsing_api_key`
  (`browser/safe_browsing/`), which three overrides
  (`chromium_src/components/safe_browsing/core/browser/db/`) put in place of
  `GetAPIKey()`: the lists' downloads and the hash lookups. Nothing else that
  calls `GetAPIKey()` gets it, Safe Browsing's reports and download checks
  included.
- **Where it comes from:** not the repository; docs/building.md, "The Safe
  Browsing key". It can be read out of the app, so it's restricted to this
  API. If someone uses up its quota, make another and release.
- **A build without it** gets no lists, so it warns about nothing.
- **Android:** not covered. Chromium leaves it to Google Play services
  through a handler that isn't in its public code
  (`SafeBrowsingApiBridge.setSafeBrowsingApiHandler()`), and Compass has none.
- **To check:** `chrome://safe-browsing` shows the lists and their last update;
  `https://testsafebrowsing.appspot.com/` has pages that must be blocked.

Tests: `SafeBrowsingApiKeyTest.*`, `SafeBrowsingKeyTest` (tools).

## Analytics, feedback and crash reports (opt-in)

Compass's own reporting, all to `metrics.compassbrowser.org` and none of it
automatic (docs/design/analytics.md): a daily anonymous ping only while the
user turned it on (the welcome flow, or Privacy › Help improve Compass);
feedback only when they press Send; a crash report only for a crash they
tick at the next launch. No identifiers, no cookies, and the server keeps no
addresses. Upstream's UMA, UKM and crash upload stay off: the crash prompt
reads Crashpad's local dumps and sends the chosen one itself.

## Keeping history

Upstream deletes visits older than 90 days (`HistoryBackend::
kExpireDaysThreshold`), with no setting. Privacy › Browsing data › **Keep
history** chooses 3 months (the default, upstream's), 1 year or Forever
(Discord idea "Flag suggestions", after ungoogled-chromium's flag).

- **The pref**: `compass.history.keep_days`, per profile, not synced: 90,
  365, or 0 for no limit. The settings catalog takes only those.
- **Giving it to history**: `HistoryRetention`
  (`browser/history/history_retention.h`), a keyed service made with the
  profile (Android too), calls `HistoryService::SetExpireThreshold()`
  (patch) at start and whenever the pref changes. The backend keeps the
  threshold for `InitImpl()`, which starts the expirer with it, and hands a
  later change to the running expirer (`ExpireHistoryBackend::
  SetExpirationThreshold()`, patch) without scheduling more iterations.
- **Forever** is a 200-year threshold: older than any visit, and still a
  plain date for the expirer's queries.
- Shortening it deletes the older visits at the expirer's next iterations
  (every 30 seconds while there's more, otherwise every 5 minutes), as
  upstream's 90 days do. Lengthening it can't bring back what was already
  deleted.
- History from other devices (sync) comes in as before; the setting decides
  how long this device keeps it.

Tests: `HistoryRetentionTest.*` (the choices and thresholds),
`HistoryRetentionBrowserTest.KeepHistoryInPrivacy`.

## Checking it

Launch a fresh profile with `--log-net-log=<file>` and list the hosts. Only
the kept services' hosts should show up, plus the search engine's suggest
requests while typing in the address bar.
