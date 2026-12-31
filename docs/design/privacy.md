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
| AI Mode eligibility | `www.google.com/async/folae` | features `AimServerRequestOnStartupEnabled`, `AimServerRequestOnIdentityChangeEnabled`, `AimEligibilityServiceIdentityImprovements` and `AimUrlNavigationFetchEnabled` off, which ask; `AimServerEligibilityEnabled` off only ignores the answer |
| Autofill field type predictions | `content-autofill.googleapis.com` | feature `AutofillServerCommunication` off; local heuristics stay |
| Gemini in the browser (Glic) | `gemini.google.com` | feature `Glic` off |
| Google account list at launch | `accounts.google.com/ListAccounts` | feature `AvoidAutoTriggerListAccountsOnStale` on, and an override of `identity_manager.cc` that leaves out the question it asks at launch: asked only when a Google cookie changes |
| Standing connection to the search engine | the default engine (`www.google.com`) | feature `PreconnectToSearch` off: upstream opens one at launch and keeps it open |
| Suggestions for an empty address bar, ahead of time | the default engine (`www.google.com/complete/`) | never fetched early (override of `omnibox_field_trial.cc`): upstream does as a new tab opens, on Android at launch too |
| Large profile pictures | `www.gstatic.com/chrome/profile_avatars/` | never downloaded (override of `profile_avatar_downloader.cc`): the built-in, smaller ones are used |
| CSS descriptions in DevTools | `chrome-devtools-frontend.appspot.com` | not fetched (override of `devtools_ui_data_source.cc`). DevTools languages that aren't built in still come from there |
| Certificate sampling (SCT auditing) | `sctauditing-pa.googleapis.com` | feature `SCTAuditingHashdance` off ("Certificate Transparency" below) |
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
| Spellcheck dictionaries (`assets.compassbrowser.org/spellcheck/`, Compass's mirror of Chromium's, on Cloudflare R2) | Linux, and Windows for languages it has no dictionary for: a language's dictionary, once. macOS and Android use the system's. Before a Chromium rebase ships, `tools/spellcheck/mirror_dictionaries.py --upload` |
| Translation languages (`assets.compassbrowser.org/translation/`, Compass's mirror of Firefox's models, on Cloudflare R2) | On-device page translation: a language (about 45 MB) the first time a page or a site needs it, without cookies, and only once the user agreed ("Download translation languages?", or Settings › Languages › Translation; local state `compass.translate.model_downloads_allowed`, off). The server sees the IP address and which language, never the page; translation itself runs on the device (docs/design/translation.md) |
| The audio player (`assets.compassbrowser.org/widevine-helper/`, Cloudflare R2) | Windows on x64 PCs: the separate player for sites that refuse Compass's own Widevine (about 146 MB, and again when a new Compass needs a newer one), without cookies, and only once the user agreed ("Download the audio player this site needs?"; local state `compass.widevine_helper.allowed`, off). The server sees the IP address, never the site or what plays (docs/design/widevine-helper.md) |
| Google as the default search engine, with suggestions | The user's choice; any engine can be set in Settings |

## Safe Browsing

Chromium downloads Google's lists of dangerous sites and compares addresses
with them on the device. Only when one matches does it ask Google about that
entry, with the start of the address's hash, never the address. Google sees the
IP address of the list downloads, about every half hour.

- **No Enhanced level.** Tested in December 2026, it blocked what Standard
  does. Its real-time check never ran: it needs a list of safe sites only
  Google's own builds download (`UrlHighConfidenceAllowlist`), and without it
  every address counts as safe. It did send Google reports about extensions
  and warnings. So Settings has Standard and Off, warning pages don't offer
  Enhanced, `SetSafeBrowsingState()` takes it for Standard (overrides in
  `chromium_src/components/`), and a profile that had it is moved at its next
  start (`MigrateCompassProfilePrefs()`).
- **Downloads aren't sent to Google.** Upstream asks about a downloaded file
  with its address and hash; without a key of Chrome's, Google refuses (400).
  An override (`check_client_download_request_base.cc`) stops before sending.
  The checks on the device stay, among them the warning for dangerous file
  types.

- **The key:** Google answers only with a valid API key, and
  `google_api_key` would turn on every other service that waits for one. So
  Compass has a key for this API alone, `compass_safe_browsing_api_key`
  (`browser/safe_browsing/`), which three overrides
  (`chromium_src/components/safe_browsing/core/browser/db/`) put in place of
  `GetAPIKey()`: the lists' downloads and the hash lookups. Nothing else that
  calls `GetAPIKey()` gets it, Safe Browsing's reports included.
- **Where it comes from:** not the repository; docs/building.md, "The Safe
  Browsing key". It can be read out of the app, so it's restricted to this
  API. If someone uses up its quota, make another and release.
- **A build without it** gets no lists, so it warns about nothing.
- **Android:** not covered. Chromium leaves it to Google Play services
  through a handler that isn't in its public code
  (`SafeBrowsingApiBridge.setSafeBrowsingApiHandler()`), and Compass has none,
  so no settings show it: not Compass's, nor Chrome's (patches of
  `PrivacySettings.java`, the Privacy Guide's `StepDisplayHandlerImpl.java` and
  `SafetyHubFragment.java`). The notification that suggests Enhanced counts as
  already shown (`browser/prefs/pref_defaults.cc`).
- **To check:** `chrome://safe-browsing` shows the lists and their last update;
  `https://testsafebrowsing.appspot.com/` has pages that must be blocked.

Tests: `SafeBrowsingApiKeyTest.*`, `SafeBrowsingLevelTest.*`,
`SafeBrowsingBrowserTest.*`, `CompassPrefsTest.EnhancedSafeBrowsingBecomesStandard`,
`SafeBrowsingKeyTest` (tools).

## Certificate Transparency

A public certificate must be recorded in public logs, as in Chrome, so one
issued by mistake or by an attacker can be noticed. Upstream enforces it only
in Google's builds; Compass turns on `CertificateTransparencyAskBeforeEnabling`.

- **The list of logs** is built in, and the component updater keeps it current
  (PKI Metadata). When the list is more than 70 days old, enforcement stops by
  itself, so an old build doesn't reject good sites.
- **Not affected:** certificates from an authority the user or their company
  installed.
- **Nothing is sent.** The feature that would ask Google about a sample of
  certificates is off.
- **Upstream asks to be told** by browsers that enforce it, before a release:
  the address is next to the feature in `chrome/browser/browser_features.cc`.
- **To check:** DevTools' Security panel says a public site complies with the
  Certificate Transparency policy.

Tests: `CertificateLogsBrowserTest.UnloggedRefused`,
`PrivacyDefaultsBrowserTest.CertificateTransparency`.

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
