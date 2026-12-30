// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_PEEK_PEEK_CONTEXT_MENU_H_
#define COMPASS_BROWSER_UI_VIEWS_PEEK_PEEK_CONTEXT_MENU_H_

class BrowserWindowInterface;
class GURL;

namespace content {
class WebContents;
struct OpenURLParams;
}  // namespace content

namespace ui {
class SimpleMenuModel;
}  // namespace ui

// "Open Link in Peek" in a link's context menu (docs/design/peek.md).
// Upstream's RenderViewContextMenu calls these (patches/
// chrome-browser-renderer_context_menu-render_view_context_menu.cc.patch).
//
// Declarations only, in //compass/browser/ui:peek_hooks, so upstream's target
// can include them without depending on Compass's UI; the definitions are in
// peek.cc, linked with //chrome/browser/ui.
namespace compass::peek {

// Outside upstream's command IDs and Compass's others (easel_context_menu.h,
// text_from_image_menu.h, compass_command_ids.h).
inline constexpr int kOpenLinkInPeekContextCommand = 39973;

// Adds the item after upstream's "Open Link in..." ones, for a web page's
// |link| in a tab of a window with Peek. |browser| may be null.
void AppendLinkContextMenuItem(BrowserWindowInterface* browser,
                               content::WebContents* source,
                               const GURL& link,
                               ui::SimpleMenuModel* model);

// Peeks at |params|, a link in |source|, as Option+click on it does.
void OpenLinkFromContextMenu(BrowserWindowInterface* browser,
                             content::WebContents* source,
                             const content::OpenURLParams& params);

}  // namespace compass::peek

#endif  // COMPASS_BROWSER_UI_VIEWS_PEEK_PEEK_CONTEXT_MENU_H_
