// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_PIN_TAB_H_
#define COMPASS_BROWSER_WINDOW_SYNC_PIN_TAB_H_

class BrowserWindowInterface;

namespace compass {

// Cmd+D (Ctrl+D on Windows and Linux), and the Tab menu's Pin Tab: pins the
// window's active entry, or unpins it, as its sidebar menu's Pin and Unpin
// do (docs/design/shortcuts.md, issue #13). A split's pane pins its split;
// pinned, it goes to the end of Pinned, unpinned to the top of Today. A
// favorite, incognito (no Pinned) and a window that isn't the sidebar's
// change nothing. With several entries selected in the sidebar, it acts on
// them instead (TogglePinnedAll()). Returns whether anything moved.
bool TogglePinActiveEntry(BrowserWindowInterface* browser);

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_PIN_TAB_H_
