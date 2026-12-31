// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.drawable.Icon;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.PathInterpolator;
import android.widget.FrameLayout;

import androidx.coordinatorlayout.widget.CoordinatorLayout;

import it.cipi1965.compass.R;
import it.cipi1965.compass.extras.CompassIntents;
import it.cipi1965.compass.extras.ListWidgetProvider;
import it.cipi1965.compass.extras.TodayWidgetProvider;
import it.cipi1965.compass.claude.ClaudeSidebarBridge;
import it.cipi1965.compass.spaces.SpacesBridge;
import it.cipi1965.compass.sync.SyncBridge;
import it.cipi1965.compass.updates.AppUpdates;

import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.app.tabwindow.TabWindowManagerSingleton;
import org.chromium.chrome.browser.multiwindow.MultiInstanceOrchestratorFactory;
import org.chromium.chrome.browser.multiwindow.MultiWindowUtils;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabCreationState;
import org.chromium.chrome.browser.tab.TabLaunchType;
import org.chromium.chrome.browser.tab.TabSelectionType;
import org.chromium.chrome.browser.tabmodel.TabList;
import org.chromium.chrome.browser.tabmodel.TabModel;
import org.chromium.chrome.browser.tabmodel.TabModelObserver;
import org.chromium.chrome.browser.tabmodel.TabModelSelectorTabObserver;
import org.chromium.chrome.browser.tabmodel.TabModelUtils;
import org.chromium.chrome.browser.tabwindow.TabWindowInfo;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.ui.base.PageTransition;
import org.chromium.url.GURL;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

/**
 * The profile's spaces in the shell (docs/design/android.md, C2 and C3): keeps the native model
 * (SpacesBridge) in step with Chrome's regular tabs, and runs the sidebar (SidebarUi.kt).
 * Incognito tabs aren't in spaces.
 */
public class Spaces implements SidebarUi.Listener, PinPickerUi.Listener {
    // Windows at least this wide (Material's "expanded") show the sidebar as a pane.
    private static final int PANE_MIN_WINDOW_DP = 840;
    private static final int PANE_WIDTH_DP = 300;
    // The pane sliding in or out (the sidebar's button, Ctrl+S).
    private static final long PANE_ANIMATION_MS = 250;

    private final ChromeTabbedActivity mActivity;
    private final TabModel mTabs;
    private final SpacesBridge mBridge;
    private final SidebarState mState = new SidebarState();
    private final View mView;
    // The node a tab is being opened for; its didAddTab() maps it instead of adding to Today.
    private @Nullable String mOpeningNode;
    private @Nullable Runnable mOnChanged;
    private @Nullable Runnable mOnOpenSettings;
    private @Nullable Runnable mOnPaneChanged;
    private @Nullable View mPane;
    private @Nullable ValueAnimator mPaneAnimator;
    private boolean mDocked;
    // Ctrl+S put the pane away (docked windows only).
    private boolean mPaneHidden;
    private boolean mFullscreen;
    private @Nullable ViewGroup mCoordinator;
    private @Nullable FrameLayout mRoot;
    // The spaces the launcher shortcuts were made for (id, emoji and name of each).
    private String mShortcutSpaces = "";
    private final TabModelObserver mTabModelObserver;
    // A tab moving here from another window, selected when it arrives.
    private int mMovingTab = Tab.INVALID_TAB_ID;
    // The page on screen goes with the space (SpacePage). |mPageSpace|: the space it goes with
    // now; |mRestored|: Chrome's tabs are back, and the spaces in.
    private final SpacePage mPage = new SpacePage(new PageHost());
    private String mPageSpace = "";
    // The tab on screen and its entry's space, as of its selection or the last change.
    private int mPageTab = Tab.INVALID_TAB_ID;
    private String mPageTabSpace = "";
    private boolean mRestored;
    private final TabModelSelectorTabObserver mTabObserver;
    // Pin to Compass: the tab the share target opened, until its pinned entry shows up; then the
    // picker for where it goes (PinPickerUi.kt).
    private int mPinningTab = Tab.INVALID_TAB_ID;
    private final PinPickerUi.State mPinPicker = new PinPickerUi.State();
    private @Nullable String mPinnedNode;
    private @Nullable View mPinView;
    // Claude in the sidebar (docs/design/ai-sidebar.md): the window's bridge, and the toast that
    // shows how Tidy Today went.
    private @Nullable ClaudeSidebarBridge mClaude;
    private @Nullable UndoToast mToast;
    private static final long SPARKLE_MS = 1500;
    // Tidy Today's toast in the sidebar: its Undo, and how long it stays.
    private @Nullable Runnable mToastUndo;
    private static final long TOAST_MS = 8000;
    private final Runnable mHideToast = this::hideToast;

