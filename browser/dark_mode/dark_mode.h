// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_DARK_MODE_DARK_MODE_H_
#define COMPASS_BROWSER_DARK_MODE_DARK_MODE_H_

class GURL;
class PrefService;

namespace content {
class WebContents;
}

namespace blink::web_pref {
struct WebPreferences;
}

// Dark mode for sites: Blink darkens the pages of the sites the user picked
// (docs/design/dark-mode.md, #21). The sites are host patterns in
// prefs::kDarkModeHosts, kept as development mode keeps its own
// (compass::dev_mode::NormalizeHost(), BoostMatch).
namespace compass::dark_mode {

// Whether a page at |url| can be darkened: http and https.
bool CanEnable(const GURL& url);

// Whether pages at |url| are darkened.
bool IsEnabledFor(const PrefService* prefs, const GURL& url);

// Darkens |url|'s host, or stops darkening every pattern that matches it.
void SetEnabledFor(PrefService* prefs, const GURL& url, bool enabled);

// Whether |contents|' committed page is darkened, for its profile.
bool IsEnabledFor(content::WebContents* contents);

// Upstream's ChromeContentBrowserClient::OverrideWebPreferences() and
// OverrideWebPreferencesAfterNavigation() call it (patch): turns Blink's
// auto dark mode on for a darkened site's page. Never turns it off: the
// global flag (prefs::kWebKitForceDarkModeEnabled) stays as it was. True if
// it changed |prefs|.
bool OverrideWebPreferences(content::WebContents* contents,
                            bool global_force_dark,
                            blink::web_pref::WebPreferences* prefs);

}  // namespace compass::dark_mode

#endif  // COMPASS_BROWSER_DARK_MODE_DARK_MODE_H_
