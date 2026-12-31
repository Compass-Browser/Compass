// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.spaces;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import org.chromium.base.Callback;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.tab.Tab;

/**
 * Java side of the profile's spaces (//compass/browser/android: SpacesAndroid, the desktop's
 * model). Reads go through {@link #snapshot()}, JSON in the sidebar store's format; changes come
 * back as a callback.
 */
@JNINamespace("compass")
public class SpacesBridge {
    private long mNativeSpacesBridge;
    private final Runnable mOnChanged;
    private final Callback<Integer> mOnTabArchived;

    /** A bridge that only reads (the start page): archived tabs are the window's to close. */
    public SpacesBridge(Profile profile, Runnable onChanged) {
        this(profile, onChanged, tabId -> {});
    }

    /**
     * @param onChanged runs when anything in the spaces changes.
     * @param onTabArchived gets each open tab whose Today entry the archiver archived; the tab
     *     should close (without undo).
     */
    public SpacesBridge(Profile profile, Runnable onChanged, Callback<Integer> onTabArchived) {
        mOnChanged = onChanged;
        mOnTabArchived = onTabArchived;
        mNativeSpacesBridge = SpacesBridgeJni.get().init(this, profile);
    }

    public void destroy() {
        if (mNativeSpacesBridge == 0) return;
        SpacesBridgeJni.get().destroy(mNativeSpacesBridge);
        mNativeSpacesBridge = 0;
    }

    @CalledByNative
    private void onChanged() {
        mOnChanged.run();
    }

    @CalledByNative
    private void onTabArchived(int tabId) {
        mOnTabArchived.onResult(tabId);
    }

    /** The spaces, favorites and open tabs; see SpacesAndroid::Snapshot(). */
    public String snapshot() {
        return SpacesBridgeJni.get().snapshot(mNativeSpacesBridge);
    }

    /** The space this window shows (empty until the spaces are loaded). */
    public String shownSpace() {
        return SpacesBridgeJni.get().shownSpace(mNativeSpacesBridge);
    }

    /** Shows a space here without making it the one new windows start on. */
    public void showSpace(String spaceId) {
        SpacesBridgeJni.get().showSpace(mNativeSpacesBridge, spaceId);
    }

    /** Shows a space in this window; new windows start on it too. */
    public void setActiveSpace(String spaceId) {
        SpacesBridgeJni.get().setActiveSpace(mNativeSpacesBridge, spaceId);
    }

    /** Adds a space after the others, makes it active, and returns its ID. */
    public String addSpace(String name) {
        return SpacesBridgeJni.get().addSpace(mNativeSpacesBridge, name);
    }

    /** Edits a space: its name and its emoji (empty for none; a symbol icon stays). */
    public void editSpace(String spaceId, String name, String emoji) {
        SpacesBridgeJni.get().editSpace(mNativeSpacesBridge, spaceId, name, emoji);
    }

    /**
     * Sets a space's icon (docs/design/spaces.md, "Space icons"): |kind| "emoji" or "symbol" with
     * |value|, or "" for none (the initial).
     */
    public void setSpaceIcon(String spaceId, String kind, String value) {
        SpacesBridgeJni.get().setSpaceIcon(mNativeSpacesBridge, spaceId, kind, value);
    }

    /**
     * Whether a space syncs, or stays on this device only (docs/design/sync.md, "Spaces that don't
     * sync"): turned off, it's removed from the other devices.
     */
    public void setSpaceSynced(String spaceId, boolean synced) {
        SpacesBridgeJni.get().setSpaceSynced(mNativeSpacesBridge, spaceId, synced);
    }

    /**
     * Whether only the space this window shows has the favorite |nodeId|, or every space
     * (docs/design/sidebar.md, "Favorites per space").
     */
    public void setFavoriteOnlyHere(String nodeId, boolean onlyHere) {
        SpacesBridgeJni.get().setFavoriteOnlyHere(mNativeSpacesBridge, nodeId, onlyHere);
    }

    /**
     * Moves a space to the profile in |profileDir| (its directory's name), with its entries;
     * returns the space's open tabs, which can't change profile and should close (without undo).
     * Nothing for the window's last space.
     */
    public int[] moveSpaceToProfile(String spaceId, String profileDir) {
        return SpacesBridgeJni.get().moveSpaceToProfile(mNativeSpacesBridge, spaceId, profileDir);
    }

