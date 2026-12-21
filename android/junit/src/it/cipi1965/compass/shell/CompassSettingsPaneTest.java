// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.util.Set;

/** Settings usage (docs/design/analytics.md, "Android"): each row's desktop pane. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class CompassSettingsPaneTest {
    // analytics_prefs.h's kSettingsPanes.
    private static final Set<String> PANES =
            Set.of(
                    "you",
                    "profiles",
                    "design",
                    "tabs",
                    "ai",
                    "shortcuts",
                    "extensions",
                    "privacy",
                    "passwords",
                    "system");

    @Test
    public void everyRowButAWebPageHasADesktopPane() {
        for (CompassSettingsUi.Row row : CompassSettingsUi.Row.values()) {
            String pane = CompassSettings.paneOf(row);
            if (row == CompassSettingsUi.Row.PRIVACY_POLICY) {
                assertNull(pane);
            } else {
                assertTrue(row + " -> " + pane, PANES.contains(pane));
            }
        }
    }

    @Test
    public void mapsToTheClosestPane() {
        assertEquals("you", CompassSettings.paneOf(CompassSettingsUi.Row.SYNC));
        assertEquals("tabs", CompassSettings.paneOf(CompassSettingsUi.Row.SITES_IN_SPACES));
        assertEquals("passwords", CompassSettings.paneOf(CompassSettingsUi.Row.PASSWORDS));
        assertEquals("ai", CompassSettings.paneOf(CompassSettingsUi.Row.CLAUDE));
        assertEquals("privacy", CompassSettings.paneOf(CompassSettingsUi.Row.AD_BLOCKER));
        assertEquals("system", CompassSettings.paneOf(CompassSettingsUi.Row.LANGUAGES));
    }
}
