// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/feature_overrides.h"

#include "build/build_config.h"
#include "chrome/browser/browser_features.h"
#include "chrome/browser/navigation_predictor/search_engine_preconnector.h"
#include "chrome/browser/ui/ui_features.h"
#include "chrome/common/chrome_features.h"
#include "components/autofill/core/common/autofill_debug_features.h"
#include "components/feature_engagement/public/feature_constants.h"
#include "components/lens/lens_features.h"
#include "components/network_time/network_time_tracker.h"
#include "components/omnibox/browser/aim_eligibility_service_features.h"
#include "components/on_device_translation/buildflags/buildflags.h"
#include "components/signin/public/base/signin_switches.h"
#include "components/variations/feature_overrides.h"
#include "media/base/media_switches.h"
#include "third_party/blink/public/common/features.h"
#include "ui/native_theme/features/native_theme_features.h"

#if BUILDFLAG(IS_ANDROID)
#include "chrome/browser/flags/android/chrome_feature_list.h"
#include "components/content_settings/core/common/features.h"
#else
#include "compass/browser/safe_browsing/api_key.h"
#include "compass/browser/safe_browsing/buildflags.h"
#endif

#if BUILDFLAG(ENABLE_ON_DEVICE_TRANSLATION)
#include "base/command_line.h"
#include "compass/browser/translate/page_translation.h"
#include "compass/browser/translate/translatekit_library.h"
#endif

namespace compass {

void RegisterFeatureOverrides(variations::FeatureOverrides& overrides) {
  // A playing, audible video goes into picture-in-picture when its tab is
  // switched away from, whether or not the site asked for it
  // (docs/design/picture-in-picture.md).
  overrides.EnableFeature(
      blink::features::kBrowserInitiatedAutomaticPictureInPicture);
#if BUILDFLAG(IS_ANDROID)
  // Android's tab helper for it (TabFeatures), which follows the tab models;
  // leaving the app goes through //compass/browser/android's PipBridge
  // (docs/design/android.md, "Auto picture-in-picture").
  overrides.EnableFeature(media::kAutoPictureInPictureAndroid);
#else
  // ...and when its window is covered or minimized, or Compass is left for
  // another app, unless the user turned that off (prefs::kPipOnLeavingWindow,
  // checked in the auto_picture_in_picture_tab_helper.cc patch).
  overrides.EnableFeature(media::kAutoPictureInPictureOnWindowOccluded);
#endif

  // No calls to Google that Compass doesn't need (docs/design/privacy.md).
  // The clock check behind certificate errors, over plain HTTP to
  // clients2.google.com.
  overrides.DisableFeature(network_time::kNetworkTimeServiceQuerying);
  // AI Mode eligibility, asked of google.com. The first only ignores the
  // answer; the others are what asks: at startup, when the Google accounts
  // change (two features) and when an AI Mode page opens.
  overrides.DisableFeature(omnibox::kAimServerEligibilityEnabled);
  overrides.DisableFeature(omnibox::kAimServerRequestOnStartupEnabled);
  overrides.DisableFeature(omnibox::kAimServerRequestOnIdentityChangeEnabled);
  overrides.DisableFeature(omnibox::kAimEligibilityServiceIdentityImprovements);
  overrides.DisableFeature(omnibox::kAimUrlNavigationFetchEnabled);
  // Form field type predictions from content-autofill.googleapis.com. Autofill
  // keeps its local heuristics.
  overrides.DisableFeature(
      autofill::features::debug::kAutofillServerCommunication);
  // Gemini in the browser.
  overrides.DisableFeature(features::kGlic);
#if !BUILDFLAG(IS_ANDROID)
  // Google Lens: the app menu's "Search this tab with Image Search", the page
  // menu's "Search with Google Lens" and "Search image with Google Lens"
  // (an image keeps "Search image with <engine>").
  overrides.DisableFeature(lens::features::kLensOverlay);
  overrides.DisableFeature(lens::features::kLensStandalone);
#endif
  // Asks accounts.google.com which Google accounts the cookies hold only when
  // a Google cookie changes: there's no browser sign-in. The question upstream
  // still asks at launch is left out by an override of identity_manager.cc.
  overrides.EnableFeature(switches::kAvoidAutoTriggerListAccountsOnStale);
  // The connection to the default search engine that upstream opens at launch
  // and keeps open.
  overrides.DisableFeature(features::kPreconnectToSearch);

  // Certificates must be in public logs, as in Chrome (docs/design/privacy.md,
  // "Certificate Transparency"), without asking Google about a sample of them.
  overrides.EnableFeature(features::kCertificateTransparencyAskBeforeEnabling);
#if !BUILDFLAG(IS_ANDROID)
  overrides.DisableFeature(features::kSCTAuditingHashdance);
#endif

#if BUILDFLAG(IS_ANDROID)
  // Compass's own bar is the bottom bar (docs/design/android.md); Chrome's,
  // with the reworked top toolbar that comes with it, stays off. Builds that
  // aren't official turn it on as a test default.
  overrides.DisableFeature(chrome::android::kAndroidBottomBar);
  // Nor Chrome's own "Darken websites" (its Theme page and site settings):
  // Compass's Dark Mode for Websites is the one setting (docs/design/
  // dark-mode.md, "Android").
  overrides.DisableFeature(
      content_settings::kDarkenWebsitesCheckboxInThemesSetting);
#endif

#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
  // No "Continue where you left off: Compass can restore your tabs..." bar:
  // Compass brings its sidebar back itself, and the bar's setting is about
  // upstream's session restore.
  overrides.DisableFeature(features::kSessionRestoreInfobar);
  // No "Split view makes it easier to multitask" bubble after switching between
  // two tabs a few times, nor the one that offers to pin upstream's split
  // button: Compass has its own splits (docs/design/sidebar.md, "Split tabs").
  overrides.DisableFeature(feature_engagement::kIPHSideBySideTabSwitchFeature);
  overrides.DisableFeature(feature_engagement::kIPHSideBySidePinnableFeature);
#endif

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
  // Pages' scrollbars are thin and show while the page scrolls or the
  // pointer is on them (upstream's Fluent overlay scrollbars), as macOS's
  // and Arc's, not the classic always-there ones (#12). macOS has them
  // already, following its own setting.
  overrides.EnableFeature(features::kOverlayScrollbar);
#endif

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
  // No "Make Compass your default PDF viewer?" infobar, at startup or on a
  // PDF: Compass doesn't nag about defaults (the default browser prompt is
  // off too, chromium_src/.../default_browser_prompt.cc).
  overrides.DisableFeature(features::kPdfInfoBar);
#endif

#if BUILDFLAG(ENABLE_ON_DEVICE_TRANSLATION)
  // On-device translation runs Compass's own library, not Google's
  // TranslateKit component (docs/design/translation.md). Not a feature, but
  // this runs early in the browser process, before anything translates.
  UseBundledTranslateKit(*base::CommandLine::ForCurrentProcess());
  // And page translation runs on it, without Google's keys.
  translate::EnablePageTranslation();
#endif

#if !BUILDFLAG(IS_ANDROID)
  // Not a feature either, and also needed early: before the Safe Browsing
  // service asks for its lists.
  SetSafeBrowsingApiKey(BUILDFLAG(COMPASS_SAFE_BROWSING_API_KEY));
#endif
}

}  // namespace compass
