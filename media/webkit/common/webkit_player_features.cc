// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/common/webkit_player_features.h"

#include <string_view>

#include "base/version_info/version_info.h"
#include "build/build_config.h"
#include "url/gurl.h"
#include "url/url_constants.h"

#if BUILDFLAG(IS_MAC)
#include "base/mac/mac_util.h"
#endif

namespace compass::webkit {

BASE_FEATURE(kCompassWebKitPlayer, base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kCompassWebKitPlayerAllMse, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kCompassPresentAsEdge, base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kCompassWidevineHelper, base::FEATURE_ENABLED_BY_DEFAULT);

namespace {

// Sites that give Safari FairPlay, and Chromium without Google's Widevine
// verification lower quality or nothing (docs/design/webkit-player.md,
// "Which videos"). The user can turn any site on or off in its site
// information (webkit_player_pref.h).
constexpr std::string_view kBuiltInSites[] = {
    // Checked by hand: playing, seeking, 1080p.
    "crunchyroll.com",
    "discoveryplus.com",
    "netflix.com",
    "paramountplus.com",
    "primevideo.com",
    "tv.apple.com",
    // Checked by hand: playing, seeking, 720p (Safari's cap there too).
    "disneyplus.com",
    // Checked by hand: playing, seeking, next track (audio only).
    "music.apple.com",
    "spotify.com",
    // Not checked by hand yet (no accounts): each gives Safari FairPlay.
    "canalplus.com",
    "dazn.com",
    "deezer.com",
    "hbomax.com",
    "hulu.com",
    "max.com",
    "mediasetinfinity.mediaset.it",
    "mubi.com",
    "nowtv.com",
    "nowtv.it",
    "peacocktv.com",
    "rakuten.tv",
    "skyshowtime.com",
    "tidal.com",
    "timvision.it",
    "viaplay.com",
};

// Sites whose players pick PlayReady in Edge on Windows, and Widevine (which
// needs Google's verification, VMP) elsewhere
// (docs/design/present-as-edge.md).
constexpr std::string_view kBuiltInEdgeSites[] = {
    // Not checked by hand yet (needs a display with HDCP): each gives Edge
    // PlayReady.
    "netflix.com",
    "primevideo.com",
};

// `url`'s host is one of `sites` or under one (https only).
template <size_t N>
bool IsListed(const GURL& url, const std::string_view (&sites)[N]) {
  if (!url.SchemeIs(url::kHttpsScheme)) {
    return false;
  }
  std::string_view host = url.host();
  for (std::string_view site : sites) {
    if (host == site || (host.ends_with(site) && host.size() > site.size() &&
                         host[host.size() - site.size() - 1] == '.')) {
      return true;
    }
  }
  return false;
}

}  // namespace

bool IsPresentAsEdgeEnabled() {
#if BUILDFLAG(IS_WIN)
  return base::FeatureList::IsEnabled(kCompassPresentAsEdge);
#else
  return false;
#endif
}

bool IsWidevineHelperEnabled() {
  // The helper is an x64 program, not tried on ARM PCs.
#if BUILDFLAG(IS_WIN) && defined(ARCH_CPU_X86_64)
  return base::FeatureList::IsEnabled(kCompassWidevineHelper);
#else
  return false;
#endif
}

bool IsProtectedVideoSitesAvailable() {
  return IsFairPlayEnabled() || IsPresentAsEdgeEnabled() ||
         IsWidevineHelperEnabled();
}

bool IsBuiltInEdgeSite(const GURL& url) {
  return IsListed(url, kBuiltInEdgeSites);
}

bool IsBuiltInProtectedVideoSite(const GURL& url) {
#if BUILDFLAG(IS_MAC)
  return IsBuiltInWebKitPlayerSite(url);
#elif BUILDFLAG(IS_WIN)
  return IsBuiltInEdgeSite(url);
#else
  return false;
#endif
}

std::string EdgeUserAgent() {
  const std::string major = version_info::GetMajorVersionNumber();
  return "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
         "(KHTML, like Gecko) Chrome/" +
         major + ".0.0.0 Safari/537.36 Edg/" + major + ".0.0.0";
}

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
  return IsFairPlayEnabled() || IsAllMseEnabled() ||
         IsWidevineHelperEnabled();
}

bool IsBuiltInWebKitPlayerSite(const GURL& url) {
  return IsListed(url, kBuiltInSites);
}

}  // namespace compass::webkit
