// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_TOAST_LOOK_TOAST_LOOK_H_
#define COMPASS_BROWSER_UI_VIEWS_TOAST_LOOK_TOAST_LOOK_H_

#include "compass/browser/ui/views/corner_radius.h"

namespace gfx {
class Rect;
class Size;
class Transform;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

// Where upstream's toasts ("Link copied", "Tab group saved"...) go, and how
// they come in (docs/design/window-frame.md, "Toasts"). Upstream's ToastView
// calls these (see patches/chrome-browser-ui-toasts-toast_view.cc.patch);
// declared in a target with no dependencies, defined in //compass/browser/ui.
// The colors are compass::AddCompassColorMixers()'.
namespace compass::toasts {

// How far the pill is from the page card's top and trailing edges.
inline constexpr int kToastCardPadding = 12;

// The pill's corners: the sidebar's cards' (the update notice, now
// playing), not upstream's fully round ends.
inline constexpr int kToastCornerRadius = radius::kMd;

// How far above its place a toast starts as it comes in (and goes back as
// it leaves), fading in: a short drop, not upstream's 50 DIP.
inline constexpr int kToastSlideOffset = 12;

// The toast's widget bounds (its shadow included, as |preferred_size|): in
// the top trailing corner of the window's page card, kToastCardPadding in,
// below the find bar if that's open there. Shrunk to fit a narrow window.
// |anchor_view| is upstream's anchor, used only to find the window. Empty
// outside a browser window, where upstream places it.
gfx::Rect GetToastBounds(views::View* anchor_view,
                         const gfx::Size& preferred_size);

// The pill's transform as it starts coming in: a little smaller, toward its
// top trailing corner, in place of upstream's vertical squash. |bounds| are
// the bubble frame's, in its own coordinates.
gfx::Transform GetToastEntryTransform(const gfx::Rect& bounds);

}  // namespace compass::toasts

#endif  // COMPASS_BROWSER_UI_VIEWS_TOAST_LOOK_TOAST_LOOK_H_