    /**
     * Sets a space's theme: |colors| the color then the gradient ("#rrggbb", comma-separated,
     * empty for grey), intensity and grain 0 to 1, |appearance| 0 automatic, 1 light, 2 dark.
     */
    public void setSpaceTheme(
            String spaceId, String colors, double intensity, double grain, int appearance) {
        SpacesBridgeJni.get()
                .setSpaceTheme(mNativeSpacesBridge, spaceId, colors, intensity, grain, appearance);
    }

    /**
     * Removes a space (not the last one); the space after it becomes active. Returns its open
     * tabs, which have no entry any more and should close (without undo).
     */
    public int[] removeSpace(String spaceId) {
        return SpacesBridgeJni.get().removeSpace(mNativeSpacesBridge, spaceId);
    }

    /**
     * Drag and drop in the row of spaces (issue #48): moves a space to the slot |index| among the
     * snapshot's spaces, counted with it still in place. Sync sends the new order.
     */
    public void moveSpace(String spaceId, int index) {
        SpacesBridgeJni.get().moveSpace(mNativeSpacesBridge, spaceId, index);
    }

    /** Pins a tab's page to the active space, or to the favorites. */
    public void pin(int tabId, boolean favorite) {
        SpacesBridgeJni.get().pin(mNativeSpacesBridge, tabId, favorite);
    }

    /**
     * Ctrl+D: pins a tab's entry, or unpins it to the top of Today, as the desktop's Cmd+D (a
     * split's pane pins its split; a favorite stays). Returns whether it moved.
     */
    public boolean togglePin(int tabId) {
        return SpacesBridgeJni.get().togglePin(mNativeSpacesBridge, tabId);
    }

    /**
     * Moves an entry, with its tab, to a space's "pinned" tree or "today" (|spaceId| empty: this
     * window's space), or to the "favorites".
     */
    public void moveNode(String nodeId, String spaceId, String section) {
        SpacesBridgeJni.get().moveNode(mNativeSpacesBridge, nodeId, spaceId, section);
    }

    /**
     * Drag and drop: moves an entry, with its tab, into |parentId| (a folder, or the pinned,
     * Today or favorites root: SidebarState's root IDs) before |beforeId| (one of its children;
     * empty: at its end). Returns whether it moved.
     */
    public boolean moveNodeTo(String nodeId, String parentId, String beforeId) {
        return SpacesBridgeJni.get().moveNodeTo(mNativeSpacesBridge, nodeId, parentId, beforeId);
    }

    public void removeNode(String nodeId) {
        SpacesBridgeJni.get().removeNode(mNativeSpacesBridge, nodeId);
    }

    /**
     * Splits (docs/design/android.md, "Splits"): the tab entry |tabId| and |targetId| (a tab, a
     * split or a pane) become a split, or |tabId| joins |targetId|'s split. Returns the split's
     * ID, or empty if they can't.
     */
    public String split(String targetId, String tabId) {
        return SpacesBridgeJni.get().split(mNativeSpacesBridge, targetId, tabId);
    }

    /** Puts a split's panes in its place (|splitId|: the split or one of its panes). */
    public void unsplit(String splitId) {
        SpacesBridgeJni.get().unsplit(mNativeSpacesBridge, splitId);
    }

    public void setCollapsed(String folderId, boolean collapsed) {
        SpacesBridgeJni.get().setCollapsed(mNativeSpacesBridge, folderId, collapsed);
    }

    /**
     * Lays out a split (|splitId|: the split or a pane) as |layout| (0 side by side, 1 stacked, 2
     * grid) at |shareTenths|, its panes' sizes in tenths of a percent; none for equal sizes
     * (docs/design/sidebar.md, "Split layouts").
     */
    public void setSplitLayout(String splitId, int layout, int[] shareTenths) {
        SpacesBridgeJni.get()
                .setSplitLayout(mNativeSpacesBridge, splitId, layout, shareTenths);
    }

    /**
     * Renames a folder as the user (Claude doesn't name it again), or a divider, whose title can be
     * empty.
     */
    public void renameFolder(String folderId, String name) {
        SpacesBridgeJni.get().renameFolder(mNativeSpacesBridge, folderId, name);
    }

    /** Undo Name: a folder Claude named gets its name from before back. */
    public void undoFolderName(String folderId) {
        SpacesBridgeJni.get().undoFolderName(mNativeSpacesBridge, folderId);
    }

    /**
     * Colors a folder or divider (docs/design/sidebar.md, "Icon and color"): "#rrggbb", or empty
     * for none.
     */
    public void setNodeColor(String nodeId, String color) {
        SpacesBridgeJni.get().setNodeColor(mNativeSpacesBridge, nodeId, color);
    }

