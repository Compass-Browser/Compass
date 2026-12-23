// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_FRAME_CONTENT_FRAME_H_
#define COMPASS_BROWSER_UI_VIEWS_FRAME_CONTENT_FRAME_H_

#include <optional>

#include "ui/gfx/geometry/insets.h"

namespace views {
class View;
}  // namespace views

namespace compass {

// As in Arc, the page sits in a rounded card inside a frame of the space's
// color: the window's edges and the sidebar. See docs/design/window-frame.md.

// How far the card is from the window's top, trailing and bottom edges by
// default: General › Appearance › "Page frame" (prefs::kFrameWidth) picks
// one of kContentFrameInsets.
inline constexpr int kDefaultContentFrameInset = 8;
inline constexpr int kContentFrameInsets[] = {0, 2, 4, 8, 12};

// |width| if it's one of kContentFrameInsets, else the default.
constexpr int SanitizeContentFrameInset(int width) {
  for (int inset : kContentFrameInsets) {
    if (inset == width) {
      return inset;
    }
  }
  return kDefaultContentFrameInset;
}

// The frame's width in |view|'s window: how far the card is from its top,
// trailing and bottom edges (the setting; the default outside a browser
// window). Defined with the window frame, in //compass/browser/ui.
int GetContentFrameInset(const views::View* view);

// The card's corner radius by default. With the default inset, concentric
// with macOS's window corners.
inline constexpr float kContentCornerRadius = 12.f;

// The card's corner radius in |view|'s window: on macOS, concentric with
// the window's corners at any frame width; elsewhere kContentCornerRadius.
// Square with no frame, where the window's own corners round the card.
// Defined with the window frame.
float GetContentCornerRadius(const views::View* view);

// macOS: how far into the top of a page the frame's drag reaches, a band
// that drags the window as the frame above it does, so the window is easy
// to grab without a title bar: 24 DIP with the default frame. The page gets
// no clicks there.
inline constexpr int kPageDragBandHeight = 16;

// A collapsed sidebar is the frame's leading edge, where hovering shows the
// sidebar over the page: 8 DIP whatever the frame's width, so it's as easy
// to reach. A thinner frame's card overlaps its trailing part, a wider
// frame's is further in (GetContentFrameLeadingInset()).
inline constexpr int kCollapsedSidebarWidth = kDefaultContentFrameInset;

// The card's insets in the area beside the sidebar, in |browser_view|'s
// window, which sets the leading edge. |trailing_caption_height| is how far
// down the window's caption buttons reach at its top trailing corner
// (Windows, Linux; 0 on macOS, where the traffic lights are in the
// sidebar): the card starts below them, as they paint over the frame
// (docs/design/window-frame.md, "Windows"). Defined with the window frame.
gfx::Insets GetContentFrameInsets(const views::View* browser_view,
                                  int trailing_caption_height = 0);

// The card's leading inset past the sidebar, which takes |sidebar_width|
// from it: collapsed, what makes the frame's leading edge as wide as the
// others, negative for a frame thinner than the collapsed sidebar (the card
// overlaps it); 0 once the sidebar is wider than the frame. Defined with the
// window frame.
int GetContentFrameLeadingInset(const views::View* browser_view,
                                int sidebar_width);

// The card's insets in a popup's |browser_view| under its toolbar: the
// frame's in a little window (docs/design/little-window.md), none in other
// popups. Upstream's popup layout asks (see patches/); defined with the
// little windows, in //compass/browser/ui.
gfx::Insets GetPopupContentFrameInsets(const views::View* browser_view);

// The height a bar at the top of a pane takes from the page and its docked
// DevTools: development mode's bar (docs/design/dev-mode.md), 0 without
// one. |container| is a ContentsContainerView; upstream's layout of it asks
// (see patches/). Defined with the bar, in //compass/browser/ui.
int GetContentsTopBarHeight(const views::View* container);

// Whether the frame of |browser_view|'s window is translucent now
// (docs/design/spaces.md, "Translucency"): the frame view, the region's
// background (unless it shows on hover over the page) and the card's corners
// don't paint the frame color, the window and its compositor aren't opaque,
// and the frame's tint paints the frame color only partly over the window's
// backdrop. Not in fullscreen. Upstream's layout and frame views ask (see
// patches/); defined with the window frame, in //compass/browser/ui.
bool IsFrameTranslucent(const views::View* browser_view);

// The sidebar shown on hover over the page, with a translucent frame: the
// page shows through |region| (the vertical tab strip region), blurred, as
// the window's backdrop does through the docked sidebar (docs/design/
// spaces.md, "Translucency"). |shown| is how far it is from the docked
// sidebar (0) to the one over the page (1). Returns the opacity of the
// region's background. Upstream's layout calls it after setting the region's
// corners (patch).
float UpdateHoverMaterial(views::View* region, float shown);
// How strong the space's colors are over |region|'s background: as |shown|
// was, though the background itself is translucent. Nullopt without a
// material: as opaque as the background.
std::optional<float> GetHoverTintOpacity(const views::View* region);
// Takes the material off: the frame isn't translucent.
void ClearHoverMaterial(views::View* region);
// The blur ends at the sidebar's rounded corners: called once the layout has
// set them on |region|'s background.
void UpdateHoverMaterialShape(views::View* region);

// Whether |browser_view|'s toolbar shows as the top of the card ("Show the
// toolbar", docs/design/command-bar.md "Toolbar on top"): it takes the
// card's top corners, and the page's are square. Upstream's layout asks
// (see patches/); defined with the sidebar header, in //compass/browser/ui.
bool HasToolbarInCard(const views::View* browser_view);

// Whether |view|'s window shows its sidebar on the other side from the UI's
// leading edge (the right, in left-to-right languages; prefs::kSidebarOnRight,
// SidebarSide): its browser view is mirrored against the UI's direction.
// Upstream's layout asks (see patches/); false outside a browser window.
// Defined with SidebarSide, in //compass/browser/ui.
bool IsSidebarOnOtherSide(const views::View* view);

// With the sidebar on the other side, off macOS, the caption buttons are over
// the sidebar's header at the window's top trailing corner: how far they
// reach into it from the region's outer edge, which upstream's layout sets
// on the region (see patches/) instead of its leading caption button width,
// and which the header keeps its top row clear of. Defined with SidebarSide.
void SetSidebarTrailingCaptionWidth(views::View* region, int width);
int GetSidebarTrailingCaptionWidth(const views::View* region);

// The toolbar's extra leading inset as the card's top: room for the caption
// buttons beside it (macOS, the sidebar collapsed). Upstream's layout sets
// it and the toolbar's adds it to its margin (see patches/); defined with
// the sidebar header.
void SetToolbarLeadingInset(views::View* toolbar, int inset);
int GetToolbarLeadingInset(const views::View* toolbar);
// Where upstream's layout puts the toolbar (its top container) in the
// browser view, set as it lays it out: ahead of the toolbar's bounds while
// the sidebar's motion moves it.
void SetToolbarLayoutX(views::View* toolbar, int x);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_FRAME_CONTENT_FRAME_H_
