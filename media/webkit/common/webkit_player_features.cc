// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/common/webkit_player_features.h"

#include <string_view>

#include "build/build_config.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_MAC)
#include "base/mac/mac_util.h"
#endif

namespace compass::webkit {

BASE_FEATURE(kCompassWebKitPlayer, base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kCompassWebKitPlayerAllMse, base::FEATURE_DISABLED_BY_DEFAULT);

namespace {

// Sites that give Safari FairPlay, and Chromium without Google's Widevine
// verification lower quality or nothing (docs/design/webkit-player.md,
// "Which videos"). The user can turn any site on or off in its site
// information (webkit_player_pref.h).
constexpr std::string_view kBuiltInSites[] = {
    // Checked by hand: playing, seeking, 1080p.
    "discoveryplus.com",
    "netflix.com",
    "primevideo.com",
    "tv.apple.com",
    // Not checked by hand yet (no accounts): each gives Safari FairPlay.
    // Not Disney+ (checked 2026-11-30): its keys come back
    // "output-restricted" (it requires HDCP) in WebKit outside Safari, in a
    // plain visible window, signed or not, with FairPlay 1.0 or 2.0 (and in
    // Crest), so its video is black; it plays with Widevine in Chromium.
    "canalplus.com",
    "crunchyroll.com",
    "dazn.com",
    "hbomax.com",
    "hulu.com",
    "max.com",
    "mediasetinfinity.mediaset.it",
    "mubi.com",
    "nowtv.com",
    "nowtv.it",
    "paramountplus.com",
    "peacocktv.com",
    "rakuten.tv",
    "skyshowtime.com",
    "timvision.it",
    "viaplay.com",
};

}  // namespace

bool IsFairPlayEnabled() {
#if BUILDFLAG(IS_MAC)
  // macOS 14 or later: FairPlay's device identity is kept in a WebKit data
  // store per profile (WKWebsiteDataStore dataStoreForIdentifier:, macOS
  // 14). Without it each launch would be a new device to a service's limit
  // (Apple TV+'s is 6).
  return base::mac::MacOSMajorVersion() >= 14 &&
         base::FeatureList::IsEnabled(kCompassWebKitPlayer);
#else
  return false;
#endif
}

bool IsAllMseEnabled() {
#if BUILDFLAG(IS_MAC)
  return base::FeatureList::IsEnabled(kCompassWebKitPlayerAllMse);
#else
  return false;
#endif
}

bool IsWebKitPlayerEnabled() {
  return IsFairPlayEnabled() || IsAllMseEnabled();
}

bool IsBuiltInWebKitPlayerSite(const GURL& url) {
  if (!url.SchemeIs(url::kHttpsScheme)) {
    return false;
  }
  std::string_view host = url.host();
  for (std::string_view site : kBuiltInSites) {
    if (host == site || (host.ends_with(site) && host.size() > site.size() &&
                         host[host.size() - site.size() - 1] == '.')) {
      return true;
    }
  }
  return false;
}

}  // namespace compass::webkit
