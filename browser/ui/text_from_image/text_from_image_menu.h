// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_TEXT_FROM_IMAGE_TEXT_FROM_IMAGE_MENU_H_
#define COMPASS_BROWSER_UI_TEXT_FROM_IMAGE_TEXT_FROM_IMAGE_MENU_H_

namespace content {
class RenderFrameHost;
}  // namespace content

namespace ui {
class SimpleMenuModel;
}  // namespace ui

// "Copy Text from Image" in an image's context menu
// (docs/design/text-from-image.md). Upstream's RenderViewContextMenu calls
// these (patches/
// chrome-browser-renderer_context_menu-render_view_context_menu.cc.patch).
//
// Declarations only, in //compass/browser/ui:text_from_image_hooks, so
// upstream's target can include them without depending on Compass's UI; the
// definitions are in //compass/browser/ui, linked with //chrome/browser/ui.
namespace compass::text_from_image {

// Outside upstream's command IDs and Compass's others (easel_context_menu.h,
// compass_command_ids.h).
inline constexpr int kCopyTextFromImageContextCommand = 39972;

// Adds the item after upstream's image items, when the image has loaded and
// the platform can read text (macOS and Windows).
void AppendImageContextMenuItems(bool has_image_contents,
                                 ui::SimpleMenuModel* model);

// Whether |id| is the item's (always enabled when shown).
bool IsImageContextMenuCommand(int id);

// Runs |id| on the image the menu was opened on in |frame|; false if it
// isn't the item's.
bool ExecuteImageContextMenuCommand(content::RenderFrameHost* frame, int id);

}  // namespace compass::text_from_image

#endif  // COMPASS_BROWSER_UI_TEXT_FROM_IMAGE_TEXT_FROM_IMAGE_MENU_H_
