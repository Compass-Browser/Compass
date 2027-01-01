// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_UNDO_CLOSE_H_
#define COMPASS_BROWSER_WINDOW_SYNC_UNDO_CLOSE_H_

namespace base {
class Uuid;
}

class BrowserWindowInterface;

namespace compass {

class ClosedEntries;
class LiveTabRegistry;
class SidebarNode;
class WindowFeatures;

// Cmd+Z and Cmd+Shift+Z for the sidebar entries the user closed, from a
// profile's ClosedEntries. See docs/design/sidebar.md, "Undo closing".

// Whether |browser|'s profile has a close to undo, or to redo.
bool CanUndoClose(BrowserWindowInterface* browser);
bool CanRedoClose(BrowserWindowInterface* browser);

// Puts back what the user closed last, in |browser|'s window: the window
// switches to the entries' space, they come back where they were, unloaded,
// and the tab the window showed (else the first that was open) opens with
// its history and is shown. Returns false if there was nothing to undo.
bool UndoClose(BrowserWindowInterface* browser);

// The same for the last close that took the sidebar entry |id| with it, even
// if others came after it. Returns false if it's been undone already.
bool UndoCloseOf(BrowserWindowInterface* browser, const base::Uuid& id);

// Closes again what UndoClose() last put back. Returns false if there was
// nothing to redo.
bool RedoClose(BrowserWindowInterface* browser);

// Closes the live tab of |tab_node|, in whichever window has it, as its ×
// does: that window's strip closes it, and its bridge records the close.
// Returns false if no window with a bridge has it (it's unloaded, or
// parked).
bool CloseLiveTab(LiveTabRegistry& registry, const SidebarNode& tab_node);

// Closes the sidebar entry |node| (a tab or a split) of |features|' space
// or the favorites, as its × does, as one step for Cmd+Z: a live tab closes
// in its window (a pinned one or a favorite stays, unloaded), an unloaded
// Today entry goes. The sidebar's × and the recent tabs switcher's W.
void CloseSidebarEntry(WindowFeatures& features, SidebarNode* node);

// Tells |closed| that the live tabs under |node| are about to close for the
// step just recorded.
void ExpectLiveTabsToClose(LiveTabRegistry& registry,
                           const SidebarNode& node,
                           ClosedEntries& closed);

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_UNDO_CLOSE_H_
