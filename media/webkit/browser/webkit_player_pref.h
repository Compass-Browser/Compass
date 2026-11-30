// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_BROWSER_WEBKIT_PLAYER_PREF_H_
#define COMPASS_MEDIA_WEBKIT_BROWSER_WEBKIT_PLAYER_PREF_H_

#include <string>

class GURL;
class PrefService;

namespace content {
class BrowserContext;
}

namespace compass::webkit {

// Whether `context`'s protected video on WebKit player sites plays with
// WebKit: the CompassWebKitPlayer feature is on (macOS) and the user hasn't
// turned "Play protected video with WebKit" off (prefs::kWebKitPlayerEnabled).
bool IsWebKitPlayerOn(content::BrowserContext* context);

// Whether a page at `url` (a top-level page's) plays its protected video
// with WebKit, presenting as Safari, in `context`: it's on there, and the
// site is built in (IsBuiltInWebKitPlayerSite()) or the user turned it on
// for the site, and not off (prefs::kWebKitPlayerSites).
bool IsWebKitPlayerSite(content::BrowserContext* context, const GURL& url);

// Whether the site's switch can be shown for a page at `url`: https.
bool CanChooseWebKitPlayerFor(const GURL& url);

// The site's switch, as the site information popup shows it.
bool IsWebKitPlayerOnFor(const PrefService* prefs, const GURL& url);
// Sets it; a choice that's the built-in list's own isn't kept.
void SetWebKitPlayerFor(PrefService* prefs, const GURL& url, bool on);

// What prefs::kWebKitPlayerSites keys `url`'s site by: its registrable
// domain, or its host without one. Empty for what isn't https.
std::string WebKitPlayerSiteKey(const GURL& url);

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_BROWSER_WEBKIT_PLAYER_PREF_H_
