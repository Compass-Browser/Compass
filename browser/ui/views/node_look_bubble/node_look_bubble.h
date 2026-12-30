// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_NODE_LOOK_BUBBLE_NODE_LOOK_BUBBLE_H_
#define COMPASS_BROWSER_UI_VIEWS_NODE_LOOK_BUBBLE_NODE_LOOK_BUBBLE_H_

class BrowserWindowInterface;

namespace base {
class Uuid;
}  // namespace base

namespace content {
class WebContents;
}  // namespace content

namespace gfx {
class Rect;
}  // namespace gfx

namespace compass {

// Shows the icon and color of folder or divider |node_id|
// (chrome://compass-node-look; docs/design/sidebar.md, "Icon and color") in
// a bubble of |browser|'s window, pointing at |anchor| (in screen
// coordinates): its row (ShowCompassBubble()). One that's open closes first.
void ShowNodeLookBubble(BrowserWindowInterface* browser,
                        const base::Uuid& node_id,
                        const gfx::Rect& anchor);

// The open bubble's page, or null.
content::WebContents* GetNodeLookContentsForTesting();

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_NODE_LOOK_BUBBLE_NODE_LOOK_BUBBLE_H_
