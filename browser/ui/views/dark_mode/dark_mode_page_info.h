// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_DARK_MODE_DARK_MODE_PAGE_INFO_H_
#define COMPASS_BROWSER_UI_VIEWS_DARK_MODE_DARK_MODE_PAGE_INFO_H_

namespace content {
class WebContents;
}  // namespace content

namespace gfx {
struct VectorIcon;
}  // namespace gfx

namespace compass {

// The icon of dark mode's tile in the site information popup
// (SiteActionsView): a moon to turn it on for the site, a sun to turn it off.
const gfx::VectorIcon& GetDarkModeTileIcon(bool dark);

// Darkens |contents|' site, or stops, and gives every open page of its
// profile its new web preferences, so the change shows at once.
void SetDarkModeForSite(content::WebContents* contents, bool enabled);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_DARK_MODE_DARK_MODE_PAGE_INFO_H_
