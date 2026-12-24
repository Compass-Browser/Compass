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

import org.chromium.base.test.BaseRobolectricTestRunner;

/** Which pages end above the bar (PageBottom). */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class PageBottomTest {
    private static final int BAR = 62;

    @Test
    public void onlyAPageThatDoesNotScrollEndsAboveTheBar() {
        assertTrue(PageBottom.endsAboveBar(false, 0, BAR));
        // A fraction of a pixel isn't scrolling.
        assertTrue(PageBottom.endsAboveBar(false, 0.4, BAR));
        assertFalse(PageBottom.endsAboveBar(false, 1, BAR));
        assertFalse(PageBottom.endsAboveBar(false, 3000, BAR));
    }

    @Test
    public void theAnswerHoldsOnceThePageIsShorter() {
        // As tall as the whole window: it scrolls by the bar now that it ends above it.
        assertTrue(PageBottom.endsAboveBar(true, BAR, BAR));
        // It scrolled before too, and does by the bar more.
        assertFalse(PageBottom.endsAboveBar(true, BAR + 1, BAR));
        assertFalse(PageBottom.endsAboveBar(false, 1, BAR));
    }

    @Test
    public void readsThePagesAnswer() {
        assertEquals(12.5, PageBottom.parse("12.5"), 0);
        assertEquals(0, PageBottom.parse("0"), 0);
        assertNull(PageBottom.parse("null"));
        assertNull(PageBottom.parse(""));
        assertNull(PageBottom.parse(null));
    }
}
