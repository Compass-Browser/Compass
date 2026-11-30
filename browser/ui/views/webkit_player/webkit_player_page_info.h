// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_WEBKIT_PLAYER_WEBKIT_PLAYER_PAGE_INFO_H_
#define COMPASS_BROWSER_UI_VIEWS_WEBKIT_PLAYER_WEBKIT_PLAYER_PAGE_INFO_H_

namespace content {
class WebContents;
}  // namespace content

namespace views {
class View;
}  // namespace views

namespace compass {

// Adds "Play protected video with WebKit"'s switch for |contents|' site to
// the site information popup's |container| (docs/design/webkit-player.md,
// "Which videos"): on for a site Compass doesn't list, off for one it does.
// macOS, with the setting on, for an https page. Upstream's PageInfoMainView
// calls it (see
// patches/chrome-browser-ui-views-page_info-page_info_main_view.cc.patch);
// declared in a target with no dependencies, defined in //compass/browser/ui.
void AddWebKitPlayerPageInfoRow(views::View* container,
                                content::WebContents* contents);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_WEBKIT_PLAYER_WEBKIT_PLAYER_PAGE_INFO_H_
