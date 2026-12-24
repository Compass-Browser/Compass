// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

/**
 * Keeps the page a window shows in the space it shows (docs/design/android.md, "The page follows
 * the space"). Every space's tabs are in Chrome's one tab model, so Chrome alone would leave a
 * page of another space on screen. When the space changes, the space's last entry shows, as on the
 * desktop, or the start page when it has none; when a tab of another space is picked (the tab
 * picker, a swipe on the bar), the space follows the tab.
 */
final class SpacePage {
    /** The window (Spaces). Its tabs are the regular ones; an incognito tab is in no space. */
    interface Host {
        /** The space the window shows; empty until the spaces are in. */
        String shownSpace();

        /** The space |tabId|'s entry is in; empty for a favorite, and for a tab with no entry. */
        String spaceOf(int tabId);

        /** The regular tab the window shows, or would without an incognito one over it. */
        int currentTab();

        /**
         * Whether the page waits: the sidebar is over it (a phone's), so spaces can be looked
         * through without loading a page of each, or an incognito tab shows.
         */
        boolean isCovered();

        /** The window shows |spaceId|, the space of the tab on screen. */
        void showSpaceOfTab(String spaceId);

        /**
         * Shows the entry of the space the window showed last, or used last, loading it if need be
         * (|openOnly|: only one that has a tab); false if there's none.
         */
        boolean showLastEntry(boolean openOnly);

        /** Shows a tab with the start page. */
        void showStartPage();

        void post(Runnable task);
    }

    private final Host mHost;
    // The page has to follow the space, once nothing covers it.
    private boolean mPending;
    private boolean mOpenOnly;
    // The space the page on screen was picked in; empty: that page has to go anyway.
    private String mFrom = "";
    // The tab that has to go.
    private int mFromTab;
    private boolean mPosted;
    // The selection under way is this class's own.
    private boolean mShowing;

    SpacePage(Host host) {
        mHost = host;
    }

    /** The window went from |from| to another space, not because of a tab (onTabSelected()). */
    void onSpaceChanged(String from) {
        if (!mPending) {
            mFrom = from;
            mFromTab = mHost.currentTab();
        }
        mPending = true;
        mOpenOnly = false;
        post();
    }

    /** The entry of the tab on screen moved, maybe to another space. */
    void onEntryMoved() {
        if (isElsewhere(mHost.currentTab())) leavePage();
    }

    /**
     * The spaces and the tabs are in, at launch: the window shows the space of the tab it came
     * back with.
     */
    void onRestored() {
        int tab = mHost.currentTab();
        if (!mPending && isElsewhere(tab)) mHost.showSpaceOfTab(mHost.spaceOf(tab));
    }

    /** Something else shows (an entry was picked): the page doesn't have to follow any more. */
    void onPagePicked() {
        mPending = false;
    }

    /** Nothing covers the page any more (Host.isCovered()). */
    void onUncovered() {
        if (mPending) post();
    }

    /**
     * The window's regular tabs show |tabId| now. |afterClose|: Chrome's pick as the tab before it
     * closed, which may be any space's.
     */
    void onTabSelected(int tabId, boolean afterClose) {
        // The tab that has to go shows again as the incognito tab over it closes: no new pick.
        if (mShowing || (mPending && tabId == mFromTab)) return;
        if (!afterClose) {
            mPending = false;
            if (isElsewhere(tabId)) mHost.showSpaceOfTab(mHost.spaceOf(tabId));
        } else if (!mPending && isElsewhere(tabId)) {
            leavePage();
        }
    }

    // The space stays, and the page on screen, another space's, goes: to an open tab only, as
    // closing or moving a tab doesn't load another.
    private void leavePage() {
        if (mPending) return;
        mPending = true;
        mOpenOnly = true;
        mFrom = "";
        mFromTab = mHost.currentTab();
        post();
    }

    private boolean isElsewhere(int tabId) {
        String shown = mHost.shownSpace();
        String space = mHost.spaceOf(tabId);
        return !shown.isEmpty() && !space.isEmpty() && !space.equals(shown);
    }

    private void post() {
        if (mPosted) return;
        mPosted = true;
        mHost.post(this::run);
    }

    private void run() {
        mPosted = false;
        if (!mPending || mHost.isCovered()) return;
        mPending = false;
        // Back where it started: the page stays, a favorite's or the start page too.
        if (mHost.shownSpace().equals(mFrom) && !isElsewhere(mHost.currentTab())) return;
        mShowing = true;
        try {
            if (!mHost.showLastEntry(mOpenOnly)) mHost.showStartPage();
        } finally {
            mShowing = false;
        }
    }
}
