// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_BROWSER_WEBKIT_PLAYER_PREF_H_
#define COMPASS_MEDIA_WEBKIT_BROWSER_WEBKIT_PLAYER_PREF_H_

#include <string>

#include "base/functional/callback_forward.h"

class GURL;
class PrefService;

namespace content {
class BrowserContext;
class WebContents;
}

namespace compass::webkit {

// The protected video sites (docs/design/webkit-player.md, "Which videos";
// on Windows docs/design/present-as-edge.md): on macOS their pages present
// as Safari and play with WebKit and FairPlay; on Windows they present as
// Edge and play with PlayReady. The prefs and names are the macOS
// feature's, which came first; the built-in list is this platform's
// (IsBuiltInProtectedVideoSite()).

// Whether `context`'s protected video sites are on: this platform has them
// (IsProtectedVideoSitesAvailable()) and the user hasn't turned the setting
// off (prefs::kWebKitPlayerEnabled).
bool IsWebKitPlayerOn(content::BrowserContext* context);

// Whether a page at `url` (a top-level page's) plays its protected video
// with WebKit, presenting as Safari, in `context`: it's on there, and the
// site is built in (IsBuiltInProtectedVideoSite()), moved there after a
// Widevine failure (prefs::kWebKitPlayerAutoSites) or turned on by the user,
// and not turned off by the user (prefs::kWebKitPlayerSites).
bool IsWebKitPlayerSite(content::BrowserContext* context, const GURL& url);

// Whether that page's protected audio plays in the Widevine helper instead,
// on Windows (docs/design/widevine-helper.md): Widevine failed there, and
// the helper is on. Such a site doesn't present as Edge.
bool IsWidevineHelperSite(content::BrowserContext* context, const GURL& url);
// The same, also when the user turned the site off: its switch in the site
// information popup is the helper's.
bool IsWidevineHelperSiteByDefault(const PrefService* prefs, const GURL& url);

// The helper plays a page's protected audio at `url`: the site stays there,
// also if a video comes later (which plays without its picture).
void KeepWidevineHelperForAudio(PrefService* prefs, const GURL& url);
// The page has a protected video, which the helper can't show. Unless its
// site plays audio there, the site leaves the helper, and isn't a protected
// video site until its Widevine fails again. Returns whether it left, so the
// page is loaded again.
bool LeaveWidevineHelperForVideo(PrefService* prefs, const GURL& url);
// Whether the site left the helper that way.
bool HasLeftWidevineHelper(const PrefService* prefs, const GURL& url);

// Whether the site's switch can be shown for a page at `url`: https.
bool CanChooseWebKitPlayerFor(const GURL& url);

// The site's switch, as the site information popup shows it.
bool IsWebKitPlayerOnFor(const PrefService* prefs, const GURL& url);
// Sets it; a choice that's the site's default (built in, or moved after a
// Widevine failure) isn't kept.
void SetWebKitPlayerFor(PrefService* prefs, const GURL& url, bool on);

// Whether the site is on because a Widevine session there failed (the
// popup says so).
bool IsWebKitPlayerAutoSite(const PrefService* prefs, const GURL& url);

// How a Widevine session failed (mojom::WidevineFailure's values).
enum class WidevineFailure {
  kLicenceRefused,
  kKeysRestricted,
  kNoLicence,
};

// A Widevine session failed on a page at `url`: unless the site already
// plays with WebKit or the user turned it off, it's added to
// prefs::kWebKitPlayerAutoSites. Returns whether it was, so the page is
// loaded again as Safari, with FairPlay.
bool MoveToWebKitPlayerAfterWidevineFailure(PrefService* prefs,
                                            const GURL& url,
                                            WidevineFailure failure);

// Told when a site was moved and `contents` loads it again as Safari: the
// browser UI shows its pill (compass_toasts.cc), which this target can't
// depend on.
using SiteMovedToWebKitCallback =
    base::RepeatingCallback<void(content::WebContents* contents,
                                 const GURL& url)>;
void SetSiteMovedToWebKitCallback(SiteMovedToWebKitCallback callback);
void NotifySiteMovedToWebKit(content::WebContents* contents, const GURL& url);

// What prefs::kWebKitPlayerSites keys `url`'s site by: its registrable
// domain, or its host without one. Empty for what isn't https.
std::string WebKitPlayerSiteKey(const GURL& url);

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_BROWSER_WEBKIT_PLAYER_PREF_H_
