// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_PICTURE_IN_PICTURE_PIP_PLACEMENT_H_
#define COMPASS_BROWSER_PICTURE_IN_PICTURE_PIP_PLACEMENT_H_

#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"

namespace content {
class WebContents;
}  // namespace content

namespace compass {

// Where a new picture-in-picture window opens, video or a site's document
// (docs/design/picture-in-picture.md, "Where it opens"): in a bottom corner
// of the screen, away from the sidebar. Upstream always takes the bottom
// right; with the sidebar on the screen's right (prefs::kSidebarOnRight in
// a left-to-right language, or the default side in a right-to-left one),
// the bottom left, so the window doesn't sit over the sidebar.

// Whether the window for |opener| (the page it shows from) starts at the
// screen's left: whether the sidebar of |opener|'s profile is on the right.
bool PipStartsOnLeft(content::WebContents* opener);

// The top-left corner of a |size| window in |work_area|'s bottom corner on
// |on_left|'s side, with upstream's margin: 2% of the average room left
// around it.
gfx::Point PipDefaultOrigin(const gfx::Rect& work_area,
                            const gfx::Size& size,
                            bool on_left);

}  // namespace compass

#endif  // COMPASS_BROWSER_PICTURE_IN_PICTURE_PIP_PLACEMENT_H_
