// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_MOVE_TAB_H_
#define COMPASS_BROWSER_WINDOW_SYNC_MOVE_TAB_H_

class BrowserWindowInterface;

namespace tabs {
class TabInterface;
}

namespace compass {

// Moves the tab at |index| of |from|, alive, to |to_index| of |to| (its count
// for the end), with AddTabTypes |add_types|. Returns the tab.
//
// Chrome's session restore follows it. Windows that aren't in the session
// (the parking window, little windows) tell it nothing: on its own, it would
// bring a tab parked while the window switched space back in the window it
// left, among another space's tabs, and one that came back from parking
// without its pages.
tabs::TabInterface* MoveTabToWindow(BrowserWindowInterface* from,
                                    int index,
                                    BrowserWindowInterface* to,
                                    int to_index,
                                    int add_types);

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_MOVE_TAB_H_
