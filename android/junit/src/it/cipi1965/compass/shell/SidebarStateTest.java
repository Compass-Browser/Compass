// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.util.List;

/**
 * The sidebar's state from SpacesAndroid's snapshot (spaces_android.h): the archive (P1), pinned
 * URLs (P2) and the roots drops go to (P5); and where a dragged entry drops.
 */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class SidebarStateTest {
    // Pinned: a folder (open, one tab) and a tab away from its pinned URL; Today: two tabs.
    private static final String SNAPSHOT =
            "{\"loaded\": true, \"active\": \"s1\","
                    + " \"spaces\": [{\"id\": \"s1\", \"name\": \"Home\", \"tint\": \"\","
                    + " \"emoji\": \"\"}],"
                    + " \"pinned_id\": \"P\", \"today_id\": \"T\", \"favorites_id\": \"F\","
                    + " \"favorites\": [],"
                    + " \"pinned\": ["
                    + "  {\"id\": \"f1\", \"type\": \"folder\", \"title\": \"Work\", \"url\": \"\","
                    + "   \"collapsed\": false, \"tab\": -1, \"children\": ["
                    + "    {\"id\": \"a\", \"type\": \"tab\", \"title\": \"A\","
                    + "     \"url\": \"https://a.example/\", \"tab\": -1,"
                    + "     \"saved_url\": \"https://a.example/\"}]},"
                    + "  {\"id\": \"b\", \"type\": \"tab\", \"title\": \"B\","
                    + "   \"url\": \"https://b.example/page\", \"tab\": 7,"
                    + "   \"saved_url\": \"https://b.example/\"}],"
                    + " \"today\": ["
                    + "  {\"id\": \"c\", \"type\": \"tab\", \"title\": \"C\","
                    + "   \"url\": \"https://c.example/\", \"tab\": 8},"
                    + "  {\"id\": \"d\", \"type\": \"tab\", \"title\": \"D\","
                    + "   \"url\": \"https://d.example/\", \"tab\": -1}],"
                    + " \"archive\": ["
                    + "  {\"id\": \"x\", \"title\": \"X\", \"url\": \"https://x.example/\","
                    + "   \"archived_at\": 1700000000000.0},"
                    + "  {\"id\": \"y\", \"title\": \"Y \\u00b7 Z\", \"url\": \"https://y.example/\","
                    + "   \"archived_at\": 1600000000000.0}],"
                    + " \"archive_after_hours\": 168}";

    private static SidebarState state() {
        SidebarState state = new SidebarState();
        state.update(SNAPSHOT, 8);
        return state;
    }

    @Test
    public void readsTheArchive() {
        SidebarState state = state();
        List<SidebarState.ArchivedEntry> archive = state.getArchive();
        assertEquals(2, archive.size());
        assertEquals("x", archive.get(0).id);
        assertEquals("https://x.example/", archive.get(0).url);
        assertEquals(1700000000000L, archive.get(0).archivedAt);
        assertEquals("Y · Z", archive.get(1).title);
        assertEquals(168, state.getArchiveAfterHours());
    }

    @Test
    public void archiveAfterDefaultsToTwelveHours() {
        SidebarState state = new SidebarState();
        state.update("{\"loaded\": true}", -1);
        assertEquals(12, state.getArchiveAfterHours());
        assertTrue(state.getArchive().isEmpty());
    }

    @Test
    public void knowsWhenAnEntryIsAwayFromItsPinnedUrl() {
        SidebarState state = state();
        SidebarState.Node folder = state.getPinned().get(0);
        SidebarState.Node b = state.getPinned().get(1);
        assertFalse(folder.children.get(0).isAwayFromSavedUrl());
        assertTrue(b.isAwayFromSavedUrl());
        assertEquals("https://b.example/", b.savedUrl);
        // Today entries have no pinned URL.
        assertFalse(state.getToday().get(0).isAwayFromSavedUrl());
    }

    @Test
    public void readsTheRoots() {
        SidebarState state = state();
        assertEquals("P", state.getPinnedId());
        assertEquals("T", state.getTodayId());
        assertEquals("F", state.getFavoritesId());
    }

    private static List<SidebarUi.ListRow> rows() {
        // As SpacePage lays them out: 40 px headers, 44 px rows.
        return List.of(
                new SidebarUi.ListRow("header", 0, 40),
                new SidebarUi.ListRow("pinned-header", 40, 40),
                new SidebarUi.ListRow("f1", 80, 44),
                new SidebarUi.ListRow("a", 124, 44),
                new SidebarUi.ListRow("b", 168, 44),
                new SidebarUi.ListRow("today-header", 212, 40),
                new SidebarUi.ListRow("new-tab", 252, 44),
                new SidebarUi.ListRow("c", 296, 44),
                new SidebarUi.ListRow("d", 340, 44));
    }

    @Test
    public void dropsAboveAndBelowEntries() {
        SidebarState state = state();
        // The upper half of B: before it, in Pinned.
        SidebarUi.DropTarget above = SidebarUi.dropTarget(state, rows(), "d", 170f);
        assertNotNull(above);
        assertEquals("P", above.parentId);
        assertEquals("b", above.beforeId);
        assertEquals(SidebarUi.Edge.TOP, above.edge);
        // The lower half of C: before D, in Today.
        SidebarUi.DropTarget below = SidebarUi.dropTarget(state, rows(), "b", 330f);
        assertNotNull(below);
        assertEquals("T", below.parentId);
        assertEquals("d", below.beforeId);
        assertEquals(SidebarUi.Edge.BOTTOM, below.edge);
        // The lower half of the last entry: the end of its parent.
        SidebarUi.DropTarget end = SidebarUi.dropTarget(state, rows(), "b", 380f);
        assertNotNull(end);
        assertEquals("T", end.parentId);
        assertEquals("", end.beforeId);
    }

    @Test
    public void dropsIntoFoldersAndSections() {
        SidebarState state = state();
        // The middle of the folder: into it, at its end.
        SidebarUi.DropTarget into = SidebarUi.dropTarget(state, rows(), "c", 102f);
        assertNotNull(into);
        assertEquals("f1", into.parentId);
        assertEquals("", into.beforeId);
        assertEquals(SidebarUi.Edge.INSIDE, into.edge);
        // Below the open folder: its first entry.
        SidebarUi.DropTarget top = SidebarUi.dropTarget(state, rows(), "c", 120f);
        assertNotNull(top);
        assertEquals("f1", top.parentId);
        assertEquals("a", top.beforeId);
        // In a folder: before its entry, in the folder.
        SidebarUi.DropTarget inFolder = SidebarUi.dropTarget(state, rows(), "c", 126f);
        assertNotNull(inFolder);
        assertEquals("f1", inFolder.parentId);
        assertEquals("a", inFolder.beforeId);
        // Today's header and New Tab: the top of Today.
        SidebarUi.DropTarget today = SidebarUi.dropTarget(state, rows(), "b", 260f);
        assertNotNull(today);
        assertEquals("T", today.parentId);
        assertEquals("c", today.beforeId);
        // Pinned's header: the top of Pinned.
        SidebarUi.DropTarget pinned = SidebarUi.dropTarget(state, rows(), "d", 50f);
        assertNotNull(pinned);
        assertEquals("P", pinned.parentId);
        assertEquals("f1", pinned.beforeId);
    }

    @Test
    public void doesNotDropOnItselfOrNowhere() {
        SidebarState state = state();
        assertNull(SidebarUi.dropTarget(state, rows(), "c", 300f));
        // The space's header and past the last row.
        assertNull(SidebarUi.dropTarget(state, rows(), "c", 10f));
        assertNull(SidebarUi.dropTarget(state, rows(), "c", 500f));
    }

    @Test
    public void placesEveryEntryButSplitPanes() {
        SidebarState state = state();
        assertEquals("f1", SidebarUi.entryPlaces(state).get("a").getFirst());
        assertEquals("P", SidebarUi.entryPlaces(state).get("b").getFirst());
        assertEquals("T", SidebarUi.entryPlaces(state).get("d").getFirst());
    }

    @Test
    public void spacesListTheirFoldersForPinToCompass() {
        SidebarState state = new SidebarState();
        state.update(
                "{\"spaces\": ["
                        + " {\"id\": \"s1\", \"name\": \"Home\", \"pinned_id\": \"P1\","
                        + "  \"folders\": [{\"id\": \"f1\", \"title\": \"Work\", \"depth\": 0},"
                        + "   {\"id\": \"f2\", \"title\": \"Docs\", \"depth\": 1}]},"
                        + " {\"id\": \"s2\", \"name\": \"Play\", \"pinned_id\": \"P2\"}]}",
                -1);
        List<SidebarState.Space> spaces = state.getSpaces();
        assertEquals(2, spaces.size());
        assertEquals("P1", spaces.get(0).pinnedId);
        assertEquals(2, spaces.get(0).folders.size());
        assertEquals("Docs", spaces.get(0).folders.get(1).title);
        assertEquals(1, spaces.get(0).folders.get(1).depth);
        assertEquals("P2", spaces.get(1).pinnedId);
        assertTrue(spaces.get(1).folders.isEmpty());
    }
    @Test
    public void findsTheSplitOfAShownPane() {
        // Today: a split of two in a folder, one pane with a tab and one without.
        SidebarState state = new SidebarState();
        state.update(
                "{\"loaded\": true, \"active\": \"s1\", \"favorites\": [], \"pinned\": [],"
                        + " \"today\": [{\"id\": \"f\", \"type\": \"folder\", \"title\": \"F\","
                        + "  \"url\": \"\", \"collapsed\": false, \"tab\": -1, \"children\": ["
                        + "  {\"id\": \"s\", \"type\": \"split\", \"title\": \"\", \"url\": \"\","
                        + "   \"tab\": -1, \"children\": ["
                        + "    {\"id\": \"p1\", \"type\": \"tab\", \"title\": \"One\","
                        + "     \"url\": \"https://one.example/\", \"tab\": 4},"
                        + "    {\"id\": \"p2\", \"type\": \"tab\", \"title\": \"Two\","
                        + "     \"url\": \"https://two.example/\", \"tab\": -1}]}]}]}",
                4);
        SidebarState.Node split = state.splitOf(4);
        assertNotNull(split);
        assertEquals("s", split.id);
        assertEquals(2, split.children.size());
        // A tab that's no pane, and none.
        assertNull(state.splitOf(5));
        assertNull(state.splitOf(-1));
        SidebarState.Node pane = state.findNode("p2");
        assertNotNull(pane);
        assertEquals("https://two.example/", pane.url);
        assertNull(state.findNode("nope"));
    }

    // Pinned: a titled divider "d", a teal folder "c" with a symbol holding a plain divider "n",
    // an emoji folder "m", and a live folder "l".
    private static final String LOOKS =
            "{\"loaded\": true, \"active\": \"s1\", \"favorites\": [], \"today\": [],"
                    + " \"pinned_id\": \"P\", \"today_id\": \"T\", \"favorites_id\": \"F\","
                    + " \"pinned\": ["
                    + "  {\"id\": \"d\", \"type\": \"divider\", \"title\": \"Work\","
                    + "   \"url\": \"\", \"tab\": -1, \"color\": \"#3b82f6\", \"symbol\": \"work\"},"
                    + "  {\"id\": \"c\", \"type\": \"folder\", \"title\": \"C\","
                    + "   \"url\": \"\", \"tab\": -1, \"color\": \"#0d9488\", \"symbol\": \"chat\","
                    + "   \"children\": [{\"id\": \"n\", \"type\": \"divider\", \"title\": \"\","
                    + "    \"url\": \"\", \"tab\": -1}]},"
                    + "  {\"id\": \"m\", \"type\": \"folder\", \"title\": \"M\","
                    + "   \"url\": \"\", \"tab\": -1, \"emoji\": \"\ud83c\udf4b\"},"
                    + "  {\"id\": \"l\", \"type\": \"folder\", \"title\": \"L\","
                    + "   \"url\": \"\", \"tab\": -1, \"live\": \"feeds\"}]}";

    /** docs/design/sidebar.md, "Icon and color" and "Dividers". */
    @Test
    public void readsLooksAndDividers() {
        SidebarState state = new SidebarState();
        state.update(LOOKS, -1);
        SidebarState.Node divider = state.findNode("d");
        assertTrue(divider.isDivider());
        assertTrue(divider.getHasLook());
        assertEquals("Work", divider.title);
        assertEquals("#3b82f6", divider.color);
        assertEquals("work", divider.symbol);
        SidebarState.Node custom = state.findNode("c");
        assertFalse(custom.isDivider());
        assertEquals("#0d9488", custom.color);
        assertEquals("chat", custom.symbol);
        assertEquals("", custom.emoji);
        assertEquals("", state.findNode("m").color);
        assertEquals("\ud83c\udf4b", state.findNode("m").emoji);
        // A live folder shows its plugin's.
        assertFalse(state.findNode("l").getHasLook());
        // A divider isn't an entry to tidy, nor a page.
        assertEquals(0, state.getLooseTodayEntries());
    }

    @Test
    public void dividersDropOnlyInPinned() {
        SidebarState state = new SidebarState();
        state.update(LOOKS, -1);
        List<SidebarUi.ListRow> rows =
                List.of(new SidebarUi.ListRow("favorites", 0, 40),
                        new SidebarUi.ListRow("d", 40, 34),
                        new SidebarUi.ListRow("c", 74, 48),
                        new SidebarUi.ListRow("n", 122, 34),
                        new SidebarUi.ListRow("m", 156, 48),
                        new SidebarUi.ListRow("today-header", 204, 40));
        assertNull(SidebarUi.dropTarget(state, rows, "d", 20f));
        assertNull(SidebarUi.dropTarget(state, rows, "d", 220f));
        // Into a folder, and beside an entry.
        assertEquals("m", SidebarUi.dropTarget(state, rows, "d", 180f).parentId);
        assertEquals("m", SidebarUi.dropTarget(state, rows, "d", 160f).beforeId);
        // Other entries drop around a divider.
        SidebarUi.DropTarget above = SidebarUi.dropTarget(state, rows, "m", 45f);
        assertEquals("P", above.parentId);
        assertEquals("d", above.beforeId);
        SidebarUi.DropTarget below = SidebarUi.dropTarget(state, rows, "m", 70f);
        assertEquals("c", below.beforeId);
        assertEquals("T", SidebarUi.dropTarget(state, rows, "m", 220f).parentId);
    }

    // Today: a tab tree "t" headed by "h", with "k" under it, then "e".
    private static SidebarState treeState(boolean collapsed) {
        SidebarState state = new SidebarState();
        state.update(
                "{\"loaded\": true, \"active\": \"s1\", \"favorites\": [], \"pinned\": [],"
                        + " \"pinned_id\": \"P\", \"today_id\": \"T\","
                        + " \"today\": [{\"id\": \"t\", \"type\": \"folder\", \"title\": \"H\","
                        + "  \"url\": \"\", \"collapsed\": " + collapsed + ", \"tab_tree\": true,"
                        + "  \"tab\": -1, \"children\": ["
                        + "  {\"id\": \"h\", \"type\": \"tab\", \"title\": \"H\","
                        + "   \"url\": \"https://h.example/\", \"tab\": 1},"
                        + "  {\"id\": \"k\", \"type\": \"tab\", \"title\": \"K\","
                        + "   \"url\": \"https://k.example/\", \"tab\": 2}]},"
                        + " {\"id\": \"e\", \"type\": \"tab\", \"title\": \"E\","
                        + "  \"url\": \"https://e.example/\", \"tab\": 3}]}",
                1);
        return state;
    }

    @Test
    public void readsTabTrees() {
        SidebarState state = treeState(false);
        SidebarState.Node tree = state.findNode("t");
        assertNotNull(tree);
        assertTrue(tree.isTabTree());
        // A plain folder isn't one, nor is a tree with no head to draw it as.
        assertFalse(state().findNode("f1").isTabTree());
    }

    @Test
    public void dropsAroundATabTreesHead() {
        // The tree's row is its head's, keyed by the tree; then K, then E.
        List<SidebarUi.ListRow> rows =
                List.of(new SidebarUi.ListRow("today-header", 0, 40),
                        new SidebarUi.ListRow("t", 40, 44),
                        new SidebarUi.ListRow("k", 84, 44),
                        new SidebarUi.ListRow("e", 128, 44));
        SidebarState state = treeState(false);
        // Its top half: before the tree.
        SidebarUi.DropTarget above = SidebarUi.dropTarget(state, rows, "e", 50f);
        assertNotNull(above);
        assertEquals("T", above.parentId);
        assertEquals("t", above.beforeId);
        // Its middle and bottom half: first under the head.
        SidebarUi.DropTarget under = SidebarUi.dropTarget(state, rows, "e", 64f);
        assertNotNull(under);
        assertEquals("t", under.parentId);
        assertEquals("k", under.beforeId);
        assertEquals(SidebarUi.Edge.BOTTOM, under.edge);
        // Collapsed: after the tree.
        SidebarUi.DropTarget after = SidebarUi.dropTarget(treeState(true), rows, "k", 80f);
        assertNotNull(after);
        assertEquals("T", after.parentId);
        assertEquals("e", after.beforeId);
        // The tree doesn't drop on its own row.
        assertNull(SidebarUi.dropTarget(state, rows, "t", 64f));
    }

    // The row of spaces (issue #48): A, B, C with their middles at 20, 60, 100.
    private static final List<Float> CENTERS = List.of(20f, 60f, 100f);

    @Test
    public void spaceDropSlot() {
        // C dragged before A: slot 0, so C, A, B.
        assertEquals(0, SidebarUi.spaceDropSlot(CENTERS, 2, 10f));
        // C between A and B: slot 1.
        assertEquals(1, SidebarUi.spaceDropSlot(CENTERS, 2, 40f));
        // A past C: the end.
        assertEquals(3, SidebarUi.spaceDropSlot(CENTERS, 0, 110f));
        // A past B only: slot 2, so B, A, C.
        assertEquals(2, SidebarUi.spaceDropSlot(CENTERS, 0, 70f));
        // B moved a little either way stays: its own slot.
        assertEquals(1, SidebarUi.spaceDropSlot(CENTERS, 1, 45f));
        assertEquals(1, SidebarUi.spaceDropSlot(CENTERS, 1, 75f));
    }

    @Test
    public void spaceShift() {
        // C held before A: A and B make room towards the end.
        assertEquals(1, SidebarUi.spaceShift(0, 2, 0));
        assertEquals(1, SidebarUi.spaceShift(1, 2, 0));
        assertEquals(0, SidebarUi.spaceShift(2, 2, 0));
        // A held at the end: B and C move towards the start.
        assertEquals(0, SidebarUi.spaceShift(0, 0, 3));
        assertEquals(-1, SidebarUi.spaceShift(1, 0, 3));
        assertEquals(-1, SidebarUi.spaceShift(2, 0, 3));
        // B over its own slot: nothing moves.
        assertEquals(0, SidebarUi.spaceShift(0, 1, 1));
        assertEquals(0, SidebarUi.spaceShift(2, 1, 2));
    }

    // Spaces that stay on this device (docs/design/sync.md, "Spaces that don't sync"; issue #76).
    @Test
    public void offersSyncWhereTheDesktopDoes() {
        SidebarState state = new SidebarState();
        state.update(
                "{\"loaded\": true, \"active\": \"s1\", \"spaces\": ["
                        + " {\"id\": \"s1\", \"name\": \"Home\"},"
                        + " {\"id\": \"s2\", \"name\": \"Here\", \"synced\": false},"
                        + " {\"id\": \"s3\", \"name\": \"Work\", \"synced\": true},"
                        + " {\"id\": \"s4\", \"name\": \"Other\", \"synced\": false,"
                        + "  \"own\": false}]}",
                -1);
        List<SidebarState.Space> spaces = state.getAllSpaces();
        assertTrue(spaces.get(0).synced);
        assertFalse(spaces.get(1).synced);
        assertTrue(spaces.get(2).synced);
        // Without sync only a space already kept here has the switch, to sync it once sync is on.
        assertFalse(state.offersSync(spaces.get(0)));
        assertTrue(state.offersSync(spaces.get(1)));
        assertFalse(state.offersSync(spaces.get(2)));
        state.setSyncOn(true);
        assertTrue(state.offersSync(spaces.get(0)));
        assertTrue(state.offersSync(spaces.get(1)));
        // Another profile's space is changed in its own window.
        assertFalse(state.offersSync(spaces.get(3)));
    }

    /** docs/design/sidebar.md, "Favorites per space". */
    @Test
    public void favoritesPerSpace() {
        SidebarState state = new SidebarState();
        state.update(SNAPSHOT, -1);
        assertFalse(state.getFavoritesPerSpace());
        state.update(favorites(true, "{\"id\": \"s1\"}, {\"id\": \"s2\"}"), -1);
        assertTrue(state.getFavoritesPerSpace());
        SidebarState.Node everywhere = state.getFavorites().get(0);
        SidebarState.Node onlyHere = state.getFavorites().get(1);
        SidebarState.Node spaceGone = state.getFavorites().get(2);
        assertFalse(everywhere.onlyHere);
        assertFalse(everywhere.spaceGone);
        assertTrue(onlyHere.onlyHere);
        assertTrue(spaceGone.spaceGone);
        assertFalse(spaceGone.onlyHere);

        assertTrue(state.offersOnlyThisSpace(everywhere));
        assertFalse(state.offersEverySpace(everywhere));
        assertFalse(state.offersOnlyThisSpace(onlyHere));
        assertTrue(state.offersEverySpace(onlyHere));
        assertTrue(state.offersOnlyThisSpace(spaceGone));
        assertTrue(state.offersEverySpace(spaceGone));

        // One space: nothing to keep apart. One whose space is gone can still be every space's.
        state.update(favorites(true, "{\"id\": \"s1\"}"), -1);
        assertFalse(state.offersOnlyThisSpace(everywhere));
        assertFalse(state.offersEverySpace(everywhere));
        assertFalse(state.offersOnlyThisSpace(spaceGone));
        assertTrue(state.offersEverySpace(spaceGone));

        // Off.
        state.update(favorites(false, "{\"id\": \"s1\"}, {\"id\": \"s2\"}"), -1);
        assertFalse(state.offersOnlyThisSpace(everywhere));
        assertFalse(state.offersEverySpace(everywhere));
        assertTrue(state.offersEverySpace(spaceGone));
    }

    private static String favorites(boolean perSpace, String spaces) {
        return "{\"loaded\": true, \"active\": \"s1\", \"spaces\": ["
                + spaces
                + "], \"favorites_per_space\": "
                + perSpace
                + ", \"favorites\": [{\"id\": \"a\", \"type\": \"tab\", \"tab\": -1},"
                + " {\"id\": \"b\", \"type\": \"tab\", \"tab\": -1, \"only_here\": true},"
                + " {\"id\": \"c\", \"type\": \"tab\", \"tab\": -1, \"space_gone\": true}]}";
    }
}