    /** A folder's or divider's icon, as {@link #setSpaceIcon}'s. */
    public void setNodeIcon(String nodeId, String kind, String value) {
        SpacesBridgeJni.get().setNodeIcon(mNativeSpacesBridge, nodeId, kind, value);
    }

    /**
     * Adds a divider at the end of the shown space's pinned entries (docs/design/sidebar.md,
     * "Dividers"); {@code title} can be empty.
     */
    public void addDivider(String title) {
        SpacesBridgeJni.get().addDivider(mNativeSpacesBridge, title);
    }

    /** The space |tabId|'s entry is in; empty for a favorite, and for a tab with no entry. */
    public String spaceOfTab(int tabId) {
        return SpacesBridgeJni.get().spaceOfTab(mNativeSpacesBridge, tabId);
    }

    /**
     * The entry (its node) of the space this window shows to go back to: the one shown last, or
     * used last; |openOnly|: among those with a tab. Empty if there's none.
     */
    public String lastActiveEntry(boolean openOnly) {
        return SpacesBridgeJni.get().lastActiveEntry(mNativeSpacesBridge, openOnly);
    }

    /** The tab showing a node, or -1. */
    public int tabFor(String nodeId) {
        return SpacesBridgeJni.get().tabFor(mNativeSpacesBridge, nodeId);
    }

    public void tabOpened(int tabId, String url, String title, boolean restored) {
        tabOpened(tabId, url, title, restored, Tab.INVALID_TAB_ID);
    }

    /**
     * A tab opened. {@code openerTabId}: the page a link opened in the background came from,
     * whose link folder it joins (docs/design/sidebar.md, "Link folders"), or
     * {@link Tab#INVALID_TAB_ID}.
     */
    public void tabOpened(int tabId, String url, String title, boolean restored, int openerTabId) {
        SpacesBridgeJni.get()
                .tabOpened(mNativeSpacesBridge, tabId, url, title, restored, openerTabId);
    }

    public void tabOpenedForNode(int tabId, String nodeId) {
        SpacesBridgeJni.get().tabOpenedForNode(mNativeSpacesBridge, tabId, nodeId);
    }

    public void tabUpdated(int tabId, String url, String title) {
        SpacesBridgeJni.get().tabUpdated(mNativeSpacesBridge, tabId, url, title);
    }

    public void tabSelected(int tabId) {
        SpacesBridgeJni.get().tabSelected(mNativeSpacesBridge, tabId);
    }

    public void tabClosed(int tabId) {
        SpacesBridgeJni.get().tabClosed(mNativeSpacesBridge, tabId);
    }

    /** A closed tab came back: its entry comes back out of the archive, or a new one is made. */
    public void tabClosureUndone(int tabId, String url, String title) {
        SpacesBridgeJni.get().tabClosureUndone(mNativeSpacesBridge, tabId, url, title);
    }

    /** Archives a Today entry that has no open tab (one with a tab is archived by closing it). */
    public void archiveNode(String nodeId) {
        SpacesBridgeJni.get().archiveNode(mNativeSpacesBridge, nodeId, false);
    }

    /**
     * Closes a Today entry that has no open tab: to the archive, and a tab tree's head takes the
     * entries under it along (docs/design/sidebar.md, "Tree-style tabs").
     */
    public void closeNode(String nodeId) {
        SpacesBridgeJni.get().archiveNode(mNativeSpacesBridge, nodeId, true);
    }

    /**
     * Closing a tab tree's head (docs/design/sidebar.md, "Tree-style tabs"): the tree goes to the
     * archive, and the open tabs of its entries come back for the caller to close in one undoable
     * closure, whose undo brings the tree back whole. Empty for another node.
     */
    public int[] closeTabTree(String nodeId) {
        return SpacesBridgeJni.get().closeTabTree(mNativeSpacesBridge, nodeId);
    }

    /** {@link #closeTabTree} for the entry |tabId| shows. */
    public int[] closeTabTreeOfTab(int tabId) {
        return SpacesBridgeJni.get().closeTabTreeOfTab(mNativeSpacesBridge, tabId);
    }

    /**
     * Puts an archived entry back at the top of its space's Today, unloaded, and returns the node
     * to open (empty if none).
     */
    public String restoreArchived(String entryId) {
        return SpacesBridgeJni.get().restoreArchived(mNativeSpacesBridge, entryId);
    }

