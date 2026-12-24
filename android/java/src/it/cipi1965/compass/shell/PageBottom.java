// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import android.app.Activity;

import org.chromium.base.Callback;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.common.ChromeIsolatedWorldIds;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.ui.edge_to_edge.EdgeToEdgeUtils;
import org.chromium.components.browser_ui.display_cutout.DisplayCutoutController;
import org.chromium.components.browser_ui.display_cutout.DisplayCutoutController.SafeAreaInsetsTracker;
import org.chromium.content_public.browser.RenderFrameHost;
import org.chromium.content_public.browser.WebContents;

/**
 * Whether a page ends above the bar instead of running under it (docs/design/android.md, "The bar",
 * "Pages that don't scroll"). A page that scrolls slides the bar away on the way to its bottom;
 * one that doesn't (a video player, an app as tall as the window) would keep its last row, its
 * controls, under the bar.
 */
@NullMarked
final class PageBottom {
    // How far the user can scroll the page, dp. The viewport scrolls as the root element says, or
    // the body where the root says nothing (CSS Overflow, "Overflow Viewport Propagation").
    private static final String SCRIPT =
            """
            (() => {
              const page = document.scrollingElement || document.documentElement;
              if (!page) return null;
              let overflow = getComputedStyle(document.documentElement).overflowY;
              if (overflow === 'visible' && document.body) {
                overflow = getComputedStyle(document.body).overflowY;
              }
              if (overflow === 'hidden' || overflow === 'clip') return 0;
              // A page made for a computer is wider than the window, and shown smaller.
              const scale = visualViewport ? visualViewport.scale : 1;
              return Math.max(0, page.scrollHeight - innerHeight) * scale;
            })()
            """;

    private PageBottom() {}

    /** Asks |contents|' page how far it scrolls (dp); null when it can't say. */
    static void ask(WebContents contents, Callback<@Nullable Double> callback) {
        RenderFrameHost frame = contents.getMainFrame();
        if (frame == null || !frame.isRenderFrameLive()) {
            callback.onResult(null);
            return;
        }
        // A world of its own: the page can't see the script, nor change it.
        frame.executeJavaScriptInIsolatedWorld(
                SCRIPT,
                ChromeIsolatedWorldIds.ISOLATED_WORLD_ID_CHROME_INTERNAL,
                json -> callback.onResult(parse(json)));
    }

    static @Nullable Double parse(@Nullable String json) {
        if (json == null) return null;
        try {
            return Double.valueOf(json);
        } catch (NumberFormatException e) {
            return null;
        }
    }

    /**
     * Whether |tab|'s page keeps its bottom clear of the bar by its safe area, which counts the
     * bar (viewport-fit=cover). Chrome takes a bar the page ends above off that area only on some
     * devices: on the others (three-button navigation, some tablets) the page would move its
     * bottom up twice.
     */
    static boolean keepsClearItself(Activity activity, Tab tab) {
        SafeAreaInsetsTracker safeArea = DisplayCutoutController.getSafeAreaInsetsTracker(tab);
        return safeArea != null
                && safeArea.isViewportFitCover()
                && !EdgeToEdgeUtils.isEdgeToEdgeBottomChinSupportedByDevice(activity);
    }

    /**
     * Whether a page that scrolls by |scroll| ends above the bar, |bar| high (dp); |now|: it does
     * already. It's then shorter by the bar, so it may scroll by that much without being a page
     * that scrolls.
     */
    static boolean endsAboveBar(boolean now, double scroll, int bar) {
        return scroll < 1 || (now && scroll < bar + 1);
    }
}
