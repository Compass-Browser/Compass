// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_COMMON_WEBKIT_PLAYER_FEATURES_H_
#define COMPASS_MEDIA_WEBKIT_COMMON_WEBKIT_PLAYER_FEATURES_H_

#include <string>

#include "base/component_export.h"
#include "base/feature_list.h"

class GURL;

namespace compass::webkit {

// FairPlay (com.apple.fps) through the WebKit player on the sites that need
// it (docs/design/webkit-player.md). On by default on macOS;
// --disable-features=CompassWebKitPlayer turns it off.
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON)
BASE_DECLARE_FEATURE(kCompassWebKitPlayer);

// For development (milestone 1): every MSE player plays in a WebKit player,
// clear content included. --enable-features=CompassWebKitPlayerAllMse.
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON)
BASE_DECLARE_FEATURE(kCompassWebKitPlayerAllMse);

// Windows' counterpart (docs/design/present-as-edge.md): on the same kind of
// sites, pages present as Edge, whose players pick PlayReady, Windows' own
// DRM. On by default on Windows; --disable-features=CompassPresentAsEdge
// turns it off.
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON)
BASE_DECLARE_FEATURE(kCompassPresentAsEdge);

// Windows: protected audio on sites whose licence servers refuse Compass's
// own Widevine plays in a VMP-signed helper app
// (docs/design/widevine-helper.md). A prototype, off by default:
// --enable-features=CompassWidevineHelper
// --compass-widevine-helper=<the helper's program>.
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON)
BASE_DECLARE_FEATURE(kCompassWidevineHelper);
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON) bool IsWidevineHelperEnabled();

// Whether listed sites present as Edge (Windows, with the feature).
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON) bool IsPresentAsEdgeEnabled();

// Whether this platform has protected video sites at all: FairPlay through
// WebKit on macOS, or Edge with PlayReady on Windows. The site list, the
// user's switch, the move after a Widevine failure, the pill and the
// setting follow it (webkit_player_pref.h).
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON)
bool IsProtectedVideoSitesAvailable();

// Whether this process sends any MSE player to WebKit (macOS), or to the
// Widevine helper (Windows).
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON) bool IsWebKitPlayerEnabled();

// Whether FairPlay through the WebKit player is on (macOS 14 or later).
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON) bool IsFairPlayEnabled();

// Whether every MSE player goes to WebKit (the development feature).
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON) bool IsAllMseEnabled();

// The sites built into Compass whose protected video plays in the WebKit
// player, presenting as Safari: `url`'s host is one of them or under one.
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON)
bool IsBuiltInWebKitPlayerSite(const GURL& url);

// The sites built into Compass that present as Edge on Windows.
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON)
bool IsBuiltInEdgeSite(const GURL& url);

// This platform's built-in list: IsBuiltInWebKitPlayerSite() on macOS,
// IsBuiltInEdgeSite() on Windows, none elsewhere.
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON)
bool IsBuiltInProtectedVideoSite(const GURL& url);

inline constexpr char kFairPlayKeySystem[] = "com.apple.fps";
inline constexpr char kWidevineKeySystem[] = "com.widevine.alpha";
inline constexpr char kPlayReadyKeySystem[] =
    "com.microsoft.playready.recommendation";

// Edge's user agent on Windows, at this Chromium's major version (Edge
// shares Chromium's): sites that present as Edge get it
// (present_as_user_agent.cc), and the renderer knows them by it.
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON) std::string EdgeUserAgent();

// Safari 26's user agent, as WebKit's on macOS 26: WebKit player sites'
// pages get it (present_as_user_agent.cc), and the renderer knows them by it.
inline constexpr char kSafariUserAgent[] =
    "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 "
    "(KHTML, like Gecko) Version/26.1 Safari/605.1.15";

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_COMMON_WEBKIT_PLAYER_FEATURES_H_
