// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import org.chromium.base.ContextUtils;

/**
 * Settings → Sidebar Button, as the iOS app's (AppModel.swift, SidebarButton): the bar's button
 * that opens the sidebar on a phone (issue #30), on unless taken away for the swipe up on the
 * address alone. A wide window's bar always has the docked pane's button.
 */
public class SidebarButton {
    private static final String PREF = "compass_sidebar_button";

    private SidebarButton() {}

    public static boolean isShown() {
        return ContextUtils.getAppSharedPreferences().getBoolean(PREF, true);
    }

    /** Changes the setting, and every window's bar with it. */
    public static void setShown(boolean shown) {
        ContextUtils.getAppSharedPreferences().edit().putBoolean(PREF, shown).apply();
        CompassBar.onSidebarButtonChanged();
    }
}
