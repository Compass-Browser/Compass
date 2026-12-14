// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_CONTEXT_MENU_CONTEXT_MENU_ICONS_H_
#define COMPASS_BROWSER_UI_CONTEXT_MENU_CONTEXT_MENU_ICONS_H_

namespace ui {
class SimpleMenuModel;
}  // namespace ui

namespace compass {

// Gives the page's context menu items an icon each, as Arc, Edge and Safari
// do, so they're told apart at a glance (docs/design/context-menu-icons.md).
// Items that have one keep it; items Compass knows no icon for stay without.
// Called once the menu is built (see
// patches/chrome-browser-renderer_context_menu-render_view_context_menu.cc.patch).
void AddContextMenuIcons(ui::SimpleMenuModel* model);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_CONTEXT_MENU_CONTEXT_MENU_ICONS_H_
