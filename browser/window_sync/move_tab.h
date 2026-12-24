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

// Tells the session that |tab|, just taken out of |from|, went where it
// doesn't follow: a window outside the session.
void ForgetTabInSession(BrowserWindowInterface* from, tabs::TabInterface* tab);

// Tells the session that |window| is open, which it doubts once the window has
// no tabs left. Chrome would then take the next new window (Ctrl+N) for the
// first one, and restore a second copy of the session with it.
void KeepWindowInSession(BrowserWindowInterface* window);

// Tells the session where the tab |window| shows is, after tabs moved within
// the window. The session keeps its place in the strip, and only hears of it
// when another tab shows: the window would come back on the tab that took it.
void SaveShownTabInSession(BrowserWindowInterface* window);

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_MOVE_TAB_H_