    public void removeArchived(String entryId) {
        SpacesBridgeJni.get().removeArchived(mNativeSpacesBridge, entryId);
    }

    /** Empties this window's space's archive. */
    public void clearArchive() {
        SpacesBridgeJni.get().clearArchive(mNativeSpacesBridge);
    }

    /** How long this window's space's Today entries stay unseen before the archive (0: never). */
    public void setArchiveAfter(int hours) {
        SpacesBridgeJni.get().setArchiveAfter(mNativeSpacesBridge, hours);
    }

    /** Makes a pinned tab's or favorite's current page its pinned URL. */
    public void useCurrentPageAsSavedUrl(String nodeId) {
        SpacesBridgeJni.get().useCurrentPageAsSavedUrl(mNativeSpacesBridge, nodeId);
    }

    /**
     * Returns a pinned tab's or favorite's pinned URL (empty if none); an entry with no tab goes
     * back to it here, an open tab is for the caller to load it in.
     */
    public String backToSavedUrl(String nodeId) {
        return SpacesBridgeJni.get().backToSavedUrl(mNativeSpacesBridge, nodeId);
    }

    // Link routing (docs/design/link-routing.md; android.md, "Links routed to spaces"): this
    // profile's rules.

    /** The space |url|'s rule names (a space of this profile), or empty: none, or it's gone. */
    public String linkRuleSpace(String url) {
        return SpacesBridgeJni.get().linkRuleSpace(mNativeSpacesBridge, url);
    }

    /** |input| (a domain or a URL) as a rule's domain, or empty if it can't be one. */
    public String normalizeLinkDomain(String input) {
        return SpacesBridgeJni.get().normalizeLinkDomain(mNativeSpacesBridge, input);
    }

    /** The space |domain|'s own rule names (gone or not), or empty. */
    public String linkRuleFor(String domain) {
        return SpacesBridgeJni.get().linkRuleFor(mNativeSpacesBridge, domain);
    }

    /** Sets |domain|'s rule (normalized) to |spaceId|; false if either isn't one. */
    public boolean setLinkRule(String domain, String spaceId) {
        return SpacesBridgeJni.get().setLinkRule(mNativeSpacesBridge, domain, spaceId);
    }

    public void removeLinkRule(String domain) {
        SpacesBridgeJni.get().removeLinkRule(mNativeSpacesBridge, domain);
    }

    /** The rules, as JSON: [{"domain", "space"}], by domain. */
    public String linkRules() {
        return SpacesBridgeJni.get().linkRules(mNativeSpacesBridge);
    }

    @NativeMethods
    interface Natives {
        long init(SpacesBridge caller, @JniType("Profile*") Profile profile);

        void destroy(long nativeSpacesBridge);

        @JniType("std::string")
        String snapshot(long nativeSpacesBridge);

        @JniType("std::string")
        String shownSpace(long nativeSpacesBridge);

        void showSpace(long nativeSpacesBridge, @JniType("std::string") String spaceId);

        void setActiveSpace(long nativeSpacesBridge, @JniType("std::string") String spaceId);

        @JniType("std::string")
        String addSpace(long nativeSpacesBridge, @JniType("std::u16string") String name);

        void editSpace(
                long nativeSpacesBridge,
                @JniType("std::string") String spaceId,
                @JniType("std::u16string") String name,
                @JniType("std::string") String emoji);

        void setSpaceIcon(
                long nativeSpacesBridge,
                @JniType("std::string") String spaceId,
                @JniType("std::string") String kind,
                @JniType("std::string") String value);

        void setSpaceSynced(
                long nativeSpacesBridge, @JniType("std::string") String spaceId, boolean synced);

        void setFavoriteOnlyHere(
                long nativeSpacesBridge, @JniType("std::string") String nodeId, boolean onlyHere);

        void setSpaceTheme(
                long nativeSpacesBridge,
                @JniType("std::string") String spaceId,
                @JniType("std::string") String colors,
                double intensity,
                double grain,
                int appearance);

        @JniType("std::vector<int32_t>")
        int[] removeSpace(long nativeSpacesBridge, @JniType("std::string") String spaceId);

        void moveSpace(long nativeSpacesBridge, @JniType("std::string") String spaceId, int index);

        @JniType("std::vector<int32_t>")
        int[] moveSpaceToProfile(
                long nativeSpacesBridge,
                @JniType("std::string") String spaceId,
                @JniType("std::string") String profileDir);

