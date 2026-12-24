// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import static org.junit.Assert.assertEquals;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** The page on screen follows the space, and the space the tab picked (SpacePage). */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class SpacePageTest {
    private static final int START_PAGE = 100;

    /** A window with tabs in two spaces, a favorite's (3), and the start page's. */
    private static final class Window implements SpacePage.Host {
        String shown = "home";
        int tab = 1;
        boolean covered;
        // The tab -> its entry's space; the space -> its last entry's tab, open or not.
        final Map<Integer, String> spaces = new HashMap<>(Map.of(1, "home", 2, "work", 3, ""));
        final Map<String, Integer> lastOpen = new HashMap<>(Map.of("home", 1, "work", 2));
        final Map<String, Integer> lastUnloaded = new HashMap<>();
        final List<Runnable> posted = new ArrayList<>();
        // The pages that had to load.
        int loads;
        final SpacePage page = new SpacePage(this);

        @Override
        public String shownSpace() {
            return shown;
        }

        @Override
        public String spaceOf(int tabId) {
            return spaces.getOrDefault(tabId, "");
        }

        @Override
        public int currentTab() {
            return tab;
        }

        @Override
        public boolean isCovered() {
            return covered;
        }

        @Override
        public void showSpaceOfTab(String spaceId) {
            shown = spaceId;
        }

        @Override
        public boolean showLastEntry(boolean openOnly) {
            Integer last = lastOpen.get(shown);
            if (last == null && !openOnly) {
                last = lastUnloaded.get(shown);
                if (last != null) loads++;
            }
            if (last == null) return false;
            select(last, /* afterClose= */ false);
            return true;
        }

        @Override
        public void showStartPage() {
            select(START_PAGE, /* afterClose= */ false);
        }

        @Override
        public void post(Runnable task) {
            posted.add(task);
        }

        void select(int tabId, boolean afterClose) {
            tab = tabId;
            page.onTabSelected(tabId, afterClose);
        }

        // As Spaces: the space changes, from the sidebar.
        void pickSpace(String spaceId) {
            String before = shown;
            shown = spaceId;
            page.onSpaceChanged(before);
        }

        void idle() {
            List<Runnable> tasks = new ArrayList<>(posted);
            posted.clear();
            for (Runnable task : tasks) task.run();
        }
    }

    @Test
    public void showsTheSpacesLastEntry() {
        Window window = new Window();
        window.pickSpace("work");
        window.idle();
        assertEquals(2, window.tab);
        assertEquals("work", window.shown);
        // From a favorite's page too, as on the desktop.
        window.select(3, false);
        window.pickSpace("home");
        window.idle();
        assertEquals(1, window.tab);
    }

    @Test
    public void loadsAnUnloadedEntryAndElseShowsTheStartPage() {
        Window window = new Window();
        window.lastOpen.remove("work");
        window.lastUnloaded.put("work", 2);
        window.pickSpace("work");
        window.idle();
        assertEquals(2, window.tab);
        assertEquals(1, window.loads);
        window.pickSpace("empty");
        window.idle();
        assertEquals(START_PAGE, window.tab);
    }

    @Test
    public void waitsWhileTheSidebarCoversThePage() {
        Window window = new Window();
        window.lastOpen.remove("work");
        window.lastUnloaded.put("work", 2);
        window.covered = true;
        // Looking through the spaces loads nothing.
        window.pickSpace("work");
        window.idle();
        window.pickSpace("empty");
        window.idle();
        assertEquals(1, window.tab);
        window.covered = false;
        window.page.onUncovered();
        window.idle();
        assertEquals(START_PAGE, window.tab);
        assertEquals(0, window.loads);
    }

    @Test
    public void backInTheSameSpaceThePageStays() {
        Window window = new Window();
        window.select(3, false);
        window.covered = true;
        window.pickSpace("work");
        window.pickSpace("home");
        window.covered = false;
        window.page.onUncovered();
        window.idle();
        assertEquals(3, window.tab);
    }

    @Test
    public void theSpacePickedOverAnIncognitoTabStays() {
        Window window = new Window();
        window.covered = true;
        window.pickSpace("work");
        window.idle();
        assertEquals(1, window.tab);
        // The incognito tab closes, and Chrome selects the regular tab under it.
        window.covered = false;
        window.select(1, false);
        window.page.onUncovered();
        window.idle();
        assertEquals("work", window.shown);
        assertEquals(2, window.tab);
    }

    @Test
    public void anEntryPickedStays() {
        Window window = new Window();
        window.covered = true;
        window.pickSpace("work");
        // A favorite, in the sidebar still open; then the sidebar closes.
        window.select(3, false);
        window.page.onPagePicked();
        window.covered = false;
        window.page.onUncovered();
        window.idle();
        assertEquals(3, window.tab);
        assertEquals("work", window.shown);
    }

    @Test
    public void theSpaceFollowsATabPicked() {
        Window window = new Window();
        window.select(2, false);
        window.idle();
        assertEquals("work", window.shown);
        assertEquals(2, window.tab);
        // A favorite, or the start page, is in every space.
        window.select(3, false);
        window.select(START_PAGE, false);
        window.idle();
        assertEquals("work", window.shown);
        assertEquals(START_PAGE, window.tab);
    }

    @Test
    public void closingATabStaysInTheSpace() {
        Window window = new Window();
        window.spaces.put(4, "home");
        window.lastOpen.put("home", 4);
        // Chrome picks another space's tab: the space's own shows instead.
        window.select(2, true);
        window.idle();
        assertEquals("home", window.shown);
        assertEquals(4, window.tab);
        // Its last tab: the start page, without loading an entry that has none.
        window.lastOpen.remove("home");
        window.lastUnloaded.put("home", 1);
        window.select(2, true);
        window.idle();
        assertEquals("home", window.shown);
        assertEquals(START_PAGE, window.tab);
        assertEquals(0, window.loads);
    }

    @Test
    public void anEntryMovedToAnotherSpaceLeavesThePage() {
        Window window = new Window();
        window.spaces.put(4, "home");
        window.page.onEntryMoved();
        window.idle();
        assertEquals(1, window.tab);
        window.spaces.put(1, "work");
        window.lastOpen.put("home", 4);
        window.page.onEntryMoved();
        window.idle();
        assertEquals("home", window.shown);
        assertEquals(4, window.tab);
    }

    @Test
    public void restoredWithATabTheWindowShowsItsSpace() {
        Window window = new Window();
        window.tab = 2;
        window.page.onRestored();
        window.idle();
        assertEquals("work", window.shown);
        assertEquals(2, window.tab);
        // Unless a space was asked for (a launcher shortcut's).
        window = new Window();
        window.tab = 2;
        window.shown = "work";
        window.pickSpace("home");
        window.page.onRestored();
        window.idle();
        assertEquals("home", window.shown);
        assertEquals(1, window.tab);
    }
}
