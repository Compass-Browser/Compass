// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import android.graphics.Rect;

/**
 * Where a split's panes go, and the lines between them (SplitView; docs/design/sidebar.md, "Split
 * layouts"): in a row, a column, or a grid of two rows whose second holds one pane across the
 * split, or two. As the desktop's MultiContentsView and the iPad's SplitPaneGeometry lay them out.
 */
final class SplitGeometry {
    static final int SIDE_BY_SIDE = 0;
    static final int STACKED = 1;
    static final int GRID = 2;

    /** A line between panes. */
    static final class Divider {
        /** In a row or column, the line after pane |id|; in a grid, 0 the column, 1 the row. */
        final int id;
        /** A column line, dragged sideways; else a row line, dragged up and down. */
        final boolean vertical;
        /** The line (its position) and how far it runs. */
        final int position;
        final int from;
        final int to;

        Divider(int id, boolean vertical, int position, int from, int to) {
            this.id = id;
            this.vertical = vertical;
            this.position = position;
            this.from = from;
            this.to = to;
        }
    }

    final int layout;
    final int count;
    final int width;
    final int height;
    final Rect[] panes;
    final Divider[] dividers;

    /**
     * |fractions|: one per pane in a row or a column; the first column's width and the first row's
     * height in a grid. Others than that many mean equal sizes.
     */
    SplitGeometry(int layout, int count, double[] fractions, int width, int height) {
        this.layout = layout == GRID && count < 3 ? SIDE_BY_SIDE : layout;
        this.count = Math.max(count, 1);
        this.width = width;
        this.height = height;
        double[] f =
                fractions != null && fractions.length == fractionCount(this.layout, this.count)
                        ? fractions
                        : equal(this.layout, this.count);
        if (this.layout == GRID) {
            int left = (int) Math.round(width * f[0]);
            int top = (int) Math.round(height * f[1]);
            boolean four = this.count >= 4;
            panes =
                    four
                            ? new Rect[] {
                                new Rect(0, 0, left, top),
                                new Rect(left, 0, width, top),
                                new Rect(0, top, left, height),
                                new Rect(left, top, width, height)
                            }
                            : new Rect[] {
                                new Rect(0, 0, left, top),
                                new Rect(left, 0, width, top),
                                new Rect(0, top, width, height)
                            };
            dividers =
                    new Divider[] {
                        new Divider(0, true, left, 0, four ? height : top),
                        new Divider(1, false, top, 0, width)
                    };
            return;
        }
        boolean row = this.layout == SIDE_BY_SIDE;
        int length = row ? width : height;
        panes = new Rect[this.count];
        dividers = new Divider[this.count - 1];
        int offset = 0;
        for (int i = 0; i < this.count; i++) {
            int end = i == this.count - 1 ? length : offset + (int) Math.round(length * f[i]);
            panes[i] = row ? new Rect(offset, 0, end, height) : new Rect(0, offset, width, end);
            if (i < this.count - 1) dividers[i] = new Divider(i, row, end, 0, row ? height : width);
            offset = end;
        }
    }

    static int fractionCount(int layout, int count) {
        return layout == GRID ? 2 : count;
    }

    static double[] equal(int layout, int count) {
        int n = fractionCount(layout, count);
        double[] f = new double[n];
        java.util.Arrays.fill(f, 1.0 / n);
        return f;
    }

    /**
     * The fractions after divider |id| is dragged to |position| (along its axis): the two panes
     * beside it share their length anew, each at least |minPx| (or half of it).
     */
    double[] fractionsAfterDrag(int id, float position, int minPx) {
        if (layout == GRID) {
            double[] f = {
                panes[0].width() / (double) Math.max(1, width),
                panes[0].height() / (double) Math.max(1, height)
            };
            int total = id == 0 ? width : height;
            int least = Math.min(minPx, total / 2);
            f[id == 0 ? 0 : 1] = Math.max(least, Math.min(total - least, position)) / Math.max(1.0, total);
            return f;
        }
        boolean row = layout == SIDE_BY_SIDE;
        int length = row ? width : height;
        if (id < 0 || id + 1 >= panes.length || length <= 0) return equal(layout, count);
        double[] sizes = new double[panes.length];
        for (int i = 0; i < panes.length; i++) {
            sizes[i] = row ? panes[i].width() : panes[i].height();
        }
        int start = row ? panes[id].left : panes[id].top;
        double pair = sizes[id] + sizes[id + 1];
        double least = Math.min(minPx, pair / 2);
        double first = Math.max(least, Math.min(pair - least, position - start));
        sizes[id] = first;
        sizes[id + 1] = pair - first;
        double[] f = new double[sizes.length];
        for (int i = 0; i < sizes.length; i++) f[i] = sizes[i] / length;
        return f;
    }

    /** |fractions| as shares in tenths of a percent (SpacesBridge.setSplitLayout()). */
    static int[] shareTenths(double[] fractions) {
        int[] tenths = new int[fractions.length];
        for (int i = 0; i < fractions.length; i++) {
            tenths[i] = (int) Math.round(fractions[i] * 1000);
        }
        return tenths;
    }
}