        void pin(long nativeSpacesBridge, int tabId, boolean favorite);

        boolean togglePin(long nativeSpacesBridge, int tabId);

        void moveNode(
                long nativeSpacesBridge,
                @JniType("std::string") String nodeId,
                @JniType("std::string") String spaceId,
                @JniType("std::string") String section);

        boolean moveNodeTo(
                long nativeSpacesBridge,
                @JniType("std::string") String nodeId,
                @JniType("std::string") String parentId,
                @JniType("std::string") String beforeId);

        void removeNode(long nativeSpacesBridge, @JniType("std::string") String nodeId);

        @JniType("std::string")
        String split(
                long nativeSpacesBridge,
                @JniType("std::string") String targetId,
                @JniType("std::string") String tabId);

        void unsplit(long nativeSpacesBridge, @JniType("std::string") String splitId);

        void setCollapsed(
                long nativeSpacesBridge, @JniType("std::string") String folderId, boolean collapsed);

        void setSplitLayout(
                long nativeSpacesBridge,
                @JniType("std::string") String splitId,
                int layout,
                @JniType("std::vector<int32_t>") int[] shareTenths);

        void renameFolder(
                long nativeSpacesBridge,
                @JniType("std::string") String folderId,
                @JniType("std::u16string") String name);

        void undoFolderName(long nativeSpacesBridge, @JniType("std::string") String folderId);

        void setNodeColor(
                long nativeSpacesBridge,
                @JniType("std::string") String nodeId,
                @JniType("std::string") String color);

        void setNodeIcon(
                long nativeSpacesBridge,
                @JniType("std::string") String nodeId,
                @JniType("std::string") String kind,
                @JniType("std::string") String value);

        void addDivider(long nativeSpacesBridge, @JniType("std::u16string") String title);

        @JniType("std::string")
        String spaceOfTab(long nativeSpacesBridge, int tabId);

        @JniType("std::string")
        String lastActiveEntry(long nativeSpacesBridge, boolean openOnly);

        int tabFor(long nativeSpacesBridge, @JniType("std::string") String nodeId);

        void tabOpened(
                long nativeSpacesBridge,
                int tabId,
                @JniType("std::string") String url,
                @JniType("std::u16string") String title,
                boolean restored,
                int openerTabId);

        void tabOpenedForNode(
                long nativeSpacesBridge, int tabId, @JniType("std::string") String nodeId);

        void tabUpdated(
                long nativeSpacesBridge,
                int tabId,
                @JniType("std::string") String url,
                @JniType("std::u16string") String title);

        void tabSelected(long nativeSpacesBridge, int tabId);

        void tabClosed(long nativeSpacesBridge, int tabId);

        void tabClosureUndone(
                long nativeSpacesBridge,
                int tabId,
                @JniType("std::string") String url,
                @JniType("std::u16string") String title);

        void archiveNode(
                long nativeSpacesBridge, @JniType("std::string") String nodeId, boolean closeTree);

        @JniType("std::vector<int32_t>")
        int[] closeTabTree(long nativeSpacesBridge, @JniType("std::string") String nodeId);

        @JniType("std::vector<int32_t>")
        int[] closeTabTreeOfTab(long nativeSpacesBridge, int tabId);

        @JniType("std::string")
        String restoreArchived(long nativeSpacesBridge, @JniType("std::string") String entryId);

        void removeArchived(long nativeSpacesBridge, @JniType("std::string") String entryId);

        void clearArchive(long nativeSpacesBridge);

        void setArchiveAfter(long nativeSpacesBridge, int hours);

        void useCurrentPageAsSavedUrl(
                long nativeSpacesBridge, @JniType("std::string") String nodeId);

        @JniType("std::string")
        String backToSavedUrl(long nativeSpacesBridge, @JniType("std::string") String nodeId);

        @JniType("std::string")
        String linkRuleSpace(long nativeSpacesBridge, @JniType("std::string") String url);

        @JniType("std::string")
        String normalizeLinkDomain(long nativeSpacesBridge, @JniType("std::string") String input);

        @JniType("std::string")
        String linkRuleFor(long nativeSpacesBridge, @JniType("std::string") String domain);

        boolean setLinkRule(
                long nativeSpacesBridge,
                @JniType("std::string") String domain,
                @JniType("std::string") String spaceId);

        void removeLinkRule(long nativeSpacesBridge, @JniType("std::string") String domain);

        @JniType("std::string")
        String linkRules(long nativeSpacesBridge);
    }
}
