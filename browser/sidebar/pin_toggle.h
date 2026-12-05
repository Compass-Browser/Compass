// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_SIDEBAR_PIN_TOGGLE_H_
#define COMPASS_BROWSER_SIDEBAR_PIN_TOGGLE_H_

namespace compass {

class SidebarNode;
class SpaceModel;

// The pin shortcut (Cmd+D, Ctrl+D; docs/design/shortcuts.md, issue #13) on
// the desktop and Android (iOS has its own, in SpaceStore): pins |space|'s
// entry |node| (a tab, or a split's pane, which pins its split) at the end
// of Pinned, or unpins it to the top of Today, as the sidebar menu's Pin
// and Unpin do. The favorites, a space without Pinned (incognito) and moves
// the model refuses change nothing. Returns whether |node|'s entry moved.
bool TogglePinned(SpaceModel& space, SidebarNode* node);

}  // namespace compass

#endif  // COMPASS_BROWSER_SIDEBAR_PIN_TOGGLE_H_
