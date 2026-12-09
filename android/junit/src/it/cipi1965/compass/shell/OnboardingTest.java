// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;

import kotlin.Pair;

/** The first-run onboarding's rules (Onboarding.kt): when it shows, and its steps. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class OnboardingTest {
    @Test
    public void onlyAFreshInstallShowsIt() {
        assertTrue(Onboarding.shows(false, null, true));
        // Once closed, never again.
        assertFalse(Onboarding.shows(true, null, true));
        // An update: What's new recorded a version, or the package was updated.
        assertFalse(Onboarding.shows(false, "20261201.1200", true));
        assertFalse(Onboarding.shows(false, null, false));
        // --compass-force-onboarding.
        assertTrue(Onboarding.shows(true, "20261201.1200", false, true));
    }

    @Test
    public void markDoneSticks() {
        assertFalse(
                ContextUtils.getAppSharedPreferences().getBoolean(Onboarding.DONE_PREF, false));
        Onboarding.markDone();
        assertTrue(ContextUtils.getAppSharedPreferences().getBoolean(Onboarding.DONE_PREF, false));
    }

    @Test
    public void stepsAndPositions() {
        assertEquals(Onboarding.Step.WELCOME, Onboarding.STEPS.get(0));
        assertEquals(Onboarding.Step.DONE, Onboarding.STEPS.get(Onboarding.STEPS.size() - 1));
        assertNull(Onboarding.position(Onboarding.Step.WELCOME));
        assertNull(Onboarding.position(Onboarding.Step.DONE));
        assertEquals(new Pair<>(1, 5), Onboarding.position(Onboarding.Step.DEFAULT_BROWSER));
        assertEquals(new Pair<>(5, 5), Onboarding.position(Onboarding.Step.AI));
        assertEquals(Onboarding.Step.DEFAULT_BROWSER, Onboarding.next(Onboarding.Step.WELCOME));
        assertNull(Onboarding.next(Onboarding.Step.DONE));
        assertEquals(Onboarding.Step.DEFAULT_BROWSER, Onboarding.previous(Onboarding.Step.SPACE));
        assertNull(Onboarding.previous(Onboarding.Step.WELCOME));
        assertTrue(Onboarding.Step.SYNC.getOpensScreen());
        assertTrue(Onboarding.Step.AI.getOpensScreen());
        assertFalse(Onboarding.Step.AD_BLOCKING.getOpensScreen());
    }
}
