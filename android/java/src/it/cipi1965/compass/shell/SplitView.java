// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import android.graphics.Color;
import android.graphics.Rect;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;

import androidx.coordinatorlayout.widget.CoordinatorLayout;

import org.chromium.base.Callback;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.browser_controls.TopControlLayer;
import org.chromium.chrome.browser.browser_controls.TopControlsStacker;
import org.chromium.chrome.browser.browser_controls.TopControlsStacker.TopControlType;
import org.chromium.chrome.browser.browser_controls.TopControlsStacker.TopControlVisibility;
import org.chromium.chrome.browser.compositor.CompositorViewHolder;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabObserver;
import org.chromium.chrome.browser.tab.TabSelectionType;
import org.chromium.chrome.browser.tabmodel.TabModel;
import org.chromium.chrome.browser.tabmodel.TabModelUtils;
import org.chromium.components.embedder_support.view.ContentView;
import org.chromium.components.thinwebview.ThinWebView;
import org.chromium.components.thinwebview.ThinWebViewAttachParams;
import org.chromium.components.thinwebview.ThinWebViewConstraints;
import org.chromium.components.thinwebview.ThinWebViewFactory;
import org.chromium.content_public.browser.Visibility;
import org.chromium.content_public.browser.WebContents;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Splits (docs/design/android.md, "Splits"). The shown tab's entry is a pane of a split. On a phone
 * a split of two shows both panes, one above the other (side by side in landscape), and a split of
 * three or four one pane at a time under a pane picker. In a wide window (a docked sidebar) every
 * pane shows, laid out as the split's entry says (docs/design/sidebar.md, "Split layouts"): side
 * by side, stacked, or in a grid, at its sizes, which the lines between panes change; when that
 * doesn't fit, as on a phone. Each pane is under a title strip, the front one outlined; a tap on
 * another's strip brings it to the front, a long press drags it along the split.
 *
 * <p>Chrome draws one tab, the window's active one: the front pane. The space the other panes take
 * is Chrome's browser controls' (a top layer here, CompassBar's bottom layer) and insets
 * CompositorViewHolder leaves beside the page: together they leave the front pane's rectangle. The
 * other panes' pages are borrowed into ThinWebViews there, each with a compositor of its own; they
 * keep their tabs (their delegates, their helpers, their places in the tab model) and go back to
 * the window when their tab is shown.
 */
public class SplitView implements SplitUi.Listener {
    private static final int STRIP_DP = 36;
    private static final int PICKER_DP = 52;
    // The smallest share a pane of a phone's split of two can be resized to.
    private static final float MIN_SHARE = 0.2f;
    // A wide window lays a split out as its entry says while each pane gets this much.
    private static final int MIN_PANE_WIDTH_DP = 280;
    private static final int MIN_PANE_HEIGHT_DP = 200;
    // The smallest a pane gets while the user resizes, in a wide window.
    private static final int MIN_RESIZE_DP = 120;

    private final ChromeTabbedActivity mActivity;
    private final ViewGroup mCoordinator;
    private final Spaces mSpaces;
    // CompassBar's bottom layer's height: Chrome's page ends above it.
    private final Callback<Integer> mBottomHeight;
    private final SplitUi.State mState = new SplitUi.State();
    private final View mOverlay;
    // Where the other panes' pages go: under the overlay, over Chrome's page.
    private final int mHostIndex;
    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private final float mDensity;

    private int mTopHeight;
    private final TopControlLayer mTopLayer =
            new TopControlLayer() {
                @Override
                public @TopControlType int getTopControlType() {
                    return TopControlType.COMPASS_SPLIT;
                }

                @Override
                public int getTopControlHeight() {
                    return mTopHeight;
                }

                @Override
                public @TopControlVisibility int getTopControlVisibility() {
                    return mTopHeight > 0
                            ? TopControlVisibility.VISIBLE
                            : TopControlVisibility.HIDDEN;
                }

                @Override
                public @TopControlsStacker.ScrollBehavior int getScrollBehavior() {
                    return TopControlsStacker.ScrollBehavior.NEVER_SCROLLABLE;
                }
            };
    private final @Nullable TopControlsStacker mTopControls;

    /** A page borrowed from its tab, and the view it shows in. */
    private static final class Borrowed {
        final Tab tab;
        final ThinWebView view;
        final FrameLayout host;

        Borrowed(Tab tab, ThinWebView view, FrameLayout host) {
            this.tab = tab;
            this.view = view;
            this.host = host;
        }
    }

    // By tab ID.
    private final Map<Integer, Borrowed> mBorrowed = new HashMap<>();
    // A phone's split of two: its first pane's share of the window, by split (kept while the app
    // runs, not saved: the phone lays panes out by itself).
    private final Map<String, Float> mShares = new HashMap<>();
    private @Nullable String mSplitId;
    // The split's geometry in a wide window that lays it out as its entry says, else null.
    private @Nullable SplitGeometry mGeometry;
    // The sizes while the user drags a line in a wide window, saved when the drag ends.
    private double @Nullable [] mResizing;
    // Panes whose page is opening in a background tab, so it's asked once.
    private final Set<String> mOpening = new HashSet<>();
    private boolean mUpdatePosted;

    private final TabObserver mBorrowedObserver =
            new TabObserver() {
                // Chrome is about to show it: it goes back to the window first.
                @Override
                public void onShown(Tab tab, @TabSelectionType int type) {
                    release(tab);
                }

                @Override
                public void onClosingStateChanged(Tab tab, boolean closing) {
                    if (closing) release(tab);
                }

                @Override
                public void onDestroyed(Tab tab) {
                    release(tab);
                }

                @Override
                public void onContentChanged(Tab tab) {
                    // A new WebContents (a crash, a prerender): borrow that one.
                    release(tab);
                    postUpdate();
                }
            };

    public SplitView(
            ChromeTabbedActivity activity,
            ViewGroup coordinator,
            View bar,
            Spaces spaces,
            Callback<Integer> bottomHeight) {
        mActivity = activity;
        mCoordinator = coordinator;
        mSpaces = spaces;
        mBottomHeight = bottomHeight;
        mDensity = activity.getResources().getDisplayMetrics().density;
        mOverlay = SplitUi.createView(activity, activity, activity, mState, this);
        // Under the bar, which floats over the bottom pane; the strips over the pages.
        int at = Math.max(0, coordinator.indexOfChild(bar));
        coordinator.addView(
                mOverlay,
                at,
                new CoordinatorLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        mHostIndex = at;
        coordinator.addOnLayoutChangeListener(
                (v, l, t, r, b, ol, ot, or, ob) -> {
                    if (r - l != or - ol || b - t != ob - ot) postUpdate();
                });
        mTopControls = activity.getRootUiCoordinatorForTesting().getTopControlsStacker();
        if (mTopControls != null) mTopControls.addControl(mTopLayer);
    }

    public boolean isShowing() {
        return mState.getMode() != SplitUi.Mode.NONE;
    }

    /** The shown tab, the spaces or the window's size changed: what the window shows follows. */
    public void postUpdate() {
        if (mUpdatePosted) return;
        mUpdatePosted = true;
        mHandler.post(
                () -> {
                    mUpdatePosted = false;
                    update();
                });
    }

    /** The space's accent, which outlines the front pane. */
    public void setAccent(int argb) {
        mState.setAccent(argb);
    }

    public void destroy() {
        clear();
        if (mTopControls != null) mTopControls.removeControl(mTopLayer);
        mHandler.removeCallbacksAndMessages(null);
    }

    private int px(int dp) {
        return Math.round(dp * mDensity);
    }

    private void update() {
        Tab front = mActivity.getActivityTab();
        SidebarState.Node split =
                front == null
                                || front.isIncognito()
                                // A page went fullscreen: the window is its own.
                                || mActivity.getFullscreenManager().getPersistentFullscreenMode()
                        ? null
                        : mSpaces.state().splitOf(front.getId());
        if (split == null || split.children.size() < 2) {
            clear();
            return;
        }
        if (!split.id.equals(mSplitId)) mResizing = null;
        mSplitId = split.id;
        int width = mCoordinator.getWidth();
        int height = mCoordinator.getHeight();
        if (width == 0 || height == 0) return;
        int strip = px(STRIP_DP);
        List<SidebarState.Node> panes = split.children;
        int frontIndex = 0;
        for (int i = 0; i < panes.size(); i++) {
            if (panes.get(i).tab == front.getId()) frontIndex = i;
        }

        // A wide window: as the entry says, while it fits.
        mGeometry = null;
        if (mSpaces.isDocked() && fits(split.shownLayout, panes.size(), width, height)) {
            double[] fractions = mResizing;
            if (fractions == null
                    && split.fractions.size()
                            == SplitGeometry.fractionCount(split.shownLayout, panes.size())) {
                fractions = new double[split.fractions.size()];
                for (int i = 0; i < fractions.length; i++) fractions[i] = split.fractions.get(i);
            }
            mGeometry =
                    new SplitGeometry(split.shownLayout, panes.size(), fractions, width, height);
            List<SplitUi.Divider> dividers = new ArrayList<>();
            for (SplitGeometry.Divider d : mGeometry.dividers) {
                dividers.add(new SplitUi.Divider(d.id, d.vertical, d.position, d.from, d.to));
            }
            showTogether(panes, frontIndex, mGeometry.panes, mGeometry.layout, dividers, strip);
            return;
        }

        if (panes.size() > 2) {
            // One pane at a time, under the picker.
            releaseAll();
            int picker = px(PICKER_DP);
            List<SplitUi.Pane> shown = new ArrayList<>();
            for (int i = 0; i < panes.size(); i++) {
                SidebarState.Node pane = panes.get(i);
                shown.add(
                        new SplitUi.Pane(
                                pane.id, pane.title, pane.url, i == frontIndex, new Rect()));
            }
            mState.show(SplitUi.Mode.PICKER, shown, strip, picker);
            setInsets(picker, 0, 0, 0);
            return;
        }

        // A phone's split of two: by the window's shape.
        boolean sideBySide = width > height;
        Float stored = mShares.get(split.id);
        float share = stored != null ? stored : 0.5f;
        Rect[] rects = new Rect[2];
        List<SplitUi.Divider> dividers = new ArrayList<>();
        if (sideBySide) {
            int line = Math.round(width * share);
            rects[0] = new Rect(0, 0, line, height);
            rects[1] = new Rect(line, 0, width, height);
            dividers.add(new SplitUi.Divider(0, true, line, 0, height));
        } else {
            int line = Math.round(height * share);
            rects[0] = new Rect(0, 0, width, line);
            rects[1] = new Rect(0, line, width, height);
            dividers.add(new SplitUi.Divider(0, false, line, 0, width));
        }
        showTogether(
                panes,
                frontIndex,
                rects,
                sideBySide ? SplitGeometry.SIDE_BY_SIDE : SplitGeometry.STACKED,
                dividers,
                strip);
    }

    /** Whether |layout| gives each of |count| panes enough of a |width| by |height| window. */
    private boolean fits(int layout, int count, int width, int height) {
        int minWidth = px(MIN_PANE_WIDTH_DP);
        int minHeight = px(MIN_PANE_HEIGHT_DP);
        switch (layout) {
            case SplitGeometry.STACKED:
                return height >= count * minHeight;
            case SplitGeometry.GRID:
                return width >= 2 * minWidth && height >= 2 * minHeight;
            default:
                return width >= count * minWidth;
        }
    }

    /** Every pane at |rects|: the front one Chrome's, the others borrowed. */
    private void showTogether(
            List<SidebarState.Node> panes,
            int frontIndex,
            Rect[] rects,
            int layout,
            List<SplitUi.Divider> dividers,
            int strip) {
        int width = mCoordinator.getWidth();
        int height = mCoordinator.getHeight();
        List<SplitUi.Pane> shown = new ArrayList<>();
        for (int i = 0; i < panes.size(); i++) {
            SidebarState.Node pane = panes.get(i);
            shown.add(new SplitUi.Pane(pane.id, pane.title, pane.url, i == frontIndex, rects[i]));
        }
        mState.setLayout(layout);
        mState.setDividers(dividers);
        mState.show(SplitUi.Mode.TOGETHER, shown, strip, 0);

        // The front pane's page is Chrome's: the rest of the window goes to its controls.
        Rect page = rects[frontIndex];
        setInsets(page.top + strip, height - page.bottom, page.left, width - page.right);

        // The other panes' pages, below their strips; a tab opens in the background if it has none.
        Set<Integer> keep = new HashSet<>();
        for (int i = 0; i < panes.size(); i++) {
            if (i == frontIndex) continue;
            SidebarState.Node other = panes.get(i);
            Tab otherTab = other.tab >= 0 ? tabById(other.tab) : null;
            if (otherTab == null) {
                if (other.tab < 0 && mOpening.add(other.id)) {
                    mSpaces.openInBackground(other.id, other.url);
                }
                continue;
            }
            mOpening.remove(other.id);
            Rect rect = rects[i];
            if (borrow(otherTab, rect.left, rect.top + strip, rect.width(), rect.height() - strip)) {
                keep.add(otherTab.getId());
            }
        }
        for (Integer id : new ArrayList<>(mBorrowed.keySet())) {
            if (!keep.contains(id)) release(mBorrowed.get(id).tab);
        }
    }

    private @Nullable Tab tabById(int id) {
        TabModel model = mActivity.getTabModelSelector().getModel(false);
        return model.getTabById(id);
    }

    // Top controls' height, CompassBar's bottom layer's, and the widths beside the page.
    private void setInsets(int top, int bottom, int left, int right) {
        if (mTopHeight != top) {
            mTopHeight = top;
            if (mTopControls != null) mTopControls.requestLayerUpdateSync(false);
        }
        mBottomHeight.onResult(bottom);
        CompositorViewHolder holder = mActivity.getCompositorViewHolderSupplier().get();
        if (holder != null) holder.setCompassSideInsets(left, right);
    }

    private void clear() {
        mSplitId = null;
        mGeometry = null;
        mResizing = null;
        mState.hide();
        releaseAll();
        mOpening.clear();
        setInsets(0, 0, 0, 0);
    }

    /**
     * Shows |tab|'s page at the given place (px, in the coordinator); whether it shows (or will,
     * once Chrome lets it go).
     */
    private boolean borrow(Tab tab, int left, int top, int width, int height) {
        Borrowed borrowed = mBorrowed.get(tab.getId());
        if (borrowed == null) {
            // A tab restored frozen gets its page now.
            if (tab.getWebContents() == null) tab.loadIfNeeded(/* forceBackingSize= */ false);
            WebContents contents = tab.getWebContents();
            ContentView contentView = tab.getContentView();
            if (contents == null || contentView == null || tab == mActivity.getActivityTab()) {
                return false;
            }
            // Still the window's (it was just in front): once Chrome lets it go.
            if (contentView.getParent() != null) {
                mHandler.postDelayed(this::postUpdate, 50);
                return false;
            }
            ThinWebViewConstraints constraints = new ThinWebViewConstraints();
            constraints.supportsOpacity = true;
            constraints.backgroundColor = Color.WHITE;
            ThinWebView view =
                    ThinWebViewFactory.create(
                            mActivity,
                            constraints,
                            mActivity.getWindowAndroid().getIntentRequestTracker(),
                            /* enablePermissionRequests= */ true);
            // No delegate: the page keeps its tab's.
            view.attachWebContents(
                    contents, contentView, new ThinWebViewAttachParams.Builder().build());
            FrameLayout host = new FrameLayout(mActivity);
            host.addView(
                    view.getView(),
                    new FrameLayout.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT,
                            ViewGroup.LayoutParams.MATCH_PARENT));
            mCoordinator.addView(host, mHostIndex, new CoordinatorLayout.LayoutParams(0, 0));
            borrowed = new Borrowed(tab, view, host);
            mBorrowed.put(tab.getId(), borrowed);
            tab.addObserver(mBorrowedObserver);
        }
        CoordinatorLayout.LayoutParams params =
                (CoordinatorLayout.LayoutParams) borrowed.host.getLayoutParams();
        if (params.width != width
                || params.height != height
                || params.leftMargin != left
                || params.topMargin != top) {
            params.width = width;
            params.height = height;
            params.leftMargin = left;
            params.topMargin = top;
            borrowed.host.setLayoutParams(params);
        }
        return true;
    }

    private void releaseAll() {
        for (Borrowed borrowed : new ArrayList<>(mBorrowed.values())) release(borrowed.tab);
    }

    /** A borrowed page goes back to the window, hidden unless it's the shown tab. */
    private void release(Tab tab) {
        Borrowed borrowed = mBorrowed.remove(tab.getId());
        if (borrowed == null) return;
        mCoordinator.removeView(borrowed.host);
        tab.removeObserver(mBorrowedObserver);
        WebContents contents = tab.getWebContents();
        boolean live = contents != null && !contents.isDestroyed();
        // Back to the window before the ThinWebView's own window goes.
        if (live) contents.setTopLevelNativeWindow(mActivity.getWindowAndroid());
        borrowed.view.destroy();
        // Its layer, which the ThinWebView's compositor took, goes back where Chrome draws it.
        if (live) SplitBridge.returnLayerToTab(contents);
        if (live && mActivity.getActivityTab() != tab && !tab.isClosing()) {
            contents.updateWebContentsVisibility(Visibility.HIDDEN);
        }
    }

    // SplitUi.Listener:

    @Override
    public void onResize(int divider, float position) {
        if (mSplitId == null) return;
        if (mGeometry != null) {
            mResizing = mGeometry.fractionsAfterDrag(divider, position, px(MIN_RESIZE_DP));
        } else {
            // A phone's split of two.
            int width = mCoordinator.getWidth();
            int height = mCoordinator.getHeight();
            int total = width > height ? width : height;
            if (total <= 0) return;
            float fraction = position / total;
            mShares.put(mSplitId, Math.max(MIN_SHARE, Math.min(1 - MIN_SHARE, fraction)));
        }
        postUpdate();
    }

    @Override
    public void onResizeEnd() {
        if (mSplitId == null || mGeometry == null || mResizing == null) return;
        // Saved and synced, in the layout it shows.
        mSpaces.setSplitShares(mSplitId, mGeometry.layout, SplitGeometry.shareTenths(mResizing));
        mResizing = null;
    }

    @Override
    public void onResetSize() {
        if (mSplitId == null) return;
        if (mGeometry != null) {
            mResizing = null;
            mSpaces.setSplitShares(mSplitId, mGeometry.layout, new int[0]);
        } else {
            mShares.remove(mSplitId);
        }
        postUpdate();
    }

    @Override
    public void onMovePane(String paneId, String beforeId) {
        if (mSplitId == null) return;
        mSpaces.onMoveNodeTo(paneId, mSplitId, beforeId);
        postUpdate();
    }

    @Override
    public void onSwapPanes(String paneId, String otherId) {
        if (mSplitId == null) return;
        SidebarState.Node split = mSpaces.state().findNode(mSplitId);
        if (split == null) return;
        List<String> order = new ArrayList<>();
        for (SidebarState.Node pane : split.children) order.add(pane.id);
        int a = order.indexOf(paneId);
        int b = order.indexOf(otherId);
        if (a < 0 || b < 0 || a == b) return;
        // Each where the other was: the later one before the earlier one's place, then the
        // earlier one before what follows the later one's place.
        String first = a < b ? paneId : otherId;
        String second = a < b ? otherId : paneId;
        int late = Math.max(a, b);
        String afterLate = late + 1 < order.size() ? order.get(late + 1) : "";
        mSpaces.onMoveNodeTo(second, mSplitId, first);
        mSpaces.onMoveNodeTo(first, mSplitId, afterLate);
        postUpdate();
    }

    @Override
    public void onFront(String paneId) {
        SidebarState.Node pane = mSpaces.state().findNode(paneId);
        if (pane == null) return;
        Tab tab = pane.tab >= 0 ? tabById(pane.tab) : null;
        if (tab == null) {
            mSpaces.onNodeClicked(pane.id, pane.url);
            return;
        }
        // It goes back to the window before Chrome shows it.
        release(tab);
        TabModelUtils.selectTabById(
                mActivity.getTabModelSelector(), tab.getId(), TabSelectionType.FROM_USER);
    }
}
