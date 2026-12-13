// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue

/** What the bar shows; CompassBar keeps it in step with the current tab. */
class CompassBarState {
    var host by mutableStateOf("")
    /** The page's URL (its icon). */
    var url by mutableStateOf("")
    /** The site asks for its desktop version. */
    var desktopSite by mutableStateOf(false)
    var canGoBack by mutableStateOf(false)
    var canGoForward by mutableStateOf(false)
    var incognito by mutableStateOf(false)
    var tabCount by mutableStateOf(0)
    /** The active space's emoji, or its initial. */
    var spaceLabel by mutableStateOf("")
    /** The active space's tint ("#rrggbb"), or empty. */
    var spaceTint by mutableStateOf("")
    /** Reader mode: the page reads as an article, and the tab is in Reader. */
    var readerable by mutableStateOf(false)
    var inReader by mutableStateOf(false)
    /** The sidebar is a pane beside the page (wide windows): the bar has its button. */
    var sidebarDocked by mutableStateOf(false)
    /** The docked pane is showing (the button hides it). */
    var sidebarShown by mutableStateOf(false)
    /** A phone's bar has the sidebar's button (Settings → Sidebar Button, SidebarButton). */
    var sidebarButton by mutableStateOf(true)
}
