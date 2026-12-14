// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;

import android.graphics.Rect;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

/** Split layouts on a tablet (docs/design/sidebar.md, "Split layouts"): where panes go. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class SplitGeometryTest {
    @Test
    public void rowsAndColumnsFollowTheirFractions() {
        SplitGeometry row =
                new SplitGeometry(SplitGeometry.SIDE_BY_SIDE, 3, new double[] {0.5, 0.25, 0.25}, 1000, 600);
        assertEquals(new Rect(0, 0, 500, 600), row.panes[0]);
        assertEquals(new Rect(500, 0, 750, 600), row.panes[1]);
        assertEquals(new Rect(750, 0, 1000, 600), row.panes[2]);
        assertEquals(2, row.dividers.length);
        assertEquals(500, row.dividers[0].position);

        // Fractions that don't fit: equal.
        SplitGeometry column = new SplitGeometry(SplitGeometry.STACKED, 2, new double[] {1}, 800, 1000);
        assertEquals(new Rect(0, 0, 800, 500), column.panes[0]);
        assertEquals(new Rect(0, 500, 800, 1000), column.panes[1]);
    }

    @Test
    public void gridsOfThreeAndFour() {
        SplitGeometry four =
                new SplitGeometry(SplitGeometry.GRID, 4, new double[] {0.4, 0.5}, 1000, 800);
        assertEquals(new Rect(0, 0, 400, 400), four.panes[0]);
        assertEquals(new Rect(400, 0, 1000, 400), four.panes[1]);
        assertEquals(new Rect(0, 400, 400, 800), four.panes[2]);
        assertEquals(new Rect(400, 400, 1000, 800), four.panes[3]);
        assertEquals(800, four.dividers[0].to);

        // Three: two above one across the bottom; the column line only down the top row.
        SplitGeometry three =
                new SplitGeometry(SplitGeometry.GRID, 3, new double[] {0.4, 0.5}, 1000, 800);
        assertEquals(new Rect(0, 400, 1000, 800), three.panes[2]);
        assertEquals(400, three.dividers[0].to);

        // Two: side by side.
        SplitGeometry two = new SplitGeometry(SplitGeometry.GRID, 2, null, 1000, 800);
        assertEquals(SplitGeometry.SIDE_BY_SIDE, two.layout);
    }

    @Test
    public void draggingALineSharesItsPanesAnew() {
        SplitGeometry row = new SplitGeometry(SplitGeometry.SIDE_BY_SIDE, 3, null, 900, 600);
        double[] f = row.fractionsAfterDrag(0, 450, 100);
        assertEquals(0.5, f[0], 1e-9);
        assertEquals(1.0 / 6, f[1], 1e-9);
        // Not under the smallest size.
        f = row.fractionsAfterDrag(0, 590, 100);
        assertEquals(500.0 / 900, f[0], 1e-9);

        SplitGeometry grid = new SplitGeometry(SplitGeometry.GRID, 4, null, 1000, 800);
        f = grid.fractionsAfterDrag(1, 200, 100);
        assertEquals(0.5, f[0], 1e-9);
        assertEquals(0.25, f[1], 1e-9);
        assertArrayEquals(new int[] {500, 250}, SplitGeometry.shareTenths(f));
    }
}
