// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_COMMON_WEBKIT_PLAYER_FEATURES_H_
#define COMPASS_MEDIA_WEBKIT_COMMON_WEBKIT_PLAYER_FEATURES_H_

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

// Whether this process sends any MSE player to WebKit (macOS only).
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON) bool IsWebKitPlayerEnabled();

// Whether FairPlay through the WebKit player is on (macOS 14 or later).
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON) bool IsFairPlayEnabled();

// Whether every MSE player goes to WebKit (the development feature).
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON) bool IsAllMseEnabled();

// The sites built into Compass whose protected video plays in the WebKit
// player, presenting as Safari: `url`'s host is one of them or under one.
COMPONENT_EXPORT(COMPASS_WEBKIT_PLAYER_COMMON)
bool IsBuiltInWebKitPlayerSite(const GURL& url);

inline constexpr char kFairPlayKeySystem[] = "com.apple.fps";

// Safari 26's user agent, as WebKit's on macOS 26: WebKit player sites'
// pages get it (safari_user_agent.cc), and the renderer knows them by it.
inline constexpr char kSafariUserAgent[] =
    "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 "
    "(KHTML, like Gecko) Version/26.1 Safari/605.1.15";

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_COMMON_WEBKIT_PLAYER_FEATURES_H_