    public Spaces(ChromeTabbedActivity activity, ViewGroup parent) {
        mActivity = activity;
        mTabs = activity.getTabModelSelector().getModel(false);
        mBridge =
                new SpacesBridge(mTabs.getProfile(), this::onModelChanged, this::closeArchivedTab);

        // Tabs restored before the shell came up.
        for (int i = 0; i < mTabs.getCount(); i++) {
            Tab tab = mTabs.getTabAt(i);
            mBridge.tabOpened(tab.getId(), tab.getUrl().getSpec(), tab.getTitle(), true);
        }
        mTabModelObserver =
                new TabModelObserver() {
                    @Override
                    public void didAddTab(
                            Tab tab,
                            @TabLaunchType int type,
                            @TabCreationState int creationState,
                            boolean markedForSelection) {
                        if (tab.getId() == mMovingTab) {
                            // It keeps its entry (SpacesAndroid::TabOpened()).
                            mMovingTab = Tab.INVALID_TAB_ID;
                            mBridge.tabOpened(
                                    tab.getId(), tab.getUrl().getSpec(), tab.getTitle(), false);
                            TabModelUtils.selectTabById(
                                    mActivity.getTabModelSelector(),
                                    tab.getId(),
                                    TabSelectionType.FROM_USER);
                            return;
                        }
                        if (mOpeningNode != null) {
                            mBridge.tabOpenedForNode(tab.getId(), mOpeningNode);
                            mOpeningNode = null;
                            return;
                        }
                        boolean restored =
                                type == TabLaunchType.FROM_RESTORE
                                        || creationState == TabCreationState.FROZEN_ON_RESTORE;
                        mBridge.tabOpened(
                                tab.getId(),
                                tab.getUrl().getSpec(),
                                tab.getTitle(),
                                restored,
                                linkOpener(tab, type, markedForSelection));
                    }

                    @Override
                    public void didSelectTab(Tab tab, @TabSelectionType int type, int lastId) {
                        mBridge.tabSelected(tab.getId());
                        mPageTab = tab.getId();
                        mPageTabSpace = mBridge.spaceOfTab(mPageTab);
                        if (!mRestored) return;
                        mPage.onTabSelected(
                                tab.getId(),
                                type == TabSelectionType.FROM_CLOSE
                                        || type == TabSelectionType.FROM_EXIT);
                    }

                    @Override
                    public void didRemoveTabForClosure(Tab tab) {
                        mBridge.tabClosed(tab.getId());
                    }

                    @Override
                    public void tabClosureUndone(Tab tab) {
                        // Its Today entry went to the archive as it closed: it comes back out, at
                        // the top of Today (or a new entry, if there's none to bring back).
                        mBridge.tabClosureUndone(
                                tab.getId(), tab.getUrl().getSpec(), tab.getTitle());
                    }

                    // Not tabRemoved(): the tab moved to another window, and keeps its entry.
                };
        mTabs.addObserver(mTabModelObserver);
        mTabObserver = new TabModelSelectorTabObserver(activity.getTabModelSelector()) {
            @Override
            public void onUrlUpdated(Tab tab) {
                update(tab);
            }

            @Override
            public void onTitleUpdated(Tab tab) {
                update(tab);
            }

            private void update(Tab tab) {
                if (tab.isIncognito()) return;
                mBridge.tabUpdated(tab.getId(), tab.getUrl().getSpec(), tab.getTitle());
            }
        };

        mView = SidebarUi.createView(activity, activity, activity, activity, mState, this);
        mView.setVisibility(View.GONE);
        parent.addView(
                mView,
                new CoordinatorLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        onModelChanged();
        setUpDocking(parent);
        TabModelUtils.runOnTabStateInitialized(
                activity.getTabModelSelector(),
                selector ->
                        runWhenLoaded(
                                () -> {
                                    mRestored = true;
                                    mPage.onRestored();
                                    mPage.onUncovered();
                                }));
    }

    /** The window, for SpacePage. */
    private class PageHost implements SpacePage.Host {
        @Override
        public String shownSpace() {
            return shownSpaceId();
        }

        @Override
        public String spaceOf(int tabId) {
            return mBridge.spaceOfTab(tabId);
        }

        @Override
        public int currentTab() {
            Tab tab = TabModelUtils.getCurrentTab(mTabs);
            return tab != null ? tab.getId() : Tab.INVALID_TAB_ID;
        }

        @Override
        public boolean isCovered() {
            return !mRestored
                    || (mState.getOpen() && !mDocked)
                    || mActivity.getTabModelSelector().isIncognitoSelected();
        }

        @Override
        public void showSpaceOfTab(String spaceId) {
            mPageSpace = spaceId;
            mBridge.setActiveSpace(spaceId);
            onModelChanged();
        }

        @Override
        public boolean showLastEntry(boolean openOnly) {
            String nodeId = mBridge.lastActiveEntry(openOnly);
            if (nodeId.isEmpty()) return false;
            SidebarState.Node node = mState.findNode(nodeId);
            if (node == null) {
                // The space just changed.
                mState.update(mBridge.snapshot(), currentTabId());
                node = mState.findNode(nodeId);
            }
            return node != null && showEntry(node.id, node.url);
        }

        @Override
        public void showStartPage() {
            for (int i = 0; i < mTabs.getCount(); i++) {
                Tab tab = mTabs.getTabAt(i);
                if (tab == null || tab.isClosing() || !OnLaunch.isStartPage(tab)) continue;
                TabModelUtils.selectTabById(
                        mActivity.getTabModelSelector(), tab.getId(), TabSelectionType.FROM_USER);
                return;
            }
            mActivity.getTabCreator(false).launchNtp(TabLaunchType.FROM_CHROME_UI);
        }

        @Override
        public void post(Runnable task) {
            mView.post(task);
        }
    }

    // The window may show another space now (picked, added, removed, or gone by sync): the page
    // follows it.
    private void onSpaceMayHaveChanged() {
        String shown = shownSpaceId();
        if (shown.isEmpty() || shown.equals(mPageSpace)) return;
        String before = mPageSpace;
        mPageSpace = shown;
        if (!before.isEmpty()) mPage.onSpaceChanged(before);
    }

    // The entry of the tab on screen may have moved to another space: from its menu, by Claude, or
    // on another device.
    private void checkPageMoved() {
        Tab tab = TabModelUtils.getCurrentTab(mTabs);
        int id = tab != null ? tab.getId() : Tab.INVALID_TAB_ID;
        String space = mBridge.spaceOfTab(id);
        boolean moved = mRestored && id == mPageTab && !space.equals(mPageTabSpace);
        mPageTab = id;
        mPageTabSpace = space;
        if (moved) mPage.onEntryMoved();
    }

    /** A tab shows (CompassBar): with a regular one, no incognito tab covers the space's page. */
    public void onTabShown(@Nullable Tab tab) {
        // The start page has no entry, whose changes would tell the sidebar.
        mState.setCurrentTab(tab != null ? tab.getId() : Tab.INVALID_TAB_ID);
        if (tab != null && !tab.isIncognito()) mPage.onUncovered();
    }

    /**
     * The page a link opened in the background came from (the link's long-press "Open in new
     * tab", Ctrl+click, middle click), whose link folder it joins (docs/design/sidebar.md, "Link
     * folders"), or {@link Tab#INVALID_TAB_ID}. Links opened in the foreground, typed URLs and
     * other tabs open as before.
     */
    private static int linkOpener(
            Tab tab, @TabLaunchType int type, boolean markedForSelection) {
        if (markedForSelection) return Tab.INVALID_TAB_ID;
        if (type != TabLaunchType.FROM_LONGPRESS_BACKGROUND
                && type != TabLaunchType.FROM_LONGPRESS_BACKGROUND_IN_GROUP) {
            return Tab.INVALID_TAB_ID;
        }
        return tab.getParentId();
    }

    /** Whether the sidebar is a permanent pane (wide windows). */
    public boolean isDocked() {
        return mDocked;
    }

    /** Whether the docked pane is showing (not put away with Ctrl+S or the bar's button). */
    public boolean isPaneShown() {
        return mDocked && !mPaneHidden && !mFullscreen;
    }

    /** Runs |onChanged| now and whenever the window docks or undocks, or the pane shows or hides. */
    public void setOnPaneChanged(Runnable onChanged) {
        mOnPaneChanged = onChanged;
        onChanged.run();
    }

    private void notifyPaneChanged() {
        if (mOnPaneChanged != null) mOnPaneChanged.run();
    }

    // On wide windows (tablets, unfolded foldables, desktop windows) the sidebar is a pane next to
    // the browser, as on the desktop: Chrome's coordinator moves over by its width.
    private void setUpDocking(ViewGroup coordinator) {
        if (!(coordinator.getParent() instanceof FrameLayout root)) return;
        mCoordinator = coordinator;
        mRoot = root;
        root.addOnLayoutChangeListener(
                (v, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> {
                    if (right - left != oldRight - oldLeft) v.post(this::updateDocking);
                });
        updateDocking();
    }

    private void updateDocking() {
        if (mCoordinator == null || mRoot == null || mRoot.getWidth() == 0) return;
        float density = mActivity.getResources().getDisplayMetrics().density;
        boolean dock = mRoot.getWidth() / density >= PANE_MIN_WINDOW_DP;
        if (dock != mDocked) {
            mDocked = dock;
            if (dock) onDismiss();
        }
        showPane(isPaneShown());
        mState.setSplitLayouts(mDocked);
        notifyPaneChanged();
    }

    /** A page went fullscreen, or back: it takes the docked pane's place too. */
    public void setFullscreen(boolean fullscreen) {
        mFullscreen = fullscreen;
        if (mCoordinator != null) updateDocking();
    }

    private void showPane(boolean show) {
        showPane(show, /* animate= */ false);
    }

    /**
     * Shows or hides the docked pane. Animated (the sidebar's button, Ctrl+S), the pane slides in
     * from the start edge as the page narrows, and back; a window that docks or undocks changes at
     * once. Follows the system's animator duration scale (off: no animation).
     */
    private void showPane(boolean show, boolean animate) {
        assert mCoordinator != null && mRoot != null;
        if (mPaneAnimator != null) {
            // From where it is now, the other way.
            mPaneAnimator.cancel();
            mPaneAnimator = null;
        }
        boolean shown = mPane != null && mPane.getParent() == mRoot;
        ViewGroup.MarginLayoutParams params =
                (ViewGroup.MarginLayoutParams) mCoordinator.getLayoutParams();
        float density = mActivity.getResources().getDisplayMetrics().density;
        int paneWidth = Math.round(PANE_WIDTH_DP * density);
        int target = show ? paneWidth : 0;
        if (show == shown && params.getMarginStart() == target) return;
        if (mPane == null) {
            mPane = SidebarUi.createPaneView(mActivity, mActivity, mActivity, mState, this);
        }
        View pane = mPane;
        if (!shown) {
            mRoot.addView(
                    pane,
                    new FrameLayout.LayoutParams(
                            paneWidth, ViewGroup.LayoutParams.MATCH_PARENT, Gravity.START));
        }
        int from = shown ? params.getMarginStart() : 0;
        if (!animate) {
            setPaneOffset(params, pane, target, paneWidth);
            if (!show) mRoot.removeView(pane);
            return;
        }
        ValueAnimator animator = ValueAnimator.ofInt(from, target);
        animator.setDuration(PANE_ANIMATION_MS);
        animator.setInterpolator(new PathInterpolator(0.2f, 0f, 0f, 1f));
        animator.addUpdateListener(
                a -> setPaneOffset(params, pane, (int) a.getAnimatedValue(), paneWidth));
        animator.addListener(
                new AnimatorListenerAdapter() {
                    private boolean mCancelled;

                    @Override
                    public void onAnimationCancel(Animator a) {
                        mCancelled = true;
                    }

                    @Override
                    public void onAnimationEnd(Animator a) {
                        if (mPaneAnimator == animator) mPaneAnimator = null;
                        if (!mCancelled && !show && mRoot != null) mRoot.removeView(pane);
                    }
                });
        mPaneAnimator = animator;
        animator.start();
    }

    // The page starts |margin| in from the start edge, and the pane ends where the page starts.
    private void setPaneOffset(
            ViewGroup.MarginLayoutParams params, View pane, int margin, int paneWidth) {
        assert mCoordinator != null;
        params.setMarginStart(margin);
        mCoordinator.setLayoutParams(params);
        boolean rtl = mRoot != null && mRoot.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL;
        pane.setTranslationX((margin - paneWidth) * (rtl ? -1 : 1));
    }

    /**
     * Ctrl+S, as on the desktop, and the bar's sidebar button: puts the pane away or brings it back
     * on wide windows, and opens or closes the drawer on narrow ones.
     */
    public void toggleSidebar() {
        if (mDocked) {
            mPaneHidden = !mPaneHidden;
            showPane(!mPaneHidden, /* animate= */ true);
            notifyPaneChanged();
        } else if (mState.getOpen()) {
            onDismiss();
        } else {
            showSidebar();
        }
    }

    /** The activity is going away: stops following its tabs. */
    public void destroy() {
        mTabs.removeObserver(mTabModelObserver);
        mTabObserver.destroy();
        mBridge.destroy();
    }

    /** Claude in the sidebar: Suggest a Name, Tidy Today and its toast (CompassBar sets them). */
    public void setClaudeSidebar(ClaudeSidebarBridge claude, UndoToast toast) {
        mClaude = claude;
        mToast = toast;
        refreshClaude();
    }

    /** What Claude offers in the sidebar now (ClaudeSidebarBridge's snapshot). */
    /** The tab Claude acts on while it works (ClaudeChat), outlined in the sidebar; -1: none. */
    public void setClaudeTab(int tabId) {
        mState.setClaudeTab(tabId);
    }

    public void refreshClaude() {
        if (mClaude == null) return;
        try {
            JSONObject data = new JSONObject(mClaude.snapshot());
            mState.setSuggestNames(data.optBoolean("suggest_names"));
            mState.setTidyAvailable(data.optBoolean("tidy"));
            JSONArray busy = data.optJSONArray("busy");
            String shown = shownSpaceId();
            boolean tidying = false;
            for (int i = 0; busy != null && i < busy.length(); i++) {
                if (busy.optString(i).equals(shown)) tidying = true;
            }
            mState.setTidyBusy(tidying);
        } catch (JSONException e) {
            // Nothing offered.
        }
    }

    /** Claude just named |folderId|: it sparkles for a moment. */
    public void onFolderNamed(String folderId) {
        mState.setSparkleId(folderId);
        mView.postDelayed(
                () -> {
                    if (folderId.equals(mState.getSparkleId())) mState.setSparkleId("");
                },
                SPARKLE_MS);
    }

    /** Tidy Today of |spaceId| made |folders| folders: the toast, with Undo, if it's shown here. */
    public void onTidied(String spaceId, int undoId, int folders) {
        if (mToast == null || mClaude == null || !spaceId.equals(shownSpaceId())) return;
        ClaudeSidebarBridge claude = mClaude;
        showToast(
                mActivity
                        .getResources()
                        .getQuantityString(R.plurals.compass_sidebar_tidied, folders, folders),
                () -> claude.undoTidy(undoId));
    }

    // The sidebar on a phone is a sheet in a window of its own, over the window's toast: while
    // it's open, the toast is in it.
    private void showToast(String text, @Nullable Runnable undo) {
        if (mState.getOpen() && !mDocked) {
            mToastUndo = undo;
            mState.setToast(text);
            mState.setToastUndoable(undo != null);
            mView.removeCallbacks(mHideToast);
            mView.postDelayed(mHideToast, TOAST_MS);
        } else if (mToast != null) {
            mToast.showMessage(text, undo);
        }
    }

    private void hideToast() {
        mView.removeCallbacks(mHideToast);
        mToastUndo = null;
        mState.setToast("");
    }

    @Override
    public void onToastUndo() {
        Runnable undo = mToastUndo;
        hideToast();
        if (undo != null) undo.run();
    }

    /** Tidy Today of |spaceId| didn't work: why, without Undo. */
    public void onTidyFailed(String spaceId, String message) {
        if (!spaceId.equals(shownSpaceId())) return;
        showToast(message, null);
    }

    /** Runs when the spaces change (the bar shows the active space's icon). */
    public void setOnChanged(Runnable onChanged) {
        mOnChanged = onChanged;
    }

    /** Runs when the sidebar's Sync row is picked. */
    public void setOnOpenSettings(Runnable onOpenSettings) {
        mOnOpenSettings = onOpenSettings;
    }

    public SidebarState state() {
        return mState;
    }

    /** The window's profile's spaces model (its link rules among others). */
    public SpacesBridge bridge() {
        return mBridge;
    }

    // What waits for the spaces to load (a link from another app at a cold start: its rule).
    private final List<Runnable> mWhenLoaded = new java.util.ArrayList<>();

    /** Runs |task| now if the spaces are loaded, else once they are. */
    public void runWhenLoaded(Runnable task) {
        if (mState.getLoaded()) {
            task.run();
        } else {
            mWhenLoaded.add(task);
        }
    }

    /** The space this window shows (each window has its own), or empty before they load. */
    /** The chain's profiles and their spaces (Settings › Profiles), in the switcher's order. */
    public java.util.List<CompassSettingsUi.ProfileRow> profileRows() {
        java.util.LinkedHashMap<String, int[]> counts = new java.util.LinkedHashMap<>();
        java.util.Map<String, String> names = new java.util.HashMap<>();
        String own = "";
        for (SidebarState.Space space : mState.getAllSpaces()) {
            String key = space.profileDir.isEmpty() ? space.profile : space.profileDir;
            counts.computeIfAbsent(key, k -> new int[1])[0]++;
            names.put(key, space.profile);
            if (space.own) own = key;
        }
        // The sync chain's other profiles (issue #47): by their directory here, else only on the
        // other devices.
        java.util.Map<String, String> uuidOfDir = new java.util.HashMap<>();
        java.util.Map<String, String> elsewhere = new java.util.LinkedHashMap<>();
        try {
            org.json.JSONArray chain =
                    new org.json.JSONArray(it.cipi1965.compass.sync.SyncBridge.chainProfiles());
            for (int i = 0; i < chain.length(); i++) {
                org.json.JSONObject profile = chain.getJSONObject(i);
                String uuid = profile.optString("uuid");
                String dir = profile.optString("dir");
                if (!dir.isEmpty() && counts.containsKey(dir)) {
                    uuidOfDir.put(dir, uuid);
                } else {
                    elsewhere.put(uuid, profile.optString("name"));
                }
            }
        } catch (org.json.JSONException e) {
            // No chain: no sync UUIDs.
        }
        java.util.List<CompassSettingsUi.ProfileRow> rows = new java.util.ArrayList<>();
        for (java.util.Map.Entry<String, int[]> entry : counts.entrySet()) {
            String uuid = uuidOfDir.get(entry.getKey());
            rows.add(
                    new CompassSettingsUi.ProfileRow(
                            names.get(entry.getKey()),
                            entry.getValue()[0],
                            entry.getKey().equals(own),
                            uuid != null ? uuid : "",
                            false));
        }
        for (java.util.Map.Entry<String, String> entry : elsewhere.entrySet()) {
            rows.add(
                    new CompassSettingsUi.ProfileRow(
                            entry.getValue(), 0, false, entry.getKey(), true));
        }
        return rows;
    }

    public String shownSpaceId() {
        return mBridge.shownSpace();
    }

    public void showSidebar() {
        if (mDocked) {
            // The pane is always there, unless Ctrl+S put it away.
            if (mPaneHidden) toggleSidebar();
            return;
        }
        mView.setVisibility(View.VISIBLE);
        mView.bringToFront();
        mState.setOpen(true);
    }

    /** Pins the current tab to its space, or to the favorites. */
    public void pinCurrentTab(boolean favorite) {
        Tab tab = mActivity.getActivityTabProvider().get();
        if (tab != null && !tab.isIncognito()) mBridge.pin(tab.getId(), favorite);
    }

    /** Ctrl+D: pins the current tab, or unpins it (SpacesBridge.togglePin()). */
    public void togglePinCurrentTab() {
        Tab tab = mActivity.getActivityTabProvider().get();
        if (tab != null && !tab.isIncognito()) mBridge.togglePin(tab.getId());
    }

    /**
     * "Pin" in a link's long-press menu (LinkMenu): the link in a background tab, pinned to the
     * shown space's Pinned, as iOS's.
     */
    public void pinLink(GURL url) {
        Tab tab =
                mActivity
                        .getTabCreator(false)
                        .createNewTab(
                                new LoadUrlParams(url.getSpec(), PageTransition.LINK),
                                TabLaunchType.FROM_LONGPRESS_BACKGROUND,
                                // No opener: it's pinned, not a link of |source|'s link folder.
                                null);
        if (tab != null) mBridge.pin(tab.getId(), false);
    }

    /** Shows a space (a launcher shortcut's), with its sidebar. */
    public void openSpace(String spaceId) {
        runWhenLoaded(
                () -> {
                    mBridge.setActiveSpace(spaceId);
                    onSpaceMayHaveChanged();
                });
        showSidebar();
    }

    /** Opens |url| in a new tab and pins it to the active space (the share target). */
    public void openAndPin(String url) {
        GURL gurl = new GURL(url);
        if (!gurl.isValid()) return;
        Tab tab =
                mActivity
                        .getTabCreator(false)
                        .createNewTab(
                                new LoadUrlParams(gurl.getSpec(), PageTransition.LINK),
                                TabLaunchType.FROM_EXTERNAL_APP,
                                null);
        if (tab == null) return;
        mPinningTab = tab.getId();
        mBridge.pin(tab.getId(), false);
        showPinPicker();
    }

    /**
     * The Today widget's entry: its tab, if the entry is still in the shown space's Today; else
     * its page in a new tab.
     */
    public void openEntry(String nodeId, String url) {
        openEntry(nodeId, url, "");
    }

    /**
     * An entry from app search (a launcher shortcut): a favorite or Pinned entry shows its tab,
     * in its space (|spaceId|, shown first if it's another); a Today entry as openEntry(); else
     * its page in a new tab.
     */
    public void openEntry(String nodeId, String url, String spaceId) {
        if (!nodeId.isEmpty() && mState.findNode(nodeId) == null && !spaceId.isEmpty()
                && !spaceId.equals(shownSpaceId())) {
            mBridge.setActiveSpace(spaceId);
            onModelChanged();
        }
        if (!nodeId.isEmpty() && isFavoriteOrPinned(nodeId)) {
            onNodeClicked(nodeId, url);
            return;
        }
        boolean inToday = false;
        for (SidebarState.Node node : mState.getToday()) {
            if (node.id.equals(nodeId)) inToday = true;
        }
        if (inToday) {
            onNodeClicked(nodeId, url);
            return;
        }
        GURL gurl = new GURL(url);
        if (!gurl.isValid()) return;
        mActivity
                .getTabCreator(false)
                .createNewTab(
                        new LoadUrlParams(gurl.getSpec(), PageTransition.AUTO_BOOKMARK),
                        TabLaunchType.FROM_CHROME_UI,
                        null);
    }

    /**
     * Claude's activate_tab (ClaudeBridge.Window): shows the entry |nodeId|, its tab or a new one
     * for it, after switching the window to |spaceId| (its space; "" for a favorite) if it shows
     * another. The tab is in the model when this returns.
     */
    public void showNode(String nodeId, String url, String spaceId) {
        if (!spaceId.isEmpty() && !spaceId.equals(shownSpaceId())) {
            mBridge.setActiveSpace(spaceId);
            onModelChanged();
        }
        onNodeClicked(nodeId, url);
    }

    /** Claude's switch_space: the window shows |spaceId|, one of its profile's spaces. */
    public void switchToSpace(String spaceId) {
        if (spaceId.equals(shownSpaceId())) return;
        mBridge.setActiveSpace(spaceId);
        onModelChanged();
    }

    /**
     * Opens |nodeId|'s page in a background tab of this window (a split's other pane, which
     * SplitView shows once it has one).
     */
    public void openInBackground(String nodeId, String url) {
        GURL gurl = new GURL(url);
        if (!gurl.isValid()) return;
        mOpeningNode = nodeId;
        mActivity
                .getTabCreator(false)
                .createNewTab(
                        new LoadUrlParams(gurl.getSpec(), PageTransition.AUTO_BOOKMARK),
                        TabLaunchType.FROM_LONGPRESS_BACKGROUND,
                        null);
        mOpeningNode = null;
    }

    // The Today widget (TodayWidgetProvider): the shown space's Today entries, as they change.
    private void publishToday() {
        if (!mState.getLoaded()) return;
        try {
            JSONArray rows = new JSONArray();
            for (SidebarState.Node node : mState.getToday()) {
                if (node.isFolder() || node.url.isEmpty()) continue;
                rows.put(
                        new JSONObject()
                                .put("id", node.id)
                                .put("title", node.title)
                                .put("url", node.url));
                if (rows.length() == ListWidgetProvider.rows()) break;
            }
            SidebarState.Space space = mState.getActiveSpace();
            String title = mActivity.getString(R.string.compass_sidebar_today);
            if (space != null && !space.name.isEmpty()) {
                String name = space.emoji.isEmpty() ? space.name : space.emoji + " " + space.name;
                title = mActivity.getString(R.string.compass_sidebar_space_today, name);
            }
            ListWidgetProvider.publish(
                    mActivity,
                    new TodayWidgetProvider(),
                    new JSONObject().put("title", title).put("rows", rows).toString());
        } catch (JSONException e) {
            // Not published.
        }
    }

    // Once the shared page's entry is in the model: the picker, to move it elsewhere.
    private void showPinPicker() {
        if (mPinningTab == Tab.INVALID_TAB_ID) return;
        SidebarState.Node node = mState.pinnedNodeFor(mPinningTab);
        if (node == null) return;
        mPinningTab = Tab.INVALID_TAB_ID;
        mPinnedNode = node.id;
        mPinPicker.setTitle(node.title.isEmpty() ? node.url : node.title);
        mPinPicker.setParentId(mState.getPinnedId());
        if (mPinView == null) {
            mPinView =
                    PinPickerUi.createView(
                            mActivity, mActivity, mActivity, mState, mPinPicker, this);
            ((ViewGroup) mView.getParent())
                    .addView(
                            mPinView,
                            new CoordinatorLayout.LayoutParams(
                                    ViewGroup.LayoutParams.MATCH_PARENT,
                                    ViewGroup.LayoutParams.MATCH_PARENT));
        }
        mPinView.setVisibility(View.VISIBLE);
        mPinView.bringToFront();
        mPinPicker.setOpen(true);
    }

    @Override
    public void onPinInto(String parentId) {
        if (mPinnedNode == null || parentId.isEmpty()) return;
        if (mBridge.moveNodeTo(mPinnedNode, parentId, "")) mPinPicker.setParentId(parentId);
    }

    @Override
    public void onPinPickerDone() {
        mPinPicker.setOpen(false);
        mPinnedNode = null;
        // After the sheet has slid away.
        if (mPinView != null) {
            View view = mPinView;
            view.postDelayed(
                    () -> {
                        if (!mPinPicker.getOpen()) view.setVisibility(View.GONE);
                    },
                    400);
        }
    }

    private void onModelChanged() {
        mState.update(mBridge.snapshot(), currentTabId());
        onSpaceMayHaveChanged();
        checkPageMoved();
        refreshRooms();
        if (mState.getLoaded() && !mWhenLoaded.isEmpty()) {
            List<Runnable> waiting = new java.util.ArrayList<>(mWhenLoaded);
            mWhenLoaded.clear();
            for (Runnable task : waiting) task.run();
        }
        // The shown space may have changed: whether its tidy waits.
        refreshClaude();
        showPinPicker();
        publishToday();
        updateShortcuts();
        if (mOnChanged != null) mOnChanged.run();
    }

    /**
     * Launcher shortcuts (docs/design/android.md, "App search"): one per space, to open it, then
     * the favorites and the shown space's Pinned entries, which the launcher's search finds (as
     * Spotlight finds them on iOS) and which open the entry. Android caps an app's dynamic
     * shortcuts (getMaxShortcutCountPerActivity(), usually 15, Chrome's two static ones count):
     * the spaces come first, then the favorites, then Pinned, in the sidebar's order.
     */
    private void updateShortcuts() {
        List<SidebarState.Node> entries = new ArrayList<>();
        collectEntries(mState.getFavorites(), entries);
        collectEntries(mState.getPinned(), entries);
        StringBuilder key = new StringBuilder();
        for (SidebarState.Space space : mState.getSpaces()) {
            key.append(space.id).append(space.emoji).append(space.name).append('\n');
        }
        String shownSpace = shownSpaceId();
        key.append(shownSpace).append('\n');
        for (SidebarState.Node node : entries) {
            key.append(node.id).append(node.title).append(node.url).append('\n');
        }
        if (key.toString().equals(mShortcutSpaces)) return;
        mShortcutSpaces = key.toString();
        ShortcutManager manager = mActivity.getSystemService(ShortcutManager.class);
        if (manager == null) return;
        // Chrome's static shortcuts (new tab, new incognito tab) count too.
        int max = Math.max(0, manager.getMaxShortcutCountPerActivity() - 2);
        int icon =
                mActivity
                        .getResources()
                        .getIdentifier(
                                "compass_icon_monochrome", "drawable", mActivity.getPackageName());
        List<ShortcutInfo> shortcuts = new ArrayList<>();
        int rank = 0;
        for (SidebarState.Space space : mState.getSpaces()) {
            if (shortcuts.size() >= max) break;
            Intent intent = CompassIntents.create(mActivity, CompassIntents.ACTION_OPEN_SPACE);
            intent.putExtra(CompassIntents.EXTRA_SPACE_ID, space.id);
            String label = space.emoji.isEmpty() ? space.name : space.emoji + " " + space.name;
            shortcuts.add(
                    new ShortcutInfo.Builder(mActivity, "space-" + space.id)
                            .setShortLabel(
                                    label.isEmpty()
                                            ? mActivity.getString(R.string.compass_spaces_space)
                                            : label)
                            .setIcon(Icon.createWithResource(mActivity, icon))
                            .setIntent(intent)
                            .setRank(rank++)
                            .build());
        }
        for (SidebarState.Node node : entries) {
            if (shortcuts.size() >= max) break;
            Intent intent = CompassIntents.create(mActivity, CompassIntents.ACTION_OPEN_ENTRY);
            intent.putExtra(CompassIntents.EXTRA_NODE_ID, node.id);
            intent.putExtra(CompassIntents.EXTRA_URL, node.url);
            intent.putExtra(CompassIntents.EXTRA_SPACE_ID, shownSpace);
            String title = !node.title.isEmpty() ? node.title : Favicons.INSTANCE.hostOf(node.url);
            if (title.isEmpty()) title = node.url;
            android.graphics.Bitmap favicon = Favicons.INSTANCE.icon(node.url);
            shortcuts.add(
                    new ShortcutInfo.Builder(mActivity, "entry-" + node.id)
                            .setShortLabel(title.length() > 24 ? title.substring(0, 24) : title)
                            .setLongLabel(title)
                            .setIcon(
                                    favicon != null
                                            ? Icon.createWithBitmap(favicon)
                                            : Icon.createWithResource(mActivity, icon))
                            .setIntent(intent)
                            .setRank(rank++)
                            .build());
        }
        try {
            manager.setDynamicShortcuts(shortcuts);
        } catch (IllegalArgumentException | IllegalStateException e) {
            // Rate-limited or over the limit: the next change tries again.
            mShortcutSpaces = "";
        }
    }

    // Closes these tabs, whose entries are gone with their space, without undo.
    private void closeTabsOfSpace(int[] tabIds) {
        List<Tab> tabs = new ArrayList<>();
        for (int id : tabIds) {
            Tab tab = mTabs.getTabById(id);
            if (tab != null && !tab.isClosing()) tabs.add(tab);
        }
        if (tabs.isEmpty()) return;
        mTabs.getTabRemover()
                .closeTabs(
                        org.chromium.chrome.browser.tabmodel.TabClosureParams.closeTabs(tabs)
                                .allowUndo(false)
                                .build(),
                        /* allowDialog= */ false);
    }

    private boolean isFavoriteOrPinned(String nodeId) {
        List<SidebarState.Node> entries = new ArrayList<>();
        collectEntries(mState.getFavorites(), entries);
        collectEntries(mState.getPinned(), entries);
        for (SidebarState.Node node : entries) {
            if (node.id.equals(nodeId)) return true;
        }
        return false;
    }

    // The entries with a page under |nodes|, in the sidebar's order (folders' too, not live ones).
    private static void collectEntries(
            List<SidebarState.Node> nodes, List<SidebarState.Node> into) {
        for (SidebarState.Node node : nodes) {
            if (node.isLiveFolder()) continue;
            if (node.isFolder()) {
                collectEntries(node.children, into);
            } else if (node.url.startsWith("http")) {
                into.add(node);
            }
        }
    }

    /**
     * Moves a tab that's open in another window of the app here, as the desktop does when a node
     * whose tab lives in another window is activated (sidebar.md, "Move on focus"). Page state
     * survives: it's Chrome's own move between windows.
     */
    private boolean moveHere(int tabId) {
        if (!MultiWindowUtils.isMultiInstanceApi31Enabled()) return false;
        TabWindowInfo info = TabWindowManagerSingleton.getInstance().getTabWindowInfoById(tabId);
        if (info == null
                || info.type != TabWindowInfo.TabWindowType.TABBED
                || info.tab.isIncognito()
                || info.windowId == mActivity.getWindowId()) {
            return false;
        }
        mMovingTab = tabId;
        MultiInstanceOrchestratorFactory.getInstance()
                .moveTabsToWindowByIdChecked(
                        mActivity.getWindowId(),
                        List.of(info.tab),
                        TabList.INVALID_TAB_INDEX,
                        TabList.INVALID_TAB_INDEX,
                        /* bringToFront= */ true);
        return true;
    }

    // The archiver archived this tab's Today entry (it went unseen for the space's delay): the tab
    // closes, without undo; the entry is in the archive.
    private void closeArchivedTab(int tabId) {
        Tab tab = mTabs.getTabById(tabId);
        // One closing already (with its tab tree's head, CloseTabTreeOf()) keeps its undo.
        if (tab == null || tab.isClosing()) return;
        mTabs.getTabRemover()
                .closeTabs(
                        org.chromium.chrome.browser.tabmodel.TabClosureParams.closeTab(tab)
                                .allowUndo(false)
                                .build(),
                        /* allowDialog= */ false);
    }

    // Closes an entry's open tab, with undo (UndoToast); returns false if it has none here.
    private boolean closeTabOf(String nodeId) {
        int tabId = mBridge.tabFor(nodeId);
        Tab tab = tabId != Tab.INVALID_TAB_ID ? mTabs.getTabById(tabId) : null;
        if (tab == null) return false;
        mTabs.getTabRemover()
                .closeTabs(
                        org.chromium.chrome.browser.tabmodel.TabClosureParams.closeTab(tab)
                                .allowUndo(true)
                                .build(),
                        /* allowDialog= */ false);
        return true;
    }

    private int currentTabId() {
        Tab tab = mActivity.getActivityTabProvider().get();
        return tab != null ? tab.getId() : Tab.INVALID_TAB_ID;
    }

    // SidebarUi.Listener:

    @Override
    public void onNodeClicked(String nodeId, String url) {
        if (!showEntry(nodeId, url)) return;
        mPage.onPagePicked();
        onDismiss();
    }

    // Shows an entry: its tab, here or from another window, or a new one for it at |url|. Returns
    // whether it could.
    private boolean showEntry(String nodeId, String url) {
        int tabId = mBridge.tabFor(nodeId);
        if (tabId != Tab.INVALID_TAB_ID && mTabs.getTabById(tabId) != null) {
            TabModelUtils.selectTabById(
                    mActivity.getTabModelSelector(), tabId, TabSelectionType.FROM_USER);
        } else if (tabId != Tab.INVALID_TAB_ID && moveHere(tabId)) {
            // Selected when it arrives (didAddTab()).
        } else {
            GURL gurl = new GURL(url);
            if (!gurl.isValid()) return false;
            mOpeningNode = nodeId;
            mActivity
                    .getTabCreator(false)
                    .createNewTab(
                            new LoadUrlParams(gurl.getSpec(), PageTransition.AUTO_BOOKMARK),
                            TabLaunchType.FROM_CHROME_UI,
                            null);
            mOpeningNode = null;
        }
        return true;
    }

    @Override
    public void onNewEasel() {
        Easels.newEasel(mActivity, this);
    }

    @Override
    public void onSplit(String targetId, String tabId) {
        // The split shows, with |targetId|'s page in front (docs/design/android.md, "Splits").
        String split = mBridge.split(targetId, tabId);
        if (split.isEmpty()) return;
        ReportsBridge.countFeature(ReportsBridge.SPLIT_VIEW_OPENS);
        SidebarState.Node target = mState.findNode(targetId);
        SidebarState.Node tab = mState.findNode(tabId);
        SidebarState.Node front = target != null && target.type.equals("tab") ? target : tab;
        if (front != null) onNodeClicked(front.id, front.url);
    }

    @Override
    public void onUnsplit(String splitId) {
        mBridge.unsplit(splitId);
    }

    @Override
    public void onSetSplitLayout(String splitId, int layout) {
        mBridge.setSplitLayout(splitId, layout, new int[0]);
    }

    /** Keeps a split's pane sizes (in tenths of a percent), in the layout it shows (SplitView). */
    public void setSplitShares(String splitId, int layout, int[] shareTenths) {
        mBridge.setSplitLayout(splitId, layout, shareTenths);
    }

    @Override
    public void onCloseNode(String nodeId) {
        // Closing a Today entry's tab sends the entry to the archive (SpacesAndroid::TabClosed());
        // undo is the shell's toast (UndoToast). One with no tab goes there directly. A tab tree's
        // head takes the tabs under it along (SpacesAndroid::CloseTabTree()).
        if (closeTabs(mBridge.closeTabTree(nodeId))) return;
        if (!closeTabOf(nodeId)) mBridge.closeNode(nodeId);
    }

    /**
     * Closes |tab| from the tab picker: with the tabs under it when it heads a tab tree, in one
     * undoable closure (docs/design/sidebar.md, "Tree-style tabs"). Returns false for another tab,
     * which the caller closes.
     */
    public boolean closeTabTreeOf(Tab tab) {
        if (tab.isIncognito()) return false;
        return closeTabs(mBridge.closeTabTreeOfTab(tab.getId()));
    }

    // Closes these open tabs together, with undo (UndoToast); returns false if there were none. One
    // closure: a closure without undo, or a second toast, would commit the first.
    private boolean closeTabs(int[] tabIds) {
        List<Tab> tabs = new ArrayList<>();
        for (int id : tabIds) {
            Tab tab = mTabs.getTabById(id);
            if (tab != null && !tab.isClosing()) tabs.add(tab);
        }
        if (tabs.isEmpty()) return tabIds.length > 0;
        mTabs.getTabRemover()
                .closeTabs(
                        org.chromium.chrome.browser.tabmodel.TabClosureParams.closeTabs(tabs)
                                .allowUndo(true)
                                .build(),
                        /* allowDialog= */ false);
        return true;
    }

    @Override
    public void onArchiveNode(String nodeId) {
        onCloseNode(nodeId);
    }

    @Override
    public void onRestoreArchived(String entryId, String url) {
        String nodeId = mBridge.restoreArchived(entryId);
        if (!nodeId.isEmpty()) onNodeClicked(nodeId, url);
    }

    @Override
    public void onRemoveArchived(String entryId) {
        mBridge.removeArchived(entryId);
    }

    @Override
    public void onClearArchive() {
        mBridge.clearArchive();
    }

    @Override
    public void onSetArchiveAfter(int hours) {
        mBridge.setArchiveAfter(hours);
    }

    @Override
    public void onUseAsSavedUrl(String nodeId) {
        mBridge.useCurrentPageAsSavedUrl(nodeId);
    }

    @Override
    public void onBackToSavedUrl(String nodeId) {
        String url = mBridge.backToSavedUrl(nodeId);
        if (url.isEmpty()) return;
        int tabId = mBridge.tabFor(nodeId);
        Tab tab = tabId != Tab.INVALID_TAB_ID ? mTabs.getTabById(tabId) : null;
        // Its entry follows the tab (onUrlUpdated()).
        if (tab != null) tab.loadUrl(new LoadUrlParams(url, PageTransition.AUTO_BOOKMARK));
    }

    @Override
    public void onUnpinNode(String nodeId) {
        int tabId = mBridge.tabFor(nodeId);
        if (tabId != Tab.INVALID_TAB_ID && mTabs.getTabById(tabId) != null) {
            // Its tab stays open, as an ordinary tab in Today.
            mBridge.moveNode(nodeId, "", "today");
        } else {
            mBridge.removeNode(nodeId);
        }
    }

    @Override
    public void onMoveNode(String nodeId, String spaceId, String section) {
        mBridge.moveNode(nodeId, spaceId, section);
    }

    @Override
    public void onMoveNodeTo(String nodeId, String parentId, String beforeId) {
        mBridge.moveNodeTo(nodeId, parentId, beforeId);
    }

    @Override
    public void onCopyLink(String url) {
        ClipboardManager clipboard =
                (ClipboardManager) mActivity.getSystemService(Context.CLIPBOARD_SERVICE);
        clipboard.setPrimaryClip(
                ClipData.newPlainText("URL", CopyLinkBridge.linkToCopy(mTabs.getProfile(), url)));
    }

    @Override
    public void onToggleFolder(String folderId, boolean collapsed) {
        mBridge.setCollapsed(folderId, collapsed);
    }

    @Override
    public void onSpaceClicked(String spaceId) {
        // A space of another profile shows in that profile's window, in place of this one
        // (docs/design/android.md, "Profiles").
        for (SidebarState.Space space : mState.getAllSpaces()) {
            if (space.id.equals(spaceId) && !space.own && !space.profileDir.isEmpty()) {
                onDismiss();
                it.cipi1965.compass.profiles.WindowProfiles.show(
                        mActivity, space.profileDir, spaceId);
                return;
            }
        }
        mBridge.setActiveSpace(spaceId);
        onSpaceMayHaveChanged();
    }

    @Override
    public void onAddSpace(String name) {
        mBridge.addSpace(name);
        onSpaceMayHaveChanged();
    }

    @Override
    public void onEditSpace(String spaceId, String name, String emoji) {
        mBridge.editSpace(spaceId, name, emoji);
    }

    @Override
    public void onSetSpaceIcon(String spaceId, String kind, String value) {
        mBridge.setSpaceIcon(spaceId, kind, value);
    }

    @Override
    public void onSetSpaceSynced(String spaceId, boolean synced) {
        mBridge.setSpaceSynced(spaceId, synced);
    }

    @Override
    public void onSetFavoriteOnlyHere(String nodeId, boolean onlyHere) {
        mBridge.setFavoriteOnlyHere(nodeId, onlyHere);
    }

    @Override
    public void onSpaceMenu() {
        // Sync may have come on since: the menu asks as it opens.
        mState.setSyncOn(SyncBridge.spacesSync(mTabs.getProfile()));
    }

    @Override
    public void onSetSpaceTheme(String spaceId, SpaceTheme theme) {
        mBridge.setSpaceTheme(
                spaceId, theme.colorsCsv(), theme.intensity, theme.grain, theme.appearance.ordinal());
    }

    @Override
    public void onMoveSpace(String spaceId, int index) {
        mBridge.moveSpace(spaceId, index);
    }

    @Override
    public void onMoveSpaceToProfile(String spaceId, String profileDir) {
        // As the desktop's MoveSpaceToProfile(): the entries move, the tabs (which can't change
        // profile) close, and the space shows in a window of its new profile.
        int[] tabs = mBridge.moveSpaceToProfile(spaceId, profileDir);
        for (int tabId : tabs) closeArchivedTab(tabId);
        onDismiss();
        it.cipi1965.compass.profiles.WindowProfiles.show(mActivity, profileDir, spaceId);
    }

    @Override
    public void onRemoveSpace(String spaceId) {
        // This profile's last space: the profile leaves the switcher (as on the desktop), and the
        // window shows its neighbor in the switcher, another profile's (issue #47).
        SidebarState.Space next = null;
        if (mState.getSpaces().size() == 1) {
            java.util.List<SidebarState.Space> all = mState.getAllSpaces();
            for (int i = 0; i < all.size(); i++) {
                if (!all.get(i).id.equals(spaceId)) continue;
                for (int j : new int[] {i + 1, i - 1}) {
                    if (j >= 0 && j < all.size() && !all.get(j).own
                            && !all.get(j).profileDir.isEmpty()) {
                        next = all.get(j);
                        break;
                    }
                }
            }
        }
        int[] tabs = mBridge.removeSpace(spaceId);
        onSpaceMayHaveChanged();
        closeTabsOfSpace(tabs);
        if (next != null) {
            onDismiss();
            it.cipi1965.compass.profiles.WindowProfiles.show(mActivity, next.profileDir, next.id);
        }
    }

    @Override
    public void onNewTab() {
        onDismiss();
        // The command bar, for a new tab (as on iOS).
        CompassBar bar = CompassBar.forActivity(mActivity);
        if (bar != null) {
            bar.newTab();
        } else {
            mActivity.getTabCreator(false).launchNtp(TabLaunchType.FROM_CHROME_UI);
        }
    }

    @Override
    public void onNewIncognitoTab() {
        onDismiss();
        mActivity.getTabCreator(true).launchNtp(TabLaunchType.FROM_CHROME_UI);
    }

    @Override
    public void onClearToday() {
        // Every Today entry goes to the archive: its tab closes, and the entry with it; one step to
        // undo.
        List<Tab> tabs = new ArrayList<>();
        clearEntries(mState.getToday(), tabs);
        if (tabs.isEmpty()) return;
        mTabs.getTabRemover()
                .closeTabs(
                        org.chromium.chrome.browser.tabmodel.TabClosureParams.closeTabs(tabs)
                                .allowUndo(true)
                                .build(),
                        /* allowDialog= */ false);
    }

    // Today's entries, in its folders too (a folder closes with its last entry): those with a tab
    // here go in |tabs|, to close; the others go to the archive now.
    private void clearEntries(List<SidebarState.Node> nodes, List<Tab> tabs) {
        for (SidebarState.Node node : nodes) {
            if (node.isFolder()) {
                clearEntries(node.children, tabs);
                continue;
            }
            // A divider a folder brought: nothing to bring back.
            if (node.isDivider()) {
                mBridge.removeNode(node.id);
                continue;
            }
            int tabId = mBridge.tabFor(node.id);
            Tab tab = tabId != Tab.INVALID_TAB_ID ? mTabs.getTabById(tabId) : null;
            if (tab != null) {
                tabs.add(tab);
            } else {
                mBridge.archiveNode(node.id);
            }
        }
    }

    @Override
    public void onRenameFolder(String folderId, String name) {
        mBridge.renameFolder(folderId, name);
    }

    @Override
    public void onUndoName(String folderId) {
        mBridge.undoFolderName(folderId);
    }

    @Override
    public void onSetNodeColor(String nodeId, String color) {
        mBridge.setNodeColor(nodeId, color);
    }

    @Override
    public void onSetNodeIcon(String nodeId, String kind, String value) {
        mBridge.setNodeIcon(nodeId, kind, value);
    }

    @Override
    public void onNewDivider(String title) {
        mBridge.addDivider(title);
    }

    @Override
    public void onRemoveDivider(String nodeId) {
        mBridge.removeNode(nodeId);
    }

    @Override
    public void onSuggestName(String folderId) {
        if (mClaude != null) mClaude.suggestName(folderId);
    }

    @Override
    public void onTidyToday() {
        if (mClaude != null) mClaude.tidy(shownSpaceId());
    }

    @Override
    public void onOpenSettings() {
        onDismiss();
        if (mOnOpenSettings != null) mOnOpenSettings.run();
    }

    @Override
    public void onDismiss() {
        mState.setOpen(false);
        mView.setVisibility(View.GONE);
        mPage.onUncovered();
    }

    // Sharing (docs/design/sync.md, "Rooms: clients").

    private @Nullable ShareSheet mShare;

    /** The share sheet, which also says what's shared (the badges, the banners). */
    public void setShareSheet(@Nullable ShareSheet share) {
        mShare = share;
        refreshRooms();
    }

    /** Reads what's shared again: rooms changed. */
    public void refreshRooms() {
        if (mShare == null) {
            mState.setCanShare(false);
            return;
        }
        try {
            JSONObject data = new JSONObject(mShare.bridge().snapshot());
            mState.setCanShare(data.optBoolean("available"));
            java.util.Map<String, String> shared = new java.util.HashMap<>();
            JSONObject roots = data.optJSONObject("shared");
            if (roots != null) {
                for (java.util.Iterator<String> it = roots.keys(); it.hasNext(); ) {
                    String key = it.next();
                    shared.put(key, roots.optString(key));
                }
            }
            mState.setShared(shared);
            List<kotlin.Pair<String, String>> notices = new ArrayList<>();
            JSONArray list = data.optJSONArray("notices");
            for (int i = 0; list != null && i < list.length(); i++) {
                JSONObject notice = list.optJSONObject(i);
                if (notice != null) {
                    notices.add(
                            new kotlin.Pair<>(
                                    notice.optString("room_id"), notice.optString("text")));
                }
            }
            mState.setRoomNotices(notices);
        } catch (JSONException e) {
            // Left as it was.
        }
    }

    @Override
    public void onShare(String kind, String id) {
        if (mShare == null) return;
        onDismiss();
        mShare.show(kind, id);
    }

    @Override
    public void onDismissRoomNotice(String roomId) {
        if (mShare == null) return;
        mShare.bridge().dismissNotice(roomId);
        refreshRooms();
    }

    @Override
    public void onWhatsNew() {
        CompassBar bar = CompassBar.forActivity(mActivity);
        if (bar != null) bar.showWhatsNew();
    }

    @Override
    public void onUpdate() {
        AppUpdates.INSTANCE.proceed(mActivity);
    }
}
