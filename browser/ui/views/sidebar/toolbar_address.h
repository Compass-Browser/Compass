// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_SIDEBAR_TOOLBAR_ADDRESS_H_
#define COMPASS_BROWSER_UI_VIEWS_SIDEBAR_TOOLBAR_ADDRESS_H_

namespace content {
class WebContents;
}  // namespace content

namespace compass {

// For BrowserLocationBarModelDelegate (see patches/): whether the address
// field shows only the site's name for |contents|, its window's active page:
// in Compass's toolbar, with prefs::kToolbarSiteNameOnly. Clicking the field
// opens the command bar with the whole address.
//
// Declaration only, in //compass/browser/ui:toolbar_address_hooks, so
// upstream's target can include it without depending on Compass's UI; the
// definition is in sidebar_header.cc, linked with //chrome/browser/ui.
bool ShowsOnlySiteName(content::WebContents* contents);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_SIDEBAR_TOOLBAR_ADDRESS_H_
