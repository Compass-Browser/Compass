# Sidebar: hosting and first slice

Status: decided. Resolves the first open question in ARCHITECTURE.md §15.
Based on Chromium 157.0.8103.51.

## What upstream already gives us

**Native vertical tabs.**
`chrome/browser/ui/views/frame/vertical_tab_strip_region_view.{h,cc}` is a
complete left-side region inside the browser frame:

- a top container (caption-button exclusion, new tab, collapse toggle)
- a content area (a vertical `FlexLayoutView`) that holds the native
  `TabStripView`
- a bottom container
- a resize handle, collapse/expand animation, expand-on-hover and drop targets

The profile pref `vertical_tabs.enabled` (`prefs::kVerticalTabsEnabled`,
registered in `chrome/browser/ui/tabs/tab_strip_prefs.cc`, default `false`)
switches between horizontal and vertical layout. The native strip is built
from `TabStripModel`'s collection tree (`RootTabCollectionNode`) and is put
into the content area by `VerticalTabStripRegionView::AddTabStripView()`.

**WebUI inside the frame.** Chrome 156 is experimenting with WebUI toolbar
controls (`chrome/browser/ui/views/toolbar/webui_toolbar_web_view.*`,
`chrome/browser/ui/webui/webui_toolbar/`, `chrome://webui-toolbar.top-chrome`).
They're built on the "Initial WebUI" infrastructure in
`chrome/browser/ui/webui/top_chrome/`: a preloaded renderer process,
resources served from memory, and compositor surface sync so the WebUI paints
in the same frame as the native UI. This is the same approach as our plan
(ARCHITECTURE.md §4, D2), and the infrastructure is reusable.

## Decision

**The sidebar is a WebUI (`chrome://compass-sidebar`)
hosted inside the content area of `VerticalTabStripRegionView`. It replaces
only the native `TabStripView`. Everything else in the region stays upstream.**

- **We keep for free:** the frame and caption-button layout, resizing,
  collapse animation, expand-on-hover, and the top container. The bottom
  container only holds upstream's New Tab button, which the page's New Tab
  row replaces, so `InstallSidebar()` hides it.
- **The native `TabStripView` isn't built** (since slice e). Until then it
  was hidden in place, because the region's drag, hover-card and resize code
  assumed it. See "Slice e".
- **Compass always uses vertical mode.** The pref default becomes `true`,
  `VerticalTabStripStateControllerImpl` sets it back to `true` whenever
  something writes `false`, and `IDC_TOGGLE_VERTICAL_TABS` is a removed
  command (`compass::IsRemovedCommand()`), left out of the app menu, the
  macOS View menu and the title bar menu (D20).
- **Other upstream menu items Compass leaves out** (removed commands too):
  tab search (`IDC_TAB_SEARCH`: More tools, the macOS Tab menu and its
  shortcut; the command bar finds tabs), the app menu's profile row
  (`IDC_PROFILE_MENU_IN_APP_MENU`; a space picks its profile) and its tab
  groups menu (`IDC_SAVED_TAB_GROUPS_MENU`; folders are Compass's groups).
  History's "Your devices" section isn't built
  (`RecentTabsSubMenuModel::BuildTabsFromOtherDevices()`).
- **The macOS menu bar** leaves out the same, plus what belongs to the hidden
  toolbar: the View menu's full screen toolbar, full URLs, Lens, AI Mode and
  search tools toggles, and History's Home. The Profiles menu is hidden (a
  space picks its profile; the Dock menu keeps the list), and the Tab menu's
  Group Tab goes with tab groups (`IDC_WINDOW_GROUP_TAB` and
  `IDC_GROUP_TARGET_TAB` are removed commands). Test:
  `CompassMainMenuBrowserTest`.

Alternatives we rejected:

- **A separate view next to the content.** We'd duplicate the frame
  integration upstream already solved: caption buttons, resizing, animation,
  RTL.
- **Restyling the native `TabStripView`.** It can't represent nested folders
  or unloaded pinned entries, and isn't written in web tech (D2, D5).

## Hooks into upstream

Each of these is the smallest possible change. Overrides can't rename a
virtual method like `AddTabStripView()` in one translation unit without
breaking the vtable, so this case uses a patch. The full list with reasons is
in [patches/README.md](../../patches/README.md).

| Change | Patch |
|---|---|
| Put the sidebar where the native tab strip would be | `vertical_tab_strip_region_view.{h,cc}`: `InitializeTabStrip()` and friends (slice e) |
| Vertical tabs on by default | `tab_strip_prefs.cc`: 1 line |
| Vertical tabs only | `vertical_tab_strip_state_controller_impl.cc`, plus the menus that offer the toggle (D20) |
| Register `chrome://compass-sidebar` | `chrome_web_ui_configs.cc`: one call to `compass::RegisterWebUIConfigs()` |
| Bind the sidebar's Mojo interfaces | `chrome_browser_interface_binders_webui_parts_desktop.cc`: one call to `compass::PopulateWebUIInterfaceBrokers()` |
| Link `//compass/browser/ui` into `//chrome/browser/ui` | `chrome/browser/ui/BUILD.gn`: dep plus `allow_circular_includes_from`, same as `tab_search` |
| Ship the resource pak | `chrome/chrome_paks.gni`: 2 lines |
| Allow `//compass/*` to use Lit | `third_party/lit/v3_0/BUILD.gn`: visibility list |
| Reserve resource IDs | `tools/gritsettings/resource_ids.spec`: one entry |

## Hosting in slice a

For now the sidebar is a plain `views::WebView` loading `chrome://compass-sidebar`
(a `MojoWebUIController`), not a preloaded top-chrome WebUI. The top-chrome
path needs a `.top-chrome` host and an entry in the WebUI-name allowlist
generated from `tools/metrics/histograms/metadata/page/histograms.xml`. That's
one more patch, so it's deferred until first-paint latency matters. The page
finds its window through the upstream `webui::SetBrowserWindowInterface()` /
`GetBrowserWindowInterface()` embedding-context API.

## Code layout (new, in `//compass`)

```
browser/ui/views/sidebar/compass_sidebar_view.{h,cc}   Views host (views::WebView) + InstallSidebar()
browser/ui/webui/sidebar/compass_sidebar_ui.{h,cc}     MojoWebUIController + config
browser/ui/webui/compass_web_ui_registry.{h,cc}        Config and Mojo binder registration hooks
browser/ui/webui/sidebar/sidebar.mojom                PageHandlerFactory / PageHandler / Page
browser/ui/webui/sidebar/sidebar_page_handler.{h,cc}  Bridges the browser to the page
resources/sidebar/                                    Lit + TypeScript UI, built with build_webui()
```

## Slice a: read-only sidebar

Goal: the sidebar lists the window's open tabs and clicking one activates it.
`SpaceModel` isn't involved yet. That's slice b.

Mojo interface (first version):

```
interface PageHandler {
  GetTabs() => (array<Tab> tabs);
  ActivateTab(int32 tab_id);
  CloseTab(int32 tab_id);
  NewTab();
};
interface Page {
  TabsChanged(array<Tab> tabs);      // Whole list, small and simple. Diffs come with slice b.
  ActiveTabChanged(int32 tab_id);
};
struct Tab { int32 id; string title; url.mojom.Url url; url.mojom.Url favicon_url; bool active; };
```

`SidebarPageHandler` observes the window's `TabStripModel`
(`TabStripModelObserver`) and the tabs' title and favicon changes.

**Done when:** in a debug build, a new window shows the WebUI sidebar on the
left with every open tab. Opening, closing and switching tabs updates it
within one frame. Resizing and collapse still work.

**Tests:** a browser test checking that the sidebar lists tabs and that
activation works, plus unit tests for the page handler with a
`TestTabStripModelDelegate`.

## Slice b: SpaceModel is the source of truth

Goal: the sidebar renders the `SpaceModel` tree instead of the tab strip.
The tab strip becomes a mirror of the live tabs.

**Ownership.** `compass::WindowFeatures` (`browser/window_sync/`) owns one
`SpaceModel` and one `TabStripBridge` per window. It's a member of upstream's
`EmbedderBrowserWindowFeatures`, the per-window slot Chromium reserves for
embedders. That takes two small patches: a member in the header, and creation
in `Init()`.

The model is **per window** for now. ARCHITECTURE.md §7 shares one model
across all windows of a space. Without move-on-focus, though, a tab that's
live in another window couldn't be activated from this one. Moving the model
up to the profile, together with `LiveTabRegistry`, is a window-sync change.
The bridge already takes a `SpaceModel*`, so only the owner changes.

**`TabStripBridge`** maps `tabs::TabHandle` ↔ node ID for the live tabs of
one window. It keeps the two sides in line:

| Strip event | Model change |
|---|---|
| Tab inserted | New Today tab, right after the Today entry that holds the tab before it (or first) |
| Tab moved, and its node is a direct child of Today | Same move in Today |
| Tab moved, node elsewhere (a split, later pinned) | None. The strip is put back. |
| Tab removed | Node removed (a split left with one pane dissolves) |
| Title or URL changed | `SetTitle` / `SetUrl` |

| Model event | Strip change |
|---|---|
| Node moved | Live tabs reordered to match the tree (depth-first) |
| Node removed | Its live tabs are closed |

After every change, the live tabs in the strip are in the tree's depth-first
order. Extension tab indices stay meaningful (ARCHITECTURE.md §5). A
re-entrancy guard stops the bridge from reacting to its own changes.

**Closing from the sidebar** goes through the strip (`CloseWebContentsAt`),
so `beforeunload` can still cancel it. The node is removed only when the tab
is actually gone. Closing an entry without a live tab removes it from the
model.

**Mojo.** The page gets the tree once, then diffs. All of them come through
`Page`, so they arrive in order. A `GetTree()` reply would come on the other
pipe and could pass a diff.

```
RequestTree()  →  SetTree(Tree tree)      // pinned and today roots, active node
NodeAdded(parent_id, index, Node node)
NodeMoved(id, new_parent_id, index)
NodeChanged(id, title, url)
NodeRemoved(id)
ActiveNodeChanged(id?)                    // another tab, or another entry of the same one
```

Node IDs are the model's UUIDs as strings. Which node is active is per window,
so it stays out of the model.

**Not in b:** upstream split tabs and tab groups aren't mirrored yet. Upstream
pinned tabs aren't either, and the hidden native strip is the only way to
create them. Splits arrive with §9, pinning with slice c.

**Tests:** bridge unit tests (both directions, guard, splits dissolving) on
`BrowserWithTestWindowTest`, page handler tests for the diffs, and the
existing browser tests.

## Slice c: pinned section, folders, drag and drop

Goal: pin tabs, nest them in folders, and rearrange everything by dragging.
Persistence is slice d, so pinned entries last until the window closes.

**Pinned entries outlive their tabs.** A pinned tab node can be *live* (it
has a tab in the strip) or *unloaded*.

| Action | Today entry | Pinned entry |
|---|---|---|
| Tab closes (×, ⌘W, page closes itself) | Node removed | Node stays, unloaded |
| Click | Activate | Activate, or open a tab for it if unloaded |
| × on an unloaded entry | (none) | Node removed |
| Drag Today → Pinned / Pinned → Today | Pin / unpin; the tab stays live | |

**Closing pinned entries.** On a loaded pinned tab, the button is − ("Unload
tab") and closes the tab at the first click: the entry stays, unloaded (as
Cmd+W does, and Cmd+Z reopens it). On an unloaded entry, where × removes it, it takes two clicks (a double
click does it). The first click arms it: it turns red, and its tooltip says
"Click again to remove". The arm lasts 3 s, or until the pointer leaves the
button. The page does this alone (`CompassSidebarNodeElement`'s
`pinned` property, which nodes pass down to their children); the handler's
`CloseNode()` is unchanged. Delete and Backspace on a focused row, and the
context menu, still close at once.

**Deleting a folder.** A folder goes with its tabs, so its × takes two
clicks too, pinned or in Today, loaded tabs or not (#107). However it was
deleted, the sidebar says "Folder deleted" with Undo, which puts back that
folder (`UndoCloseOf()`), even if something else was closed after it.

**Middle click** on a tab row or a split's pane does what its button does,
by the same rules (`node.ts`, `close_()`): an open tab closes, a loaded
pinned one unloads, and an unloaded pinned entry is removed on a second
middle click while armed (leaving the row disarms it). The press itself is
cancelled, so it doesn't start autoscrolling the list (or paste, on Linux).
Folders, splits' rows and spaces ignore it, and so do the name fields
while being edited. Favorites' tiles have no button and ignore it too.

`TabStripBridge::OpenNode()` opens a tab for an unloaded node. It navigates
to the node's URL at the node's depth-first position in the strip. The
bridge *adopts* the inserted tab for that node instead of creating a Today
entry. A pinned tab that navigates updates its node's URL; its pinned URL
stays (below).

**Pinned URL.** As in Arc, a pinned tab or favorite keeps its own page, the
*pinned URL* (`SidebarNode::saved_url()` and `saved_title()`), apart from
`url()`, which follows its live tab. `SpaceModel` sets it to the tab's page
when the tab lands in Pinned (or Favorites, all of which is pinned), and
clears it when the tab leaves; moves within Pinned keep it.
- The user closing the tab (×, ⌘W, Close Tab, Claude's `close_tab`) points
  the unloaded entry back at its pinned URL and title
  (`TabStripBridge::GoBackToSavedUrl()`). Closed with its window (last
  window, quit), it keeps the page it showed, so that a restored tab finds
  it (`RestoredTabMatcher` matches by URL).
- While the entry shows another page, its context menu offers **Use This
  Page as Pinned URL** (`kSetSavedUrl`) and **Back to Pinned URL**
  (`kBackToSavedUrl`, which navigates the live tab, or points the unloaded
  entry back); favorites say "Favorite URL".
- A pinned row shows its pinned URL's icon, not its page's, so the icon
  changes only when the user sets another pinned URL. The page gets
  `Node.saved_url`, which `NodeChanged()` also carries.
- A favorite's tile shows its favorite URL's icon too. On another site
  (`Node.off_saved_site`: another registrable domain, or host where there
  is none, so mail.google.com and docs.google.com are one site), that
  site's icon sits in the tile's bottom corner, ringed like the badge, and
  the tooltip's second line says "Now on <host>".
- **One click goes back** (#39; two until December 2026, #15): away from its
  pinned URL, the shown tab's favicon is a button that goes back there, as
  the menu item does (`PageHandler.BackToSavedUrl()`). Under the pointer it
  turns into an arrow with the hover background × has, and its tooltip says
  so. Another tab's favicon stays part of its row, so that showing a tab
  never loses its page: the first click shows it, a second goes back
  (its tooltip says "Double-click"). Clicks that select (Shift, Cmd or Ctrl)
  are the row's too.
  - A favorite's tile is all icon, so the whole tile does the same (its
    speaker doesn't).
  - A double click that went back doesn't also name the tab
    (`WENT_BACK_MS`). At its pinned URL, or in Today, a double click on the
    favicon names the tab, as on the rest of the row.
  - Test: `CompassSidebarBrowserTest.FaviconClickGoesBack`.
- Saved in the sidebar file (`saved_url`, `saved_title`; a file from before
  gives each pinned tab the page it had) and synced
  (`CompassNode.saved_url`/`saved_title`; a node without them, from an older
  client, keeps its own).
- iOS does the same (`SidebarNode.savedURL`/`savedTitle`, kept by
  `SpaceStore` on add and move, saved in its sidebar file and synced): a
  flicked card, ⌘W, an extension's or Claude's `close_tab` point a pinned
  tab or favorite back at its pinned URL, and its long-press menu (a
  favorite tile's too) offers the two items. A split's panes don't get them
  yet: the split's row has one menu. iOS doesn't send a pinned URL that is
  just the tab's page for a node the server has without one (every client
  takes the page anyway), so applying an older client's node commits
  nothing back.

**Strip order.** Live pinned tabs come first, then Today, depth first, as
before. Upstream's own pinned-tab flag isn't used. After every strip-driven
insert or move, the bridge schedules a re-sync, so a tab dropped before the
pinned block is put back after it.

**Folders.** Only in Pinned (the model already enforces this). The + menu's
New Folder adds one (see "The + menu"; Pinned has no header since
2026-12-18). Double-click renames. Clicking a
folder collapses or expands it (see "Folder collapse state"). Deleting a folder removes
its subtree and closes its live tabs.

**Drag and drop** happens in the page, with HTML5 drag events on the rows:

- A drag that starts during a scroll, or within 350 ms of its last wheel
  event, is cancelled: a finger that presses the trackpad while two fingers
  scroll makes a press that moves, which would otherwise pick up the row
  under the pointer (`startsDrag_()`).
- On a tab row, the top half drops before it and the bottom half after it.
  On a folder row, the middle third drops into it.
- Section bodies take drops at the end. An empty Pinned takes no room and
  shows no hint (since 2026-12-18, Discord #ideas); while something is
  dragged it opens as a drop zone, as an empty Today does.
- The page sends `MoveNode(id, new_parent_id, index)`. `index` is the slot
  among `new_parent`'s *current* children, so the page doesn't need to know
  how `SpaceModel::Move()` counts. The handler converts it, checks
  `CanMove()`, and ignores invalid drops.

Mojo additions:

```
MoveNode(id, new_parent_id, index)
AddFolder(parent_id, index, title)
RenameNode(id, title)
DeleteNode(id)          // folders and pinned entries; closes live tabs
```

`ActivateNode()` on an unloaded tab node opens it. Whether a node is live is
window state, kept by the bridge, not the model. `Node` gains `live`, and
`Page.NodeLiveChanged(id, live)` reports changes, so unloaded entries can be
dimmed. The bridge reports them through its own `TabStripBridge::Observer`.

**Not in c:** creating splits by dragging (§9), dragging between windows,
and context menus (they came later; see "Context menus").

## Slice d: one model per profile, persisted

Goal: pinned entries and folders survive restarts and are the same in every
window.

**The model moves to the profile.** Persisting per-window models would give
two windows two diverging copies of Pinned. So `compass::SpaceService`
(`browser/window_sync/`) is attached to the `Profile` as user data, which
needs no patch. It owns:

- the profile's one `SpaceModel` (spaces come with ARCHITECTURE.md §6);
- the `LiveTabRegistry`, which maps node ↔ `TabHandle` for every live tab
  in every window and tells observers when a node gains or loses its tab;
- the `SidebarStore`, which persists Pinned (and Today, see "Today
  persistence").

Each window keeps a `TabStripBridge`, now for *its own* live tabs only. Strip
order is the depth-first order of the nodes live in that window. Today
shows the open tabs of every window, as ARCHITECTURE.md §7 describes.

**Move on focus** is the part of window sync this needs. Activating a node
whose tab lives in another window moves the tab here. It uses
`DetachTabAtForInsertion()` and `InsertDetachedTabAt()`, the same path as
dragging a tab between windows, so page state, media and forms survive.
The removal there has a reason for which `WillDeleteTab()` is false, so the
other window's bridge keeps the node. This window's bridge finds the tab in
the registry and keeps its node. If the other window had only that tab,
upstream closes it. A placeholder and the parking `Browser` come with full
window sync.

A tab that really closes still removes its Today node, or unloads its
pinned node. Closing a window therefore drops its Today tabs from the
sidebar, which matches today's behavior. The parking `Browser` will change
that.

**Persistence: JSON through `ImportantFileWriter`,** not SQLite (this changes
ARCHITECTURE.md §5; see the decision log). Pinned is a small tree that's
cheapest to write whole. `ImportantFileWriter` gives atomic writes,
coalescing and a background sequence, and it's how upstream stores
bookmarks, a similar tree. SQLite starts paying off with archive and
history, so it can come in then.

- File: `<profile>/Compass Sidebar.json`. It holds
  `{"version": 1, "pinned": [<node>...]}`, where a node is
  `{"type": "tab"|"folder"|"split", "title", "url", "children"}`.
- Load: read on a background sequence when the service is created, then fill
  Pinned. Saved entries start unloaded. Changes made before the load finishes
  are kept, and loaded entries are inserted ahead of them.
- Save: any change to Pinned schedules a write, coalesced over 1 s, and
  closing a window flushes. Changes that only touch Today are ignored.
  Logging out of macOS ends the session without closing windows or
  destroying the profile, so the interval is kept short.
- Off-the-record profiles get a model but no store, and no Pinned (see
  "Incognito").
- Node IDs aren't stored. They're only stable for a session.

Today came later; see "Today persistence". Folder collapse state came
later too; see "Folder collapse state".

**Tests:** a serializer round trip (pure, in `browser/sidebar/`), a store
test (save, then load into a new model), and bridge tests with two windows:
shared Today, move on focus, and a tab closing in one window while the
other window's page sees it.

## Window sync: closing windows, fallback, placeholder

Goal: windows are views onto the space, as ARCHITECTURE.md §7 says.
Closing a window doesn't close its tabs, and moving a tab away never closes a
window.

**Closing a window hands its tabs to another window** of the profile: the
most recently active one that isn't closing. They're moved, not reloaded,
and they keep their nodes. That window's bridge puts them in tree order,
in the background. This replaces the hidden parking `Browser` (D8, now
D13). A hidden window brings its own problems: session restore would bring
it back visible, and it keeps the process alive with no UI on Windows and
Linux. Handing off to a real window gives extensions a `windowId` just
the same. When spaces arrive (one `Browser` per window and space), the
hidden `Browser`s of inactive spaces will hold such tabs anyway.

- Hook: `BrowserView::OnWindowCloseRequested()`, before `beforeunload`
  runs, because the tabs aren't closing. One call to
  `compass::HandOffTabsBeforeClose()`. If it moved the tabs, the request
  returns `kCannotClose`, and the now empty strip closes the window through
  upstream's `TabStripEmpty()` path, the same as dragging out the last tab.
- No hand-off when quitting (`browser_shutdown::IsTryingToQuit()`), for
  non-normal windows, or for the last window of the profile. There the tabs
  close, and their Today entries stay, unloaded (see "Today persistence").

**Move on focus, the source side.** A window never switches away from the
tab it shows. When that tab leaves for another window, a placeholder takes
its place in the strip and stays active, even if the window has other tabs.
For moves through the sidebar, the bridge inserts the placeholder before the
tab leaves. Other moves, like upstream's "Move tab to new window" or an
extension, are caught in the strip's removal notification: the screenshot
request goes out right away, and the placeholder follows in a task. A tab
that wasn't shown leaves no placeholder.

**Placeholder:** `chrome://compass-placeholder`, a small WebUI in the same
resource pak as the sidebar. It shows a **frozen screenshot** of the tab,
taken with `CopyFromSurface()` just before the tab left. The screenshot is
JPEG-encoded off the UI thread and kept by the bridge until the placeholder
closes. A pill on top says "Open in another window" and has a **Bring here**
button. If there's no screenshot, it shows the title and the button.

**Back in focus, the tab comes back.** When a window becomes active while its
active tab is a placeholder, the bridge brings the tab back automatically.
That's move on focus from both sides: two windows side by side hand the tab
to whichever one you use. The bridge tracks placeholder tab → node and
doesn't mirror placeholders into the model. The sidebar shows the node as
active while its placeholder is. Placeholders close when:

- the node comes back to this window (Bring here, or a sidebar click);
- the window activates any other tab;
- the node is removed.

Mojo: `PlaceholderHandler { GetInfo() => (title, url); GetSnapshot() =>
(data_url); BringHere(); }`. `GetSnapshot()` answers once the encode is done,
with an empty string if the capture failed.

**Tests:** bridge tests for the fallback, the placeholder lifecycle and the
hand-off (two windows), and a browser test that closes a real window and
checks its tab lives on in the other one.

## Today persistence

Goal: Today survives closing the last window and restarting, as
ARCHITECTURE.md §7 describes. Entries come back unloaded and load when
clicked.

**Saved with Pinned.** The sidebar file gains a `"today"` list, next to
`"pinned"`, in the same node format (tabs and splits). The version stays 1:
older files have no `"today"` and load as before. Every model change
schedules a write, still coalesced over 1 s; browsing changes titles and
URLs often, but the file is small. Today tabs that aren't worth restoring,
new tab and blank pages (`IsRestorableURL()`), are left out, so each launch's
new tab page doesn't pile up.

**Window closing unloads Today.** A tab that closes on its own still removes
its Today entry. A tab that closes because its window does
(`TabStripModel::closing_all()`, normal windows) keeps it, unloaded, like a
pinned entry. That covers the last window of the profile and quitting; other
windows hand their tabs off first. Restorable URLs only, as above.

**Tabs Chrome restores take over their entries.** Chrome's own session
restore ("Continue where you left off", also after a crash) and reopening a
closed tab bring back tabs with their history. After a crash with any other
startup setting Compass shows no "Restore pages?" bubble: the sidebar has
the tabs already, unloaded (`chromium_src/chrome/browser/ui/views/session_crashed_bubble_view.cc`). Without help, each would
become a new Today entry next to its saved, unloaded one. A tab whose last
committed entry `IsRestored()` takes over the first unloaded entry with its
URL, pinned first, depth first (`RestoredTabMatcher`). The file loads in the
background and may arrive after restore has started, and a restored window may
be another space's than the one it opened on, so tabs restored before the load
or by a session restore get their own Today entry first. Once both are done,
each moves to its saved entry and the extra entry goes (spaces.md, "Restored
windows"). The strip then follows the tree's order again. The URL is the restored entry's while the tab hasn't loaded,
since it has no document yet.

URLs aren't unique, so two saved entries with the same URL can swap tabs.
Both have the same page, so it shows only in history. Tagging tabs with node
IDs through session "extra data" would be exact, but it needs two patches:
upstream drops tab extra data when it rebuilds the session file (D14).

**Tests:** serializer (Today saved, new tab and blank pages left out, folders
in Today skipped), store (Today round trip), and bridge tests: closing the
window unloads Today, a restored tab takes over its entry while an ordinary
one doesn't, and tabs restored before the load move to their entries when it
arrives (a second profile with a sidebar file written first).

## Slice e: no native tab strip

Goal: the sidebar replaces the native strip instead of sitting next to a
hidden one. Nothing builds tab views for tabs nobody sees, and nothing native
handles input meant for the sidebar.

**Hook.** Upstream builds the native strip in
`BaseTabStripRegionView::InitializeTabStrip()`: a `RootTabCollectionNode`
tree with a view per tab, the `TabDragHandler` and the
`TabHoverCardController`. The vertical region now overrides
`InitializeTabStrip()` and `ResetTabStrip()`. It creates the sidebar
(`compass::CreateSidebar()`) and passes it to its own `AddTabStripView()`, so
the sidebar lands where the strip would. The region then subscribes to the
collapse animation and expand on hover as before.
`compass::InstallSidebar()` then replaces the strip's flex rule and margins.
`BrowserView` calls these overrides when it switches between vertical and
horizontal, so the horizontal strip still works if someone switches back.

**What assumed the native strip, and what happens now:**

| Path | Now |
|---|---|
| Resize handle (`OnResize`) `CHECK`ed the strip | Skips the strip's animating flag |
| Collapse animation started only once the strip existed | Starts once the region subscribed to it |
| Hover-card hide lock while animating or expanding on hover | Only if there's a hover-card controller (there isn't) |
| `GetTabData()` for accessible tab and window titles read the tab view | `TabData::FromTabInterface()`, from the tab itself |
| Active-tab changes came through the node tree | `compass::ActiveTabWatcher`: the window's active-tab callback, plus null as soon as that tab leaves. A closing window closes its tabs without changing the active one, and the region observes the active tab's `OmniboxTabHelper`, so without that it kept a destroyed helper (a use-after-free at window close). The omnibox popup still keeps an expanded-on-hover region collapsed |
| Native tab drags (`GetTabDragTarget()`) | No drag handler, so no native drag targets; there are no native tabs to drag |
| `BrowserView::UpdateAccessibleNameForTabAt()` `CHECK`ed the tab's view, when the permission chip shows or hides and when a split changes | Returns without one: blocking a permission prompt crashed |
| Link drops: the region was the drop target while the strip existed | The sidebar page takes them (below) |

Everything else in `BaseTabStripRegionView` already handled a missing node
tree (`GetTabAnchorView()` returns null, for example).

**Link drops.** A link dragged in from a page or another app opens as a new
entry where it's dropped: before or after a row, into a folder, or at the
end of a section (`PageHandler.OpenLink(url, parent_id, index)`, http(s) and
file URLs only). The entry opens in the foreground. The document takes every
drag that no drop target took, with `dropEffect = 'none'`, so nothing
navigates the sidebar's own page.

**Dragging out of the sidebar.** An entry dropped anywhere but on a
sidebar, over a page (its own window's too), another app or the desktop,
opens in a little window ([little-window.md](little-window.md)) centered
on the display it's dropped on. A live tab moves as
it is, as when a little window's page moves the other way; an unloaded
entry's page loads there.

- The page: the drag carries the entry's id as
  `application/x-compass-sidebar-entry`, not as text, so no other app (a
  text editor, a chat) takes the drop. A drag that ends (`dragend`) with
  `dropEffect` `'none'` and an entry still being dragged (a drop on the
  sidebar ends the drag first) calls `PageHandler.DropNodeOutside(id, x,
  y)` with the event's `clientX` and `clientY`.
- The handler adds them to the sidebar's origin on screen (it's always at
  100%) for the drop point. Not the pointer at the call: macOS slides a
  refused drag's image back first, and the pointer may have moved on. Not
  the event's `screenX` and `screenY`, which macOS flips by the wrong
  display's height on a second display.
- It does nothing if a Compass sidebar is on top there
  (`IsOverCompassSidebar()`: the window on top, of any app, is a Compass
  window, and a `CompassSidebarView` in it shows at the point), or for a
  folder, a split or a pane. On top, not any Compass window whose bounds
  hold the point: one under another app's window, or on another desktop
  (macOS Space, Windows virtual desktop), would make a drop there do
  nothing. macOS asks the window server
  (`+[NSWindow windowNumberAtPoint:belowWindowWithWindowNumber:]`),
  Windows `WindowFromPoint()`'s top-level window, Linux
  `display::Screen::GetWindowAtScreenPoint()` (X11 knows the stacking;
  Wayland only the window under the pointer, if it's Compass's).
- A live tab, in this window or another one showing the space, leaves
  through its window's `TabStripBridge::ReleaseTab()`: the strip removal
  isn't mirrored (no placeholder), and the node goes as if the tab had
  closed, without a Cmd+Z step: a Today entry is removed, a pinned entry or
  a favorite goes back to its saved page, unloaded. A window left without
  tabs stays, on an empty tab. `OpenTabInLittleWindowAt()` appends it to a
  new little window.
- An unloaded Today entry is removed, and its URL opens in a new little
  window (`OpenLittleWindowAt()`); a pinned one or a favorite stays.
- The little window stays in front. On macOS, Chromium runs a page's drop
  even when the page refused it, and then brings the page's window to the
  front (`WebDragBookmarkHandlerMac::OnDrop()`), racing with the sidebar's
  `dragend`: not for a sidebar entry (`web_drag_dest_mac.mm`, patches/).
  A window left on its empty page opens the command bar, which shows
  without taking the activation while its window isn't active
  (`CommandBarBubble::ShowUI()`): a key child window would bring its window
  to the front.
- A drag cancelled with Esc outside the sidebar can't be told from a drop
  there, so it opens a little window too. So does a drop on a page that
  takes nothing; a page that takes any drop (a drop zone) keeps it.

Hover cards and keyboard navigation came later (see their sections).

**Tests:** browser tests that the region has no `TabStripView` and a sized
sidebar, that resizing and collapsing work, and that a dropped link opens
in Pinned without navigating the sidebar; `ReleasingATabRemovesItsTodayNode`,
`ReleasingAPinnedTabUnloadsItsEntry` and
`LittleWindowBrowserTest.DraggedOutTabMovesThere` and
`EntryDragsCarryNoText` for dragging out.

## Today auto-archive

Goal: Today doesn't fill up with entries nobody looks at, as in Arc. An
entry that goes unseen for its space's delay (12 hours by default) moves to
the space's archive, from where one click brings it back.

**Last active.** Each tab node has a last-active time, saved with it in the
sidebar file. A window's bridge stamps the entry it shows when it starts
showing it and again when it stops (the strip's active-tab change), so the
clock starts when the entry leaves the screen. A tab with no time yet (opened
in the background, or loaded from an older file) gets one the first time the
archiver sees it, so it gets a full delay too. A split counts from its most
recently shown pane.

**The archiver.** `SpaceModel::ArchiveIdleEntries(now, keep)` archives every
Today entry whose time is older than the space's delay, except those `keep`
spares. Pinned entries are never archived. `SpaceService` runs it for every
space 30 s after the file loads, so restored tabs have taken over their
entries, and then every 10 minutes. It keeps entries that a window shows
(a placeholder counts), and entries with a tab playing sound.

**Archiving** records the entry's tabs (title and URL; a split keeps its
panes) with the time, then removes the entry, which closes its live tabs
with history, so ⌘⇧T still works. New tab and blank pages aren't recorded.
The archive is per space (this settles the open question in
ARCHITECTURE.md §15), newest first, and keeps the last 100 entries. It's
saved in the sidebar file as the space's `"archive"`. It isn't searchable
yet; that wants SQLite (D12).

**Restoring** puts the entry back at the end of Today, unloaded, and opens it
in the foreground (a split opens its first pane).

**UI.** Today gets a header with an archive button. It opens the archive in a
bubble beside the sidebar, pointing at the button, in the space editor's look
(chrome://compass-archive; `browser/ui/views/archive_bubble/`,
`browser/ui/webui/archive/`, `resources/sidebar/archive/`): the archived
entries with their age, × on the row under the pointer to drop one, and Clear.
Clicking one brings it back and closes the bubble; the button again, or Esc,
closes it. Empty, it says when entries are archived. The bubble follows the
window to another space.
The space editor (spaces.md, "UI") has "Archive Today tabs after": 12 hours, 24 hours, 7 days,
30 days or never. The file stores it as `"archive_after_hours"` (0 for never).

Mojo: `Space.archive_after_hours`; `PageHandler.SetArchiveAfter(space_id,
hours)` and `ToggleArchive(rect)`. The bubble's `archive.mojom`:
`GetArchive()` (entries and the delay), `RestoreArchived(id)`,
`RemoveArchived(id)`, `ClearArchive()`, and `Page.ArchiveChanged()` on every
change or space switch.

**Tests:** model (idle entries, splits, never, the cap, restoring),
serializer (last active, delay and archive round trip; older files get the
default), a bridge test (unseen tabs close and archive, the shown one stays),
a page handler test for the delay, `ArchiveBubbleBrowserTest` (empty hint,
toggling) and `CompassSidebarBrowserTest.ArchivePanel` (restoring from the
bubble).

## Undo closing

Goal: Cmd+Z brings back what the user just closed, and
Cmd+Shift+Z closes it again, for unloaded entries too. Upstream's
reopen-closed-tab knows only tabs that had a `WebContents`, and the sidebar
closes entries that never had one: an unloaded Today entry, a pinned
entry's ×, a deleted folder.

**The stack.** `ClosedEntries` (`browser/sidebar/closed_entries.h`), one per
profile on `SpaceService`, in memory, the last 25 steps. A step is what one
user action closed: a tab, a split, a folder, Clear Today. Each entry keeps
either its subtree as data (`SerializeEntry()`, so custom titles, the pinned
URL, mute and collapse come back) with its node IDs, parent, previous
sibling and index, or, for a pinned tab or favorite that stayed unloaded,
the page it showed before it went back to its pinned URL. IDs are kept:
putting a node back under its old ID revives it on the sync server (sync.md,
"Create over a tombstone"). A step also keeps, for the tabs that were open,
the ID of the TabRestoreService entry upstream made as each closed
(`TabStripModelChange::RemovedTab::session_id`), which has its history.

**Recording.** Only closes the user makes:
- `TabStripBridge::RemoveNodeForTab()`: a tab closing on its own (Cmd+W, its
  ×, the page, an extension, Claude). It knows whether the window showed it
  and its TabRestoreService entry. Not when its window closes, or when it
  moves to another window.
- `SidebarPageHandler`: `CloseNode()` (a tab, unloaded or open in any window,
  which then closes there and is recorded there; a Today split as a whole),
  `DeleteNode()` (a pinned entry, a folder) and `ClearToday()` (every Today
  entry, folders too, as one step). It records before anything closes and
  marks the open tabs it closes as expected (`ExpectClose()`), so their
  bridge adds only their history to the step.
- Not archiving, sync, moves between spaces, or `RestoredTabMatcher`.
- A Today folder that closes as it empties is recorded in the entry's
  place, with it; a pane whose split ends as it leaves keeps the other
  pane, and comes back split with it.

**Undo** (`UndoClose()`, `browser/window_sync/undo_close.h`): the window
switches to the step's space if it shows another, the entries come back,
unloaded, after the sibling they followed (a parent that's gone sends them
to the top of Today, or the end of Pinned), and the tab its window showed
(else the first that was open) opens and is shown. That tab comes back with
its history: `TabStripBridge::ReopenNode()` asks TabRestoreService for its
entry in this window, adopting the restored tab for the node, and falls
back to its URL if the entry is gone. The others come back unloaded.

**Redo** (`RedoClose()`) closes the step's entries again, recording a new
step without dropping the other redos. Any other close drops them.

**Keys.**
- `kUndoCloseTabCommand` and `kRedoCloseTabCommand`, Cmd+Z and Cmd+Shift+Z
  on macOS, customizable ("Undo closing a tab").
- They run only on keys the page passed on: `DelayedCommandForKeyEvent()`,
  a hook in upstream's `DelayedWebContentsCommandForKeyEvent()`, as Cmd+Left
  for Back. A page that handles them (an editor, a drawing app) keeps them.
- From the sidebar too: `CompassSidebarView::HandleKeyboardEvent()` hands
  the keys its page passes on to the window, as a tab's are
  (`views::WebView` drops them). Without it, Cmd+Z after a click on a
  row's × did nothing until the page had the focus again.
- In a page whose focused element is editable, they're the Edit menu's Undo
  and Redo (`WebContents::Undo()`), so typing undoes as before. In native
  text fields (the omnibox) the keys never reach them: the Edit menu has
  them first.
- **Reopen Closed Tab** (Cmd+Shift+T, the File menu) undoes the same stack
  and is enabled while it has a step (`IsBrowserCommandEnabled()`), since
  upstream's state doesn't know unloaded entries. With nothing to undo,
  upstream restores what it has (a closed window, an archived tab).
- Other platforms have the commands but no default keys yet.

**Tests:** `ClosedEntriesTest` (places, folders, splits, a pinned tab's page,
which tab opens, steps and redo, the cap), bridge tests (Cmd+W undone and
shown, redo, a pinned tab's page, a pane back in its split, window closes
not recorded), page handler tests (an unloaded entry, Clear Today in one
step, a deleted pinned folder and its redo, Reopen Closed Tab enabled) and
`CompassShortcutsBrowserTest.UndoCloseTab` (keys after the page; in a
field, the field's).

## Browser UI, not a page

The sidebar's page drops what a web page would do but the browser's own UI
doesn't:

- No zoom. `CompassSidebarView::PreHandleGestureEvent()` drops pinches and
  smart zoom (a two-finger double tap) before the page sees them; the page
  cancels Ctrl+wheel, which a pinch also arrives as. `CompassSidebarUI` is a
  `TopChromeWebUIController`, so the page stays at 100% whatever the default
  page zoom.
- No text selection or text cursor (`app.css`), except in the name fields
  being edited, which have no spellcheck or autocomplete either.
- No horizontal rubber band or scroll chaining (`overscroll-behavior-x:
  none`), so a horizontal swipe is the space switcher's, never back or
  forward. Lists still rubber-band vertically at their ends, as native lists
  do (`contain`: no chaining to the list around them).
- A tab opened or switched to off the list's edges scrolls into sight, just
  enough to show its row (`revealRow_()`). So does one opened in the
  background in this window, unless the pointer is on the sidebar or
  something is being dragged, so the rows don't move under it. Not a tab in a
  collapsed folder, nor entries from other windows, sync or live folders.
- Favicons can't be dragged out alone: a drag from one moves its row.
- No native context menu outside the name fields, and drops outside the
  drop targets do nothing (both already in `app.ts`).

## Keyboard navigation

Goal: the sidebar's entries can be used without a mouse.

The page handles it alone. Tab rows (panes too) and folder rows take the
focus (`tabindex="-1"`), and the list of sections is the one tab stop:
tabbing into it lands on the active entry, or the first one. While a row has
the focus, the list leaves the tab order, so Shift+Tab leaves the sidebar
instead of landing back on it.

| Key | Does |
|---|---|
| ↑ ↓, Home, End | Moves between rows as they show (collapsed folders' children are skipped) |
| → | Expands a collapsed folder, or goes to its first child |
| ← | Collapses an expanded folder, or goes to the parent folder |
| Enter, Space | Activates a tab (the focus stays in the sidebar), or toggles a folder |
| Delete, Backspace | Closes a tab, as its × does; the focus moves to the next row |
| F2 | Renames a folder; Enter or Escape gives the focus back to its row |

Focus shows with `:focus-visible`, so clicks don't draw a ring. There's no
shortcut that moves the focus from the page to the sidebar yet.

A click on an entry leaves the keyboard to the page it shows: Space pauses a
video without a click into the page first (Discord, "Extra click"). Upstream,
the tab being left keeps the focused view for its return
(`ChromeWebContentsViewFocusHelper::StoreFocus()`), and with the sidebar
that's the sidebar itself, focused by the click; so every tab shown again,
or shown after the one in front closed, gave the keyboard back to the
sidebar. The sidebar's view carries `kCompassSidebarElementId`, and the
patched `StoreFocus()` doesn't keep a focus inside it, as upstream already
does for the WebUI toolbar. Keys are the other way round: after Enter or
Space showed another tab, or Delete closed the shown one, the page asks for
the keyboard back (`FocusSidebar()`) once it hears of the new active entry,
so ↑ ↓ go on working; a click in the sidebar in between cancels that.

Favorites tiles come before these rows; see command-bar.md, "Slice 4",
"Keyboard".

## Selecting several entries

Goal: act on several tabs at once (issue #14), as in Finder and Arc.

- **Selecting** (the page, `app.ts`): Cmd+click (Ctrl+click on Windows
  and Linux; on macOS Ctrl+click is the context menu) adds an entry to the
  selection or takes it out; the first one also takes in the active entry.
  Shift+click selects from the anchor (the entry last clicked, else the
  active one) to the clicked one, as the list shows them (collapsed
  folders' entries left out); Cmd+Shift+click adds that range. Neither
  shows the clicked tab. A plain click on a tab or a favorite, Esc in the
  list, or a right-click outside the selection ends it.
- **What** can be selected: tabs and splits of Pinned and Today (a pane
  selects its split), not favorites or folders. Entries that leave (closed,
  moved away, another space shown) leave the selection
  (`pruneSelection_()`, before each render). Selected rows get
  `[selected]`, a tint of the accent.
- **Acting**, with two or more selected:
  - **Right-click** a selected row: the selection's menu
    (`ShowSelectionMenu()`, `SidebarPageHandler::CreateSelectionMenu()`):
    Pin # Tabs or Unpin # Tabs (Unpin when every one is pinned), Mute or
    Unmute their open tabs (Unmute when every one is muted), New Folder
    with # Tabs (where the first is; its name then shows to be typed),
    Move to Space ▸, and Close # Tabs.
  - **Delete or Backspace** on a selected row closes them all
    (`CloseNodes()`); so does **Cmd+W** (Ctrl+W), wherever the focus is:
    Close Tab takes the selection over the active tab
    (`CloseSidebarSelection()`, from `HandleBrowserCommand()`; issue #53).
  - **Dragging** a selected row moves them all, in order, to where it's
    dropped (`MoveNodes()`: each goes before the first entry at the drop
    slot that isn't moving), into Pinned, Today, a folder or the favorites;
    not into a split, and not outside the window.
  - **Cmd+D** (Ctrl+D) pins or unpins them all: the page sends the
    selection (`SetSelection()`, kept by `WindowFeatures`), and
    `TogglePinActiveEntry()` takes it over the active tab
    (`TogglePinnedAll()`, shortcuts.md).
- **Closing** several is one step for Cmd+Z (`ClosedEntries::ScopedStep`
  around each `CloseSidebarEntry()`). Pinning and unpinning keep their
  order: pinned at the end of Pinned, unpinned at the top of Today.
- Desktop only for now.
- Tests: `SidebarPageHandlerTest.SelectionMenu`, `ClosesSeveralAsOneStep`,
  `MovesSeveralInOrder`, `PinShortcutTakesTheSelection`,
  `CloseShortcutTakesTheSelection`,
  `PinToggleTest.SeveralEntries`, `CompassSidebarBrowserTest.SelectsSeveralEntries`.

## Recent tabs

Goal: Ctrl+Tab goes through the window's entries in recently used order,
as Arc's does, rather than down the sidebar.

- **Keys.** Ctrl+Tab picks the entry shown before this one; pressed again
  while Ctrl is held, it goes further back (Ctrl+Shift+Tab, the other way:
  from the oldest). Releasing Ctrl switches. Held over 150 ms, a row of
  cards shows, centered over the window: each entry's screenshot (a live
  tab's `ThumbnailImage`; its favicon, large, until then or if unloaded),
  favicon and title, the picked one outlined. The row fits the window: cards
  shrink (screenshots 200 down to 140 DIP wide, 16:10), then show as many as
  fit, the row sliding to keep the picked one in view. While it shows, ← → move,
  Return or Space switch, Esc stays, and a click on a card switches. W
  (Ctrl+W, Ctrl being held) closes the picked card's entry as its × in the
  sidebar does (`CloseSidebarEntry()`, `undo_close.h`, which the × uses
  too: a pinned entry or favorite stays, unloaded; one step for Cmd+Z), and
  the cards show again without it, the next one picked. A quick
  tap switches without the cards.
- **Which entries.** The window's space (Pinned and Today) and the
  favorites, by `SidebarNode::last_active()` (the time `TabStripBridge`
  records as the window leaves and shows a tab), newest first, the shown one
  first; entries never shown aren't listed, nor unloaded ones: a pinned
  entry or favorite closed with its × stays in the sidebar, but Ctrl+Tab
  goes through open tabs only (#19; a first version opened them again). A split is one entry, of its open panes: it opens its newest
  one. At most 8 (`TabSwitcher::kMaxEntries`)
  (`GetRecentEntries()`, `browser/ui/views/tab_switcher/recent_entries.*`).
- **How.** `compass::HandleBrowserCommand()` (command_bar.cc) first asks
  `HandleTabSwitcherCommand()`, which takes Ctrl+Tab's and Ctrl+Shift+Tab's
  own commands, `IDC_CYCLE_TO_NEXT_TAB` and `IDC_CYCLE_TO_PREV_TAB`
  (upstream's `accelerator_table.cc`, every platform; they replace upstream's
  own MRU, `kCtrlTabMru`, while the setting is on). Next tab and Previous tab
  (Cmd+⌥→, Ctrl+Page Down, …) aren't the switcher's: they stay in sidebar
  order. A first version took Next tab when its keys were Ctrl+Tab, but
  Ctrl+Tab never runs Next tab, so it did nothing in the browser, while its
  tests, which ran Next tab themselves, passed. `TabSwitcher`
  (`tab_switcher.*`, owned by the window's sidebar view, as
  `DevModeController`) keeps the picked entries by id; `SwitcherKeys` watches
  Ctrl's release and the switch's keys while it runs (an `NSEvent` local
  monitor; an `aura::Env` handler), taking Esc, Return, Space and the arrows
  from the page. The cards are `TabSwitcherView` in a non-activatable
  `BubbleDialogDelegate` (`BubbleBorder::FLOAT`, anchored to the window's
  bounds), so the keys keep going to the window. A switch whose Ctrl went
  up unseen (another app came forward) ends at the next Ctrl+Tab.
- **Setting.** Settings › Keyboard shortcuts, "Ctrl+Tab goes to recently
  used tabs" (`compass.tabs.ctrl_tab_recent`, on; doesn't sync). Off,
  Ctrl+Tab is Next tab again.
- **Tests:** `RecentEntriesTest.*`; `CompassSidebarBrowserTest.
  RecentTabsSwitcherTap`, `RecentTabsSwitcherCards` and
  `RecentTabsSwitcherFits` (the narrowest window, six tabs) and
  `RecentTabsSwitcherClose`;
  `CompassShortcutsBrowserTest.SettingsPage` (the setting).
- **Not tried by hand on Windows or Linux** yet; the aura key handling is
  built only there.

## Hover cards

Goal: resting the pointer on a tab shows upstream's hover card next to the
sidebar: the full title, the domain, and a preview of a live tab.

**Upstream's bubble, our anchor.** `TabHoverCardBubbleView` takes any
`HoverCardAnchorTarget`, so the native card is reused without the native
strip. `SidebarHoverCard` (`browser/ui/views/sidebar/`) is user data on the
sidebar page's WebContents. It owns the bubble and an empty anchor view, a
child of `CompassSidebarView` as wide as the sidebar and placed over the
hovered row, so the card opens to the sidebar's right (`LEFT_TOP`). Moving
the anchor moves the card. Upstream's `TabHoverCardController` isn't used: it
needs a `TabStripRegionView` and native tab views.

**Data.** A live tab's card comes from `tabs::TabData::FromTabInterface()`,
as upstream's does, wherever the tab lives. An unloaded entry gets its title
and URL. A live tab that isn't the window's active one gets a preview,
through upstream's `TabHoverCardThumbnailObserver`; a placeholder shows until
it arrives. A tab gets its image when it goes to the background; one that was
never shown is captured in the background while its card is up, which takes
a few seconds (much longer in a debug build). As upstream's controller does,
a new card gets its content before it shows, and it's sized to its content
each time. Previews follow upstream's rule: the `kTabHoverCardImages`
feature and the user's setting (Settings > Appearance). Without the feature,
tabs have no `ThumbnailTabHelper`, so there's nothing to show. Upstream turns
the feature off on macOS only; Compass turns it on everywhere (one-line patch
to `ui_features.cc`).

**The page decides when.** It sends `ShowHoverCard(id, row_top, row_height)`
after the pointer rests on a tab for 500 ms (upstream's delay), and right
away while a card is up, so moving down the list moves the card. Crossing
the gap between rows doesn't hide it. Leaving the list sends
`ReleaseHoverCard()` (below); pressing, dragging, scrolling or the row going
away sends `HideHoverCard()`. A pressed tab
doesn't show its card again until the pointer moves to another tab. Folders
and splits as a whole have no card; panes do. The card can't take focus or
activate the window; only a plugin preview's rows take clicks (below).

**Plugin previews.** A tab whose page a plugin previews
(docs/design/live-folders.md, "Tab previews") shows the plugin's rows where
the screenshot would go, unless it's the window's active tab. A small patch
to `TabHoverCardBubbleView` adds `SetCustomPreview(view)`, which hides the
thumbnail and puts the view in its place (null brings the thumbnail back).
`SidebarHoverCard::Show()` asks `TabPreviewService`: a fresh result shows
at once (`TabPreviewView`: a header, a row per item with its title,
subtitle, badge and how long ago, a footer); otherwise a "Loading…" row
shows until the plugin answers, and nothing to show brings the screenshot
back. Answers for a row the card has left are dropped. To hide the wait,
the page sends `PrefetchHoverPreview(id)` when the 500 ms timer starts, so
the card usually opens filled. An unloaded tab shows what its page showed
last time ("Last seen 10:42"), or, with the session granted, what the
plugin fetched. Test: `CompassSidebarPreviewBrowserTest.HoverCardPluginPreview`.

**Clicking a preview's rows.** A preview's rows light up under the pointer
and take clicks (`TabPreviewView::ItemCallback`; what a click does is in
live-folders.md, "Tab previews"). Upstream's card ignores the mouse on
macOS and Linux, so the patch also adds `InitParams::accept_events`, which
the sidebar's cards set; it still can't activate the window or take focus.
To reach the rows, the card has to outlive the pointer leaving the row:
when the pointer leaves the rows, the page sends `ReleaseHoverCard()`
instead of `HideHoverCard()`. A card with clickable rows then stays while
the pointer is on the row, on the card, or in the gap between them
(a `views::MouseWatcher`), and hides 300 ms after it's elsewhere, or at
once on a press elsewhere. Any other card hides at once, as before. A
click closes the card. Test:
`CompassSidebarPreviewBrowserTest.HoverCardPluginPreviewClicks`.

**Badges.** A plugin's notification count shows on its tab's row: a pill
at the row's end, a dot when there's no number, a dot in a favorite tile's
corner (`Node.badge_count`, `Page.NodeBadgeChanged()`;
docs/design/live-folders.md, "Badges"). Test:
`CompassSidebarPreviewBrowserTest.PluginBadges`.

**Not done:** cards for keyboard focus, upstream's slide and fade
animations, and the memory usage footer.

**Tests:** a browser test drives the page's hover handling and checks the
card shows, moves and hides. The keyboard handling is checked by driving the
page in a browser test too.

## Context menus

Goal: right-clicking an entry offers what can be done with it, as in Arc,
without dragging or hunting for buttons.

**Native menus, built by the browser.** The page only says where it was
right-clicked: `PageHandler.ShowContextMenu(id, x, y)`, for the row or tile
under the pointer (a pane's own ID inside a split), in page coordinates.
`SidebarPageHandler::CreateContextMenu()` builds a `ui::SimpleMenuModel` for
the node, and `SidebarContextMenu` (`browser/ui/views/sidebar/`, user data on
the sidebar page's WebContents, like the hover card) runs it with upstream's
`views::MenuRunner` at that point, converted to the screen. A native menu
isn't clipped by the narrow sidebar, looks like the platform's and handles the
keyboard and accessibility itself. The menu's commands go back to the handler
by node ID, so a node that went away while the menu was up is left alone, and
so is everything once the handler is gone.

The page's own menu (Back, Reload, Inspect) never shows in the sidebar; text
fields (a folder's or space's name) keep theirs. The context menu key opens
an entry's menu under its row.

| Entry | Menu |
|---|---|
| Today tab | Copy Link, Duplicate, Reload, Mute Tab, Hibernate Tab, Keep Tab Active · Pin, Add to Favorites, Move to Space ▸ · Close Tab |
| Pinned tab | Copy Link, Duplicate, Use This Page as Pinned URL, Back to Pinned URL, Reload, Mute Tab, Hibernate Tab, Keep Tab Active · Unpin, Add to Favorites, Move to Space ▸ · Close Tab, Remove from Pinned |
| Favorite | Copy Link, Duplicate, Use This Page as Favorite URL, Back to Favorite URL, Reload, Mute Tab, Hibernate Tab, Keep Tab Active · Close Tab, Remove from Favorites |
| Folder | New Folder, Rename, Icon and Color… ("Icon and color"), Undo Name or Suggest a Name (Claude, docs/design/ai-sidebar.md), Move to Space ▸ · Delete Folder |
| Split | Pin or Unpin, Move to Space ▸ · Close Split |
| Divider | Rename, Icon and Color…, Move to Space ▸ · Delete Divider |
| Pane | Copy Link, Reload, Mute Tab, Hibernate Tab, Keep Tab Active · Close Tab |

The two pinned URL items show only while the entry is on another page than
its pinned URL (see "Pinned URL"); a pinned pane gets them too.
In incognito, which has no Pinned, Pin and Unpin are left out (see
"Incognito").

- **Reload**, **Mute Tab** and **Close Tab** only for live tabs; a muted
  tab gets **Unmute Tab** instead (see "Sound"). An unloaded Today entry
  gets **Remove** instead, as its × does.
- **Hibernate Tab** only for a live tab that's loaded and off screen (not
  the one its window shows, nor a pane of the split it shows); see
  "Hibernating".
- **Keep Tab Active**, on every tab (loaded or not, panes and favorites
  too); see "Hibernating". A check item on macOS, whose menu has a column of
  its own for the check. On Windows and Linux a views menu would draw the
  check in the icon column and push the item's icon over by one, out of line
  with the rest, so there it's a plain item that keeps its icon, with the
  check at the end of the row (its minor icon, the Solar "check" glyph) and
  "Keep Tab Active, on" for screen readers: the design file's menu item
  (FigCraft, Compass Desktop, Components › Menu item) has a Checked property
  that shows the check there.
- **Pin** adds to the end of Pinned; **Unpin** puts the entry at the top of
  Today, which keeps its tab where it was in the strip.
- **Move to Space** lists the other spaces and is left out with only one. It
  moves as dragging onto a space button does (`MoveEntryToSpace()`). Other
  profiles' spaces follow, each profile's under the title "Reopen in
  <profile>": the page loads again there ([spaces.md](spaces.md), "Moving
  entries to another profile"). A profile that can't take the entry isn't
  listed.
- **Duplicate** copies a tab that's live in this window with its history
  (`chrome::DuplicateTabAt()`); the bridge puts the copy's Today entry after
  it. Otherwise it opens a new Today entry for the URL, after the entry in
  Today, or at the top, in the foreground.
- **Rename** asks the page to edit the folder's name in place
  (`Page.StartRename(id)`), as a double-click does. **New Folder** adds
  "New Folder" at the end of the folder.

Labels are messages in `strings/sidebar_strings.grdp` (branding.md,
"Compass's own strings").

**Not yet:** menus for the section headers and empty space (New Folder, New
Tab), Copy Link of a split, and opening in a new window.

**Tests:** page handler tests build each kind of menu and choose its
commands (pin, unpin, remove, favorites, move to space, duplicate live and
unloaded, copy link, folder commands, a node gone before the choice). A
browser test right-clicks rows in the page and checks the menu, its
position and Rename (`SidebarContextMenu::SetShowCallbackForTesting()`
hands the model over instead of running a native menu, which would block the
test).

## Hibernating

**Hibernate Tab** frees a background tab's memory without closing it: the
handler discards its contents (`TabLifecycleUnitExternal::DiscardTab()`, as
`chrome.tabs.discard()` and Memory Saver do). The tab stays in the strip and
its entry stays live, with its back and forward history; showing it loads
the page again. Any entry can hibernate, Today's too, which unlike closing
keeps it in the sidebar.

`LiveTabRegistry` follows whether each live tab is discarded
(`WebContents::WasDiscarded()`, which clears as its reload starts) and tells
observers (`OnNodeHibernatedChanged()`); the page gets `Node.hibernated` and
`Page.NodeHibernatedChanged()`, and dims a hibernated row's icon and title
as it does an unloaded entry's. Tabs Memory Saver discards look the same.

### On their own

Goal (Discord #ideas, "Browser Menu, Sidebar Customisation & Automatic Tab
Hibernation"): tabs hibernate by themselves after a time the user picks,
except the ones they want kept.

- **When.** Upstream's Memory Saver does it: a hidden tab's timer starts as
  it leaves the screen, and a tab shown again stops it. Settings' "Hibernate
  inactive tabs" (docs/design/settings-window.md, "Advanced") turns it off,
  leaves upstream's timing ("Automatically": 2 to 6 hours by its
  aggressiveness, and not for tabs revisited often), or sets a delay in
  Local State's `compass.tabs.hibernate_after_minutes` (1 to 1440). The
  tuning manager passes the delay to `MemorySaverModePolicy::
  SetCustomTimeBeforeDiscard()` (patches), which restarts the timers; with a
  delay, the revisit limit goes, and a tab that can't be discarded when its
  timer ends is tried again after the same delay.
- **What stays.** Upstream already keeps tabs that play or played sound in
  the last minute, are in picture-in-picture, capture the camera, the
  microphone, a window or the screen (calls), are mirrored, use Bluetooth or
  USB, have unsaved form edits or DevTools open, or changed their title or
  favicon in the background (chats). Downloads go on without their tab.
  Compass adds `compass::ShouldKeepTabActive()`
  (`browser/window_sync/tab_hibernation.cc`), which upstream's
  `DiscardEligibilityPolicy` asks for every discard but the user's own
  (patch, through the header-only `:hibernation_hooks`): it's asked at the
  moment of the discard, so nothing has to follow moves or pref changes.
  - **Keep Tab Active**, the tab's menu: `SidebarNode::keep_active()`,
    saved with the entry like `muted()`, not synced (a sync recreation
    keeps it). Memory pressure's discards leave it too.
  - **Keep pinned tabs and favorites active**, settings
    (`compass.tabs.keep_pinned_active`, off): an entry in Favorites or under
    a space's Pinned (a split's panes too).
  - Hibernate Tab still hibernates either.
- **Not yet:** a list of sites that always stay active (upstream's
  `tab_discarding.exceptions` exists, with no settings for it); Android and
  iOS.
- **Tests:** `CompassSidebarBrowserTest.HibernatesAfterTheDelay` (the pref
  sets the delay; a pinned tab with the switch on and a tab kept active stay
  loaded, then hibernate once let go; a tab shown and hidden again hibernates
  again), `SidebarSerializerTest.RoundTripsTabsKeptActive`,
  `SettingsWindowBrowserTest.AdvancedPane` (the menu, Custom's field, the
  switch).

## Sound

Goal: as in Arc, a tab that plays sound shows a speaker on its row, and
clicking the speaker mutes it. A tab that isn't playing is muted ahead of
time from its context menu.

- `LiveTabRegistry` follows every live tab's sound, profile-wide, so a
  tab's speaker shows in every window of its space: whether its contents
  are muted (`WebContentsObserver::DidUpdateAudioMutingState()`), and
  whether they played sound in the last two seconds (upstream's
  `RecentlyAudibleHelper`, the same signal as the tab strip's alert icon,
  so the speaker doesn't flicker between sounds). It follows the contents a
  discarded tab swaps to. `Observer::OnNodeAudioChanged()` reports changes.
- `Node.audio` (`kNone`, `kAudible`, `kMuted`) carries it in the tree, and
  `Page.NodeAudioChanged()` sends changes. Muted wins over playing: a muted
  tab shows the crossed-out speaker whether or not it plays, so a tab muted
  from the menu shows it can be unmuted.
- The speaker sits after the title on tab rows and panes, and in a
  favorite tile's top-left corner. Clicking it sends
  `PageHandler.SetNodeMuted(id, muted)`, which mutes through upstream's
  `SetTabAudioMuted()` with `TabMutedReason::kAudioIndicator`, as the tab
  strip's icon does. Tiles have no ×: a favorite closes
  or goes through its context menu (Close Tab, Remove from Favorites).
- **Mute Tab** / **Unmute Tab** in a live tab's context menu do the same.
- **Cmd+Shift+M** (`kToggleTabMuteCommand`, shortcuts.md) mutes or unmutes
  the window's active tab; it can be changed on the shortcuts settings page.

### Muted entries

As in Arc (`savedMuteStatus`), muting belongs to the entry, not only to its
live tab: a muted pinned tab or favorite closed and opened again, or a
muted Today entry after a relaunch, comes back muted.

- `SidebarNode::muted()` (tabs only), set with `SpaceModel::SetMuted()`,
  which notifies `OnNodeChanged()`. The store saves it on the tab
  (`"muted": true`; absent means not muted, so older files load as before).
- It follows the live tab, however that was muted (speaker, menu,
  Cmd+Shift+M, an extension, upstream's UI): `LiveTabRegistry` reports
  `Observer::OnNodeMutingChanged()` from the contents'
  `DidUpdateAudioMutingState()`, and `SpaceService` sets the node's flag in
  a posted task (the call can come in the middle of the registry's or a
  model's notifications, which don't allow nesting). A muted tab that gains
  an entry mutes the entry. Closing a tab leaves the flag as it is.
- `LiveTabRegistry::Register()` mutes a muted entry's tab before it tells
  anyone the entry is live, and mutes the contents a discard swaps in. Its
  own muting isn't reported back.
- An unloaded muted entry shows no speaker; it shows the crossed-out one
  once it opens.
- Not synced to other devices (the spaces sync proto has no field for it);
  the sync bridge keeps it when it copies a node locally.
- Tests: `SidebarSerializerTest.RoundTripsMutedTabs`,
  `SidebarPageHandlerTest.AMutedEntryReopensMuted`, and the Arc import's
  `SidebarImportTest.MutedTabsStayMuted`.

## Favorites layout

Favorites are tiles at the top of the sidebar, sharing each row's width
(`#favorites`, `app.css`): at least 48 DIP wide, as many as fit.

- **Compact favorites** (`compass.sidebar.compact_favorites`, #35): 34 DIP
  tiles and 16 DIP icons, 4 DIP apart, so more fit.
- **Favorites per row** (`compass.sidebar.favorites_per_row`, #50): 0, as
  many as fit (the default), or 2, 3 or 4. The page gets it with
  `Page.SetFavoritesPerRow()` and sets `per-row` and `--per-row` on
  `#favorites`, whose tiles then take a column's width each, the last
  row's too; with Compact favorites they're only shorter. Design › Sidebar.
- **Test:** `SidebarPageHandlerTest.CompactFavorites`, `FavoritesPerRow`.

## Favorites per space

Favorites are the profile's: every space shows the same ones. **Separate
favorites for each space** (`compass.sidebar.favorites_per_space`, off, #77;
Design › Sidebar) lets each space have its own beside those.

- There is still one list of favorites, in one order. A favorite may carry a
  space (`SidebarNode::favorite_space()`, "space" in the sidebar's file,
  `favorite_space_uuid` in sync): the only one that shows it.
- **On:** a space shows the favorites without a space and its own
  (`SpaceList::ShowsFavorite()`). A favorite added now gets the space it's
  added in. Its menu has **Show Only in This Space**, or **Show in Every
  Space** if it has one. Existing favorites stay in every space.
- **Off:** every space shows them all, and new ones get no space. Those that
  have one keep it, for when the setting is on again.
- Deleting a space makes its own favorites every space's
  (`SpaceList::ReleaseFavoritesOf()`), so it never loses any. Those of a space
  that stays on this device do too, but don't start to sync: they keep the
  space's ID until the user picks **Show in Every Space**, which their menu
  then has with the setting off too.
- A favorite whose space isn't there (not synced yet, or as above) shows in
  every space.
- Leaving the favorites (to Pinned or Today) drops the space. A space assigned
  to another profile takes its own favorites along, setting on or off.
- Dragging a tile moves it among the shown ones: it goes right before the one
  it's dropped on in the whole list, or, at the end, right after the last shown
  one.
- **Tabs:** with the setting on, a favorite with a space is like the space's
  pinned entries: its live tab leaves the window with the space and comes back
  with it (spaces.md, "Switching, step by step"). The others' stay.
- **Sync:** the space syncs with the favorite, the setting doesn't (each device
  has its own, as for the rest of the sidebar's look). A client from before
  `favorite_space_uuid` shows such a favorite in every space and keeps the
  field; once it updates, it takes the space from what it kept
  (`CompassSpacesSyncBridge::AdoptFavoriteSpaces()`, iOS's
  `adoptFavoriteSpaces()`), or its next change would clear it everywhere. The
  sidebar's file notes that it did (`"favorite_spaces": true`): the older
  version drops the note along with the spaces. Favorites of a space that stays
  on this device ("On This Device Only") don't sync either.
- **Tests:** `SpaceListTest.FavoritesPerSpace`,
  `SpaceModelFavoritesTest.KeepTheirSpaceUntilTheyLeave`,
  `SidebarSerializerTest.FavoritesKeepTheirSpace`,
  `SidebarPageHandlerTest.FavoritesPerSpace`,
  `SpaceSwitchTest.AFavoriteOfOneSpaceLeavesWithIt` and
  `AFavoriteGivenToASpaceGoesThere`, and
  `CompassSpacesSyncBridgeTest.FavoritesKeepTheirSpace`,
  `FavoritesOfALocalSpaceStayHere`, `FavoritesOfADeletedLocalSpaceStayHere`,
  `FavoritesOfADeletedSpaceStay`, `UpdatingKeepsFavoritesSpaces` and
  `MergingFavoritesOfASpace`.

## Favicons

Rows and tiles show a page's icon from the profile's favicon database,
through `chrome://compass-favicon` (`CompassFaviconSource`, which serves
`chrome://favicon2` for any profile's entries). The `<img>` URL depends only
on the page, so a row that asked before the icon was saved (a page still
loading, a site visited for the first time) kept the default globe until a
restart (issue #11).

- `LiveTabRegistry` watches each live tab's `ContentFaviconDriver`
  (`FaviconDriverObserver::OnFaviconUpdated()`, skipping touch icons) and
  reports `Observer::OnNodeFaviconChanged()`. The driver saves the icon to
  history before it notifies, and history runs requests in order, so the
  next request finds it.
- `Page.NodeFaviconChanged(id)` sends it. The page counts the changes per
  page URL (`favicon.ts`) and adds the count as `v` to the icon's URL, so
  every row, pane and tile of that page loads it again on the next render.
  `chrome://favicon2` ignores parameters it doesn't know.

## Folder colors

#35 ("Colored folders like Dia"): a folder can have one of the space
palette's colors (blue, purple, pink, red, orange, yellow, green), or none.

- **Model.** `SidebarNode::color()`, the palette index as
  `CompassSpace.color` numbers them (2 blue to 8 green; 0 none),
  `SpaceModel::SetFolderColor()`; `FolderColorToSpaceColor()` gives the
  color. Saved as the folder's `"color"` (only with one); synced as
  `CompassNode.color` (field 20, absent for none), also in rooms. A client
  that predates it leaves the field as received; an unknown index is none.
- **Desktop.** Set in the "Icon and Color…" bubble ("Icon and color"), which
  also has any other color. The page gets `Node.color` as `#rrggbb` and
  draws the folder's icon in it, filled (`.folder-icon[colored]`: Solar's
  Bold folder instead of the Linear one).
- **iOS and Android.** In the "Icon and Color…" sheet, and a folder glyph in
  the color (ios.md and android.md, "Folders and dividers").
- Live folders have none: their icon is their source's.
- **Tests:** `SidebarSerializerTest.RoundTripsFolderColors`,
  `CompassSpacesSyncBridgeTest.FolderColorsSync`,
  `SidebarPageHandlerTest.NodeLooks`; iOS `FolderColorTests`,
  `FolderColorSyncTests`; Android `SidebarStateTest.readsLooksAndDividers`.

## Icon and color

**Icon and Color…**, in a folder's and a divider's menu, opens a bubble beside
its row (`ShowNodeLookBubble()`, `chrome://compass-node-look/?id=<node>`, in
the share sheet's look): the color (none, the palette's seven, or any, with
the eyedropper) and the icon (the space editor's glyphs and emoji; first, the
usual folder, or none for a divider). It closes with its entry.

- **Model.** `SidebarNode::icon()` is a `SpaceIcon`; a color off the palette
  is `custom_color()` (0xRRGGBB), with `color()` the palette's closest, which
  older versions show. `GetNodeColor()` gives the one to show.
  `CanHaveNodeLook()`: folders and dividers, not live folders.
- **Saved** as `"icon"` and `"custom_color"` beside `"color"`, and **synced**
  as `CompassNode.icon` and `color_rgb` (sync.md, "Space themes": the same
  rules as a space's).
- **The page** draws a symbol in the color and an emoji as it is
  (`.own-icon`, `.own-emoji`). Such an icon doesn't open as the folder's
  does, so the folder's row ends with a chevron: down open, right closed.
- **iOS and Android** have the same in a sheet, with fewer icons at first
  (ios.md and android.md, "Folders and dividers").
- **Tests:** `NodeLookBubbleBrowserTest.*`,
  `SpaceModelTest.NodeColorsAndIcons`,
  `SidebarSerializerTest.RoundTripsIconsCustomColorsAndDividers`,
  `CompassSpacesSyncBridgeTest.DividersIconsAndCustomColorsSync`,
  `SidebarPageHandlerTest.NodeLooks`.

## Dividers

A line between pinned entries, with an optional title and icon
(`SidebarNode::Type::kDivider`, `SpaceModel::AddDivider()`). The + menu's
**New Divider** adds one at the end of Pinned with its title ready to type;
left empty, it's a plain line. It's renamed, dragged and deleted as other
entries (no ×: Delete, or its menu).

- They go in Pinned and in folders. Not in Today itself: the page and
  `MoveNodeTo()` refuse it, though a folder moved to Today keeps its own. The
  model allows it, since sync creates nodes at a root's end before placing
  them. Not in favorites, splits, live folders or tab trees either.
- A Today folder with nothing but dividers is an empty one
  (`SidebarNode::CountEntries()`) and goes away; Clear Today takes them.
- The AI's list of tabs has them ("- divider"), as its moves count
  positions; bookmarks exports don't.
- **iOS and Android** show them, with New Divider in the space's menu (ios.md
  and android.md, "Folders and dividers"). Versions before that keep them,
  unshown, in place.
- In a shared folder or space, a client from before dividers (any platform)
  that can edit it deletes them for everyone: `RoomSync` takes a record its
  model doesn't have as removed.
- **Tests:** `SpaceModelTest.Dividers`, `SidebarPageHandlerTest.Dividers`,
  `CompassSidebarBrowserTest.DividersAndFolderStyles`, and those of "Icon
  and color".

## Folder style

Design › Sidebar › **Folder style** (`compass.sidebar.folder_style`,
`prefs::FolderStyle`), the page's `folder-style` attribute, the previews' too:

- **Plain** (0, the default): no decoration.
- **Guide line** (1): a 2px line in the folder's color, centered on its icon,
  from under its row to its last entry, which move in to clear it.
- **Cards** (2): each folder on a rounded card tinted with its color.

A folder without a color is grey, as a live folder, also inside a colored one
(`folder-color` and `--folder-color` are on each folder's own element). Tab
trees keep their look.

iOS and Android have the same three in Settings › **Folder Style**, on the
device only: phones keep the chevron before the folder's icon, so the line is
under it.

**Tests:** `SidebarPageHandlerTest.FolderStyle`,
`CompassSidebarBrowserTest.DividersAndFolderStyles`.

## The active tab's look

Design › Sidebar › **Active tab** (`compass.sidebar.active_tab`,
`prefs::ActiveTabLook`; Discord #ideas): how the tab or favorite the window
shows stands out.

- **Automatic** (0, the default): near-white in light mode, a translucent
  white in dark mode, as it was before the setting.
- **Soft** (1): translucent in both, so the space's color comes through.
- **Solid** (2): white with dark text in both.

`Page.SetActiveTabLook()` sets it as the page's `active-tab` attribute, and
on a swipe's previews (`app.css`). Tests:
`CompassSidebarBrowserTest.ActiveTabLook`,
`SidebarPageHandlerTest.ActiveTabAndMiniPlayersLook`.

## Now playing

Goal: as in Arc, a tab that plays media (or paused it) and isn't on screen
gets a "now playing" widget at the bottom of the sidebar, above the space
switcher. Several tabs, several widgets, stacked. Since Discord "UI
Refresh" idea 6 (a clip of another browser's player), one row: the tab's
icon, the media's title with the site under it, a level meter whose four
bars bounce while it plays (flat paused or muted; still with reduced
motion), previous and next only when the site handles them, play/pause
(the two glyphs cross-fade with a turn) and a speaker. Picture in picture
and × sit in a small pill over the card's top right corner while the
pointer is on it. The card comes in from below with a little spring.
While the pointer is on the card, a volume slider slides open under it:
the tab's own volume, which scales every `<video>` and `<audio>` of the
tab (frames of other sites included) on top of the page's own volume, so
the site's control keeps its level. It's Chromium's ducking multiplier,
times the tab's (`MediaSession::SetUserVolumeMultiplier()`, a patch), and
lasts as long as the tab. Web Audio doesn't go through it, so once the
page plays sound with an `AudioContext` the slider hides until the page
changes (`WebContentsObserver::AudioContextPlaybackStarted`); it also hides
while muted. The speaker mutes, as before.

- `NowPlayingTracker` (`browser/ui/webui/sidebar/`), one per sidebar page,
  finds media sessions through the audio focus manager (every session that
  ever requests focus, so a tab is watched only once it plays) and follows
  each with a `MediaSessionObserver` (state, title, actions), a
  `WebContentsObserver` (muting, title, Web Audio) and its tab's
  visibility and insert/detach callbacks, until its contents go. Not until its focus
  request is released: pausing from the widget abandons focus, and the
  paused widget must stay. Updates are coalesced in a posted task.
- A session shows in a window if it's the profile's, controllable, not
  inactive, not in picture-in-picture, and its tab is in the window but not
  visible (`TabInterface::IsVisible()`, so a split's shown pane counts as
  shown), or parked (another space's tab, or one a profile swap left). Parked
  tabs show in every window of the profile.
- A session must stay eligible for `kShowDelay` (800 ms) before its widget
  shows, so leaving a tab whose video goes to auto picture-in-picture
  doesn't flash one. Widgets keep the order they first showed in.
- `Page.SetNowPlaying()` sends the widgets after the tree and on changes;
  `PageHandler.ActOnNowPlaying(id, action)` runs a button: play/pause,
  previous/next track and picture-in-picture through
  `content::MediaSession`; mute through `SetTabAudioMuted()` as the
  speakers do; the icon and the title show the tab (`RevealParkedTab()` for a
  parked one). Previous and next show only when the site handles them;
  the picture-in-picture button shows only when the session offers it.
- Muting a tab takes its players out of its media session (Chromium's
  rule), which goes inactive. Its widget stays, as the session last was,
  with the crossed-out speaker: only the speaker works then (play/pause,
  previous, next and picture-in-picture are dimmed, `can_play_pause`), and
  unmuting brings the players back.
- × pauses the media and hides its widget until it plays again.
- Settings › Design › Sidebar › **Mini players** (`compass.sidebar.mini_players`,
  `prefs::kMiniPlayers`, on by default) turns them off: the tracker then
  finds no session eligible, and the media plays on. The speaker on a tab's
  row still shows and mutes it.
- While it's on, two more (Discord #ideas), sent with
  `Page.SetMiniPlayersLook()`:
  - **Compact mini players** (`compass.sidebar.compact_mini_players`, off):
    one line each, as tall as a tab: the icon, the title and the buttons, no
    site and no meter. The volume still slides open under it.
  - **Mini players position** (`compass.sidebar.mini_players_on_top`, off:
    bottom): over the favorites instead of above the spaces.
- The page side is `compass-now-playing` (`now_playing.ts`).
- Tests: `NowPlayingBrowserTest.*`.

## Update ready

Once an update is downloaded and waits for a relaunch, a card above the
now playing widgets says so, drawn like them: an accent badge, "Update
ready", and a Relaunch button (docs/design/updates.md).

- `UpdateNotice` (`browser/ui/webui/sidebar/`), one per sidebar page,
  observes upstream's `BuildState`, which both updaters feed the moment an
  update is staged (Sparkle's ready-to-install on macOS, the installed
  version monitor seeing `pv` on Windows). So the card comes at once, not
  at the upgrade detector's first notification stage like the app menu's
  item. Only `kNormalUpdate`: an enterprise rollback isn't offered.
- It shows while the Local State pref `compass.update_sidebar_notice` (on
  by default) is on: the About pane's "Show updates in the sidebar" switch.
- × hides it in every window until a newer version is staged (the
  dismissed version is process-wide; a relaunch forgets it).
- Relaunch is `chrome::AttemptRestart()`, as the About pane's: on macOS
  Sparkle installs first, on Windows the relaunch swaps in
  `new_compass.exe`.
- `Page.SetUpdateReady()` after the tree and on changes;
  `PageHandler.ActOnUpdateNotice()` for the buttons, ignored unless the
  card shows. The page side is `compass-update-notice`
  (`update_notice.ts`).
- Tests: `UpdateNoticeBrowserTest.*`.
- After the relaunch, the "Compass updated" card takes over, under it:
  docs/design/whats-new.md.

## Folding Pinned away

Goal (Discord #ideas, "Features to make Compass more efficient", after Cra):
Pinned without its header and hint, which take room and say what the
sidebar already shows, and folded out of the way when it's long.

- **No header, no hint.** `#pinned` starts right under the space's name
  (its accessible name is still "Pinned"). Empty, or folded with nothing to
  show, it takes no room (`[bare]`) until a drag. The divider stays. What
  the header's buttons did is in the + menu.
- **Folding.** A click on the space's name folds Pinned away, another brings
  it back. A double click on the name still edits the space: the click
  waits 250 ms (`FOLD_CLICK_DELAY_MS`) and the double click cancels it.
  Enter or Space on the focused name fold at once. Only a space with
  something in Pinned, or folded already, folds: then the name is a button
  (`aria-expanded`), its tooltip says what a click does, and a chevron after
  it shows on hover, and always while folded. The swipe preview draws the
  same.
- **What stays.** Folded, Pinned shows the window's tab if it's pinned, at
  any depth (a pane's split, the tab alone from a folder:
  `getShownPinned()` in `node.ts`), so the tab in view never vanishes.
  Rows glide out and in (the page's FLIP).
- **What unfolds it.** A drop into Pinned, and the + menu's New Folder and
  New Live Folder, so what was added shows. New Easel needn't: its tab is
  pinned and shown.
- **Model.** `SpaceModel::pinned_collapsed()`, set with
  `SetPinnedCollapsed()` (the page's `SetPinnedCollapsed()`), per space,
  the same in every window showing it (`Page.PinnedCollapsedChanged()`,
  `Tree.pinned_collapsed`). Saved in the space's entry
  (`"pinned_collapsed": true`), on this device only: it isn't a space change
  (`OnPinnedCollapsedChanged()`, not `OnSpaceChanged()`), so sync and shared
  rooms don't see it.
- **Not yet:** Android and iOS.
- **Tests:** `CompassSidebarBrowserTest.FoldsPinnedAndPlusMenu` (no header
  or hint, folding by a click, the window's tab shown folded, a double click
  not folding, New Folder unfolding), `SidebarPageHandlerTest.NewMenu`,
  `SidebarSerializerTest.RoundTripsAFoldedPinned`.

## The + menu

The + under the spaces opened a new space. It opens a menu now (Discord
#ideas, after Cra's): New Space, then New Folder, New Divider ("Dividers"),
New Live Folder… (and
Describe a Live Folder to the AI… with plugins on) and New Easel, what
Pinned's header had, each at the end of Pinned. Native, as the entries'
menus (`ShowNewMenu()`, `SidebarPageHandler::CreateNewMenu()`), with icons.
New Live Folder's editor points at the +. Incognito, or a viewer's shared
space, has only New Space (Today's header keeps its own New Folder).

## Folder collapse state

Whether a folder is collapsed is part of the model, as in Arc: a
`SidebarNode::collapsed()` flag on folders, set with
`SpaceModel::SetCollapsed()`, which notifies `OnNodeChanged()`. So it is
the same in every window of the profile, and the store saves it with
Pinned (`"collapsed": true` on a folder; absent means expanded, so older
files load as before). A folder keeps it when it moves to another space,
and a swipe's preview of another space shows that space's folders as
they are.

The page reads `Node.collapsed` (sent in the tree and in `NodeChanged`).
Clicking a folder, or ← and → on it, flips the flag on the page's own node
at once, so the motion starts on that frame, then calls
`SetFolderCollapsed()`. The echo changes nothing there; other windows
animate the change when their `NodeChanged` arrives.

Per-window collapse state, which the slice c plan suggested, was dropped:
windows of a profile show the same tree, and one state per folder is what
Arc does.

**Tests:** model (`FoldersCollapse`), serializer round trip
(`RoundTripsFolderCollapseState`), handler (`CollapsesFolders`) and the
browser test `FolderCollapseIsShared` (clicking collapses it in the model;
a second window shows it collapsed; expanding in the model expands both
pages).

## Folders in Today

Today has folders too, as Arc does: "+" in Today's header adds one at the
top (where new entries go), and folders nest, drag, collapse, rename and
move between spaces as Pinned's do. `SpaceModel::CanContain()` lets a
folder go in either root; a folder's menu also has Pin or Unpin, which
moves it with its tabs.

- Tabs in a Today folder stay live and Today's: closing one removes its
  entry, as anywhere in Today. Deleting a Today folder closes its tabs.
- The strip follows the tree's order (`CollectLiveTabs()` walks folders);
  a tab moved in the strip that sits in a folder keeps its place, as a
  split's panes do.
- Auto-archive goes by entry, tab or split, inside folders too; folders
  aren't archived (`ArchiveIdleEntries()`).
- "Clear" in Today's header (shown while the pointer is on it, as Arc's)
  closes every Today tab, in folders and splits too, each as its close
  button would (`ClearToday()`; beforeunload can keep one), and removes the
  folders left without a tab. Pinned stays.
- "Tidy", before Clear in Today's header and shown the same way, asks
  Claude to group Today's loose entries into named folders
  (docs/design/ai-sidebar.md, "Tidy Today"): only while its own switch,
  "Tidy Today", is on and Claude is set up, never in incognito
  (`Page.TidyChanged()`); disabled with fewer than 5 loose entries (tabs
  and splits at Today's top), and pulsing as "Tidying…" while Claude
  answers. The result is a toast at the bottom of the sidebar, "Tidied
  into N folders" with Undo (`Page.ShowToast()`, `UndoTidy()`), or why it
  didn't work. The command bar has "Tidy Today" too.
- A Today folder closes when its last entry leaves: closed, archived,
  moved out or pinned, and so on up its emptied parents. A new folder,
  empty, stays until something has been in it. Sync's apply is exempt
  (`SpaceModel::KeepEmptyFolders`; iOS: `applyingRemote`): another
  device's changes can empty a folder for a moment, and its own deletion
  comes along. Pinned folders stay, emptied or not.
- The store saves Today folders like Pinned's, empty ones too; older
  builds skip them.

**Tests:** `FoldersNestInPinnedAndToday`, `EmptiedTodayFoldersClose`,
`ArchivesEntriesInFoldersOneByOne`,
`RoundTripsTodayFolders`, `SidebarPageHandlerTest.FoldersInToday` and the
browser test `FoldersInToday`.

## Tab groups

Compass has folders, not tab groups. A group made upstream (an extension's
`chrome.tabs.group()`, a page's or menu's "Add to group", session restore
of an older profile) becomes a Today folder, and the group ends:
`TabStripBridge::ConvertGroups()`, half a second after the change (so an
extension can name the group first), makes a folder where the group's
first Today entry was, named after the group ("Group" if it has no name),
collapsed if the group was, moves the group's Today entries into it in
strip order (a split whole), and takes the tabs out of the group
(`RemoveFromGroup()`). Pinned entries in a group only leave the group.

Keeping groups alive next to folders would fight the strip's order:
upstream puts a tab moved into a group's range into the group. So
extensions see the group end; its color isn't kept (folders have none).

**Tests:** `TabStripBridgeTest.TabGroupsBecomeFolders`.

## Split tabs

A split entry (`SidebarNode::Type::kSplit`, two to four panes, saved since
slice c) is upstream's split view when it's open: the window shows its panes
side by side. The bridge keeps the two in step (`TabStripBridge`):

- Model to strip: after every strip sync, the upstream splits that aren't
  a model split end (`RemoveUnmirroredSplits()`), the strip follows the
  tree with each split moved whole (`MoveSplitTo()`, panes in the model's
  order), and each model split whose panes are all live here becomes an
  upstream split (`CreateMirroredSplits()`, `AddToNewSplit()`). Upstream
  reverses a whole split for any move inside it, so a split of more than
  two tabs in another order than the model's ends and is made again in the
  model's.
- Strip to model: a split made upstream (the split view button, "Open
  link in split view", an extension) splits the two entries in the model,
  where the first one was; a pane replaced upstream changes the model's
  split. A split ended upstream with all its tabs still in the window
  separates the entries; one that ended because a tab closed doesn't, so
  a pinned split stays a split while unloaded, and a split of three or four
  keeps the others, which split again. A tab moved out of its split in the
  strip leaves it in the model too.
- Opening a pane (clicking it, or the split's active pane coming back)
  opens the other panes in the background, so the split shows at once
  (`OpenNode()`).

**Up to four panes** (`kMaxSplitPanes`). Upstream's split view has two;
patches extend it (patches/README.md): `TabStripModel::AddToNewSplit()`
takes up to four tabs, and `MultiContentsView` has four contents
containers and three resize areas (`kMaxPanes`). A split shows its
panes as its layout says (see "Split layouts" below). A click (focus) in
any pane makes it the active tab. Two panes work as upstream's.

The context menu has "Open in Split View" on an entry that can go next to
the window's active entry (it splits them and shows the split), and
"Separate Tabs" on a split or a pane (`SpaceModel::Unsplit()`).

Dragging a tab entry onto the middle half of another tab entry's row (not
favorites) splits them: dropped on the row's left half, the dragged tab
goes on the left, on the right half on the right (mirrored right to left).
The row shows that half highlighted. The top and bottom quarters still
drop before and after. The page calls `SplitNode(id, target_id, first)`,
which splits and shows the split. Dropped on a pane of a split with room
(fewer than four), the tab joins that split next to the pane, on the
half it's dropped on (`target_id` is the pane); "Open in Split View" adds
to the active entry's split the same way, at its end.

A split's row holds its panes side by side, so four panes share the
sidebar's width (favicons, and as much of each title as fits).

Not yet: dragging a sidebar entry onto the page itself.

### Split layouts

Issue #33. A split's entry keeps its layout and its panes' sizes, saved
and synced, so every device lays it out alike (`SidebarNode::split_layout()`,
`split_shares()`; the rules in `split_layout.h`, `SplitLayout.swift` on
iOS):

- **Layouts:** side by side (a row, the default), stacked (a column), or
  a grid of two rows for three or four panes: two above two, or two above
  one that spans the split. A grid down to two panes shows side by side
  (`GetSplitLayout()`), and is a grid again when a third pane joins.
- **Sizes** are percentages of the split, by place, not by pane, so
  reordering keeps them: one per pane in a row or a column, adding up to
  100; a grid's first column's width and first row's height. None means
  equal sizes; sizes that don't fit the panes (a pane joined or left) are
  ignored, not dropped (`GetSplitFractions()`). Each is at least 10%.
  Picking a layout makes them equal.
- **Sync:** `CompassNode.split_layout` (18; not set for side by side) and
  `split_shares` (19). A client that doesn't know a layout shows side by
  side and keeps the field while it doesn't change the layout.

On the desktop, `MultiContentsView` draws every split as its entry says
(`compass::SplitPanesSource`; `GetSplitLayout()` reads the entry), and a
resize of more than two panes, or of a grid, goes to the entry when it
ends. Upstream's split knows a row or a column and the ratio of two panes:
`TabStripBridge` gives it the entry's when the split is made
(`VisualDataFor()`, a grid is a row to it) and the ratio whenever the
entry changes, and takes back upstream's ratio (a resize of two panes,
once it ends or pauses: upstream doesn't say when a resize ends on the
ratio it already had) and layout (its orientation toggle, a link dragged
to the bottom of the page). It doesn't change upstream's layout of a
split already made: `UpdateSplitLayout()` has the browser view name the
split's tabs in the tab strip the sidebar hides, which `CHECK`s. A split
rebuilt after a reorder keeps its layout and sizes.

The sidebar's context menu on a split or a pane has **Layout** (Side by
Side, Stacked, and Grid for three or four panes), and Claude's
`split_tabs` takes a `layout`.

**Rearranging panes:**

- In the sidebar, a split picked up by one of its panes and dropped on
  another pane of its own row moves that pane before or after it (the
  half it's dropped on); dropped anywhere else, the split moves whole.
  With Alt (Option) the pane is picked up alone, and dropped elsewhere it
  leaves the split.
- On the page, a pane drags by its mini toolbar (`compass::PaneDrag`; the
  active pane keeps its favicon there to drag it by). Over another pane a
  highlight shows where it goes: in a row or a column the half it's over,
  before or after that pane; in a grid that pane, the two swapping. The
  entry changes, and the window follows.

iOS and Android tablets lay splits out the same way: see ios.md and
android.md, "Splits".

**Tests:** `UnsplitPutsThePanesInItsPlace`, `SplitRespectsPaneLimit`,
`RemovingAPaneOfThreeKeepsTheSplit`, the bridge's
`ModelSplitsSplitTheWindow`, `ModelSplitsOfFourSplitTheWindow`,
`UpstreamSplitsSplitTheModel`,
`StripMovesOutOfASplitSeparateIt`, `ClosingAPinnedPaneKeepsItsSplit`,
`SplitLayoutsFollowTheModel`, `SplitLayoutsOutliveARebuild`,
`UpstreamStackedSplitsStackTheModel`, `SplitLayoutTest.*`,
`RoundTripsSplitLayouts`, `SplitLayoutsRoundTrip`, the handler's
`SplitsAndSeparatesFromTheMenu` and `DroppingATabOnAnotherSplitsThem` (a
third pane too), and the browser tests `SplitsShowSideBySide`,
`DropOnATabSplitsThem`, `SplitsOfFourShowSideBySide`,
`SplitsShowStackedAndAsGrid`, `DraggingAPaneMovesIt` and
`DroppingAPaneOnItsSplitMovesIt`.

## Link folders

Links opened in the background from a page in the sidebar (Cmd+click,
middle click, "Open Link in New Tab") stay with that page:

- The opener in Today, anywhere (loose, in a folder, or under another tab):
  the link goes under it, as tree-style tabs do (see "Tree-style tabs"
  below).
- The opener pinned or a favorite: it stays put; its links gather in a
  folder at the top of Today, named after it, which later links reuse
  while it's there (`TabStripBridge::link_folders_`, per window, not
  saved).
- Among the opener's links, a link goes after the one the opener opened
  before (the tab before it in the strip, which upstream already puts after
  the opener's other links), else right after the opener.

Android adds a link's entry itself, with `LinkFolders`
(`browser/sidebar/link_folders.h`; android.md, "Link folders (P11)"), and
iOS with the same in Swift. Both put a Today opener's links in the tab
tree it heads, as the desktop does (see "Tree-style tabs").

`TabStripBridge::GetLinkFolderPlace()` decides, when the strip inserts the
tab: not active, a `PAGE_TRANSITION_LINK` navigation, and an opener with a
node (upstream sets the opener for links). Foreground links (target=_blank,
Cmd+Shift+click), typed URLs, the command bar and restored tabs open as
before. The strip then follows the tree. There's no setting to turn it off
yet.

**Names from Claude** (docs/design/ai-sidebar.md, A2): a folder records where
its name came from, `SidebarNode::NameSource`: `kOpener` for a link folder
(`SpaceModel::MarkLinkFolder()`, which also marks it as made on this device,
`link_folder_here()`, not saved), `kClaude` for Claude's, `kUser` for every
other folder and any rename by hand (the page's `RenameFolder()`, Claude's
`rename_tab` tool). It's saved (`"name_source"`, and Claude's previous name
as `"name_before_claude"`) and synced (`CompassNode.name_source`). With
"Name Link Folders" on, `LinkFolderNamer` (`browser/ui/claude/`)
names link folders this device made, in Today, whose name isn't the user's,
at 3, 6 and 12 entries, 5 s after their last change. The folder's menu has
**Undo Name** while its name is Claude's (and the one before is known), and
**Suggest a Name** otherwise, with that switch on. The page shows Claude's
new names with a sparkle on the folder's icon (`Page.FolderNamed()`). On
the desktop, a Today page's links make a tab tree, whose name doesn't show
and which Claude doesn't name, so there it names only the folders of pinned
entries' and favorites' links.

**Tests:** `TabStripBridgeTest.LinksGoUnderTheirOpenerInATabTree`,
`LinksFromPinnedEntriesGatherAtTheTopOfToday`,
`ForegroundAndTypedTabsDontMakeFolders`; `LinkFoldersTest` (Android's).

## Opening on hover

A collapsed sidebar opens while the pointer is on its strip (upstream's
expand on hover). Upstream waits for the pointer to slow down: at least
50 ms on the strip, 200 ms when it rests at the strip's inner edge, and a
horizontal speed under 0.25 DIP/ms. Settings › Design › Sidebar › "Open
the sidebar on hover" (#41, `compass.sidebar.hover_reveal`,
`SidebarHoverReveal`): Default keeps those; Fast waits 20 ms (40 ms at the
edge) with a 0.6 DIP/ms check, so passing over the strip still doesn't
open it; Instant opens it as soon as the pointer is on the strip.
`GetSidebarHoverTimings()` (`compass_sidebar_view.h`) gives the numbers to
the patched `VerticalTabStripRegionView`. Closing is unchanged.

## Tree-style tabs

On the desktop, a page's background links go under it, and links from those
under them, as deep as they go:

```
Today
▾ Hacker News
    Article A
  ▾ Article B
      Link from B
    Article C
```

**Model.** A tab with tabs under it is a *tab tree*: a Today folder with
`SidebarNode::tab_tree()` set, whose first entry (a tab or a split) is its
*head* and the rest its children. No new node type, so the strip order,
archiving, Clear, moving between spaces, sync and older clients work on it
as on any folder; a client that doesn't know the flag shows a folder named
after the head's page (`AddTabTree()` names it so, `NameSource::kOpener`).
`SpaceModel` keeps a tree headed (`NormalizeTabTree()`, after every move,
add and removal):

- The head is archived, pinned or moved out (or removed by another
  device, or from the model): the next entry heads the tree. If that's a tab tree itself, its entries take its place, its
  head first, so the tree stays one level deeper only where it was.
- Left with only its head, the tree is replaced by it, in its place.
- A plain folder that goes in first, or a move out of Today (Pin, a drag
  into Pinned, a shared folder), makes the tree a plain folder, nested
  trees too.
- Not while a `KeepEmptyFolders` is alive (sync's apply): another device's
  changes come in any order, and its own result comes along.

**Placing a link.** `GetLinkFolderPlace()`: an opener in Today that heads a
tree gets the link in that tree; one that doesn't gets a new tree in its
place (`AddTabTree()`), wherever it is, under another tab included. The
tree expands so the new tab shows. Links from pinned entries and favorites
still gather in a folder at the top of Today.

**Flat list** (#45). Settings › Tabs & Links › Tabs › "Tabs opened from a
page" (`compass.tabs.from_page`, `TabsFromPage`): Tab tree (the default)
or Flat list, where a Today page's links go beside it, after its earlier
links, at its level, and make no tree, as in Chrome and Arc. Trees already
there stay. Links from pinned entries and favorites gather in their folder
either way. Desktop only. Test:
`TabStripBridgeTest.FlatListPutsLinksBesideTheirOpener`.

**Flatten Tabs** (#45). A tree's head's context menu (its own group, after
the tab's items) moves every tab of the tree, at every depth, to the
tree's level in its place, depth first, each head before the tabs under
it, and the tree goes (`SpaceModel::FlattenTabTree()`, under
`KeepEmptyFolders` so the tree isn't reshaped as it empties). Test:
`SpaceModelTest.FlattenTabTree`.

**Closing.** Closing a head (its ×, Cmd+W, a middle click) closes the tabs
under it too, in every window (`TabStripBridge::CloseTabTree()`): the
tree is removed as one Cmd+Z step, which brings it back whole. A head's
close that's part of a bigger one (Clear, its folder deleted) leaves the
tree to that one. Closing a tab under a head closes only that tab, and the
tabs under it.

**Saved and synced.** `"tab_tree": true` in the store (loaded only for a
Today folder that has a head once its entries are in: a head that wasn't
saved, a new tab page, leaves the next entry heading it);
`CompassNode.tab_tree` (17) in sync. Collapsed is the folder's `collapsed`.

**The page.** `Node.tab_tree` tells the page; it draws a tree that has a head
(`isTabTree()`, node.ts) as its head's row, with a disclosure before the
favicon (shown on hover, and always while collapsed; the row has
`aria-expanded`), and the rest indented under it, as a folder's children.
There's no folder row. The head's row carries `data-drag-id`, the tree's:
dragging a head drags its tree. Dropping on a head's top half goes before
the tree; on its bottom half, first under the head (after the tree when
it's collapsed); its middle still splits. Right and Left on a head expand
and collapse it, Left on a tab under it goes to the head.

**iOS and Android.** Both draw trees the same way: the head's row with a
chevron before it, the rest indented under it, no folder row; dragging a
head drags its tree, and a drop on a head goes first under it. Their links
make trees (`LinkFolders`). Closing a head closes the tabs under it as one
undo step. On Android (the shared `SpaceModel`) the tree goes to the
archive, and undo brings it back with its nesting
(`SpacesAndroid::CloseTabTreeOf()`, `UndoClosedTree()`), its tabs
closing as one undoable step; Archive there is close, so it takes the tree too.
iOS ports the model rules to `SpaceStore` (saved as `"tabTree"`, synced as
field 17); Close, ⌘W and swiping a card away remove the tree as one undo
step, while Archive on a head archives only it, and the next entry heads
the tree. Neither keeps a restored tree's collapsed state.

Not yet: dragging a tab onto another to put it under it, Tidy Today taking
trees as loose entries, and iOS's Clear Today archiving folders and trees.

**Tests:** `SpaceModelTest.TabTreesKeepAHead`, `TabTreesAreTodays`;
`SidebarSerializerTest.RoundTripsTabTrees`;
`TabStripBridgeTest.LinksGoUnderTheirOpenerInATabTree`,
`ClosingATabClosesTheTabsUnderIt`, `UndoBringsBackAClosedTabTreeWhole`;
`LinkFoldersTest`; Android's `SidebarStateTest.readsTabTrees`,
`dropsAroundATabTreesHead`; iOS's `TabTreeTests`, `TabTreeSyncTests`,
`LinkFolderTests`.

## Renaming tabs

As in Arc, a tab entry (pinned, Today or a split's pane) can be given a
name: double-click its row, press F2 on it, or choose Rename in its context
menu (not on favorites, whose tiles show no name). The name shows as an
input, selected; Enter or leaving it keeps it, Escape drops it. An empty
name, or the page's own title, removes the name.

The name is `SidebarNode::custom_title()`, next to `title()`, the page's
title, which the bridge keeps updating underneath. `display_title()` is
the name if there is one. `SpaceModel::SetCustomTitle()` notifies
`OnNodeChanged()`, so every window shows it, and the store saves it as
`"custom_title"` on the tab (also on panes). The page gets
`Node.customTitle` in the tree and in `NodeChanged`, and calls
`RenameTab(id, title)`. The command bar shows the name and matches both
it and the page title. Hover cards show the page's own title.

**Short titles** (docs/design/ai-sidebar.md, A4): with "Shorter Tab Titles"
on, a long title (over 40 characters, or with a site suffix) of a Today or
Pinned tab without a name gets Claude's short one,
`SidebarNode::short_title()`, which the row shows instead of the title (a
name still wins). It's display only: not saved, not synced, dropped when the
title changes, and the row's tooltip, Rename, the hover card, the window
title and the command bar keep the page's title.

Not kept: an archived entry comes back with its page title only, and a
duplicated entry has no name.

**Tests:** `RoundTripsCustomTitles`, `SidebarPageHandlerTest.RenamesTabs`,
the menu tests, and the browser test `DoubleClickRenamesATab`.

## Motion

Entries move instead of jumping. Before the page applies a diff
(`NodeAdded`, `NodeMoved`, `NodeRemoved`) or collapses a folder, it measures
every tile and row (by node ID) and the sections' other parts (section
headers, the divider, hints and New Tab, by `data-flip`):
`prepareFlip_()`. On the next frame, after Lit and the
`<compass-sidebar-node>`s have rendered, `playFlip_()` measures again and
plays FLIP animations (Web Animations, 220 ms):

- Moved: a translate from the old position. Pinning or unpinning (context
  menu, drag) is a `NodeMoved` across sections, so the row glides from Today
  up into Pinned while the rows between make room. Lit's `repeat` makes a new
  element for a node that changes parent; the key is the node ID, so it
  doesn't matter.
- A row that becomes a tile or the other way (Add to Favorites): it grows
  out of the old position's center, fading in.
- New: fades in from 4 px above.
- Gone: a copy fades out where it was. Copies live in `#ghosts`, a host with
  its own shadow root (the app's style sheets adopted), so the app's queries
  and the browser tests' don't see their rows.

Diffs within one frame animate together. A change mid-animation starts from
where the entry got to (the first measurement includes transforms). Nothing
animates while spaces slide (spaces.md, "Swiping") or with
`prefers-reduced-motion`, which also turns off the CSS transitions (row
hover and active backgrounds, a slight press scale, the archive popping
in).

## Incognito

Goal: an incognito window has no Pinned. Pinned is what stays across
sessions, and incognito keeps nothing past its windows, so the section would
only be a second, pointless Today.

**The model enforces it.** An off-the-record profile's `SpaceService` calls
`SpaceList::RemovePinnedSections()`, which takes Pinned away from its spaces
(`SpaceModel::RemovePinnedSection()`) and from those added later.
`SpaceModel::has_pinned()` is then false, and `CanContain()` refuses every
node under `pinned_root()`, so `CanMove()`, `CanMoveToSpace()` and
`CanAddLiveFolder()` refuse too, and `pinned_root()` stays empty. Entries
already there when it's taken away move to the top of Today in their order,
none dropped; live folders become plain folders first, since only Pinned
holds those, and nothing keeps a pinned URL. Nothing fills an incognito
space's Pinned today (no store, no sync, no import), so that's a safety net.

**Nowhere to pin.**

- The page: `Tree.has_pinned` is false, so the Pinned section, its drop
  target and divider are left out, the space's name doesn't fold it, the +
  menu has only New Space, and
  Today starts at the top. The swipe preview does the same. Drops on Pinned
  are refused (`canDrop_()`), as `MoveNode()`, `OpenLink()` and `AddFolder()`
  are in the handler.
- Context menus: no Pin or Unpin, on a tab, a split or a Today folder.
- The command bar: no "Pin tab" (`IsCommandAvailable()`).
- Claude's tools, should they run on an incognito window: `move_tab` to
  pinned and `create_folder` in pinned are errors that say incognito has no
  Pinned; `create_folder` without `in` makes the folder in Today, and
  `list_tabs` lists no Pinned. (The command bar has no Ask Claude off the
  record.)
- Undo closing puts an entry whose place is gone in Today.

There's no keyboard shortcut or link menu item that pins on the desktop, and
upstream's own pinned-tab flag (its Pin Tab command) isn't Compass's Pinned.

**Favorites stay.** An incognito profile has its own `SpaceList`, so its
Favorites are a model of their own, separate from the normal profile's: they
start empty, are kept in memory only (no store) and go with the profile.
They're not part of any space's Pinned, so they're left as they are: Add to
Favorites, dragging to the tiles and the command bar's command work in
incognito as elsewhere.

**More than one window (#52).** Every incognito window is of the same
off-the-record profile, whose `SpaceList` starts with one space, and a new
window shows the list's active space: a second incognito window showed the
first one's, its tabs mirrored in both. A setting, Tabs & Links › Tabs ›
"New Incognito window" (`compass.incognito.windows`,
`prefs::IncognitoWindows`), chooses instead:

- **Use the open window** (the default): New Incognito Window (⌘⇧N, the
  File menu) with one of the profile's incognito windows open brings that
  window forward with a new tab (`FocusOpenIncognitoWindow()`,
  `command_bar.cc`, ahead of upstream's command).
- **Open a separate window:** each incognito window shows a space no other
  window has or shows (`PickWindowSpace()`, `window_features.cc`): the
  active one if it's free, else another free one, else a new one. It's that
  window's own (`SpaceService::SetWindowOwner()`, set before the space is
  added): other windows don't list it in their spaces or switch to it
  (`GetSwitchableSpaces()`, `SidebarPageHandler::SendSpaces()`). Once the
  window is gone, its space goes too, with its tabs, unless it's the list's
  last (`WindowFeatures::RemoveOwnSpaces()`).

Tests: `CompassSidebarBrowserTest.NewIncognitoWindowUsesTheOpenOne` and
`CompassSidebarBrowserTest.SeparateIncognitoWindowsHaveTheirOwnTabs`.

**Tests:** `SpaceModelTest.WithoutPinnedEntriesMoveToToday` and
`WithoutPinnedNothingGoesThere`, `SpaceListTest.RemovesPinnedSections`,
`SidebarPageHandlerTest.NothingPinsWithoutPinned`,
`CommandBarPageHandlerTest.NoPinInIncognito`, and the browser tests
`CompassSidebarBrowserTest.IncognitoHasNoPinned` (no section, the model
refuses, separate favorites) and
`ClaudeToolsBrowserTest.NothingPinsInIncognito`.

## Risks

- **Initial WebUI is experimental upstream** (`webui_toolbar` is an
  experiment). If it changes, the sidebar can fall back to a plain preloaded
  `WebUIContentsWrapper`, as tab search uses. That's slower to first paint but
  stable.
- **Running the region without its native strip** relies on upstream's
  null checks for a region whose strip isn't built yet. New upstream code that
  assumes the strip (`CHECK(root_node_)`, `GetTabData()`-style calls) will
  crash at startup or on first use, so each rebase must run the browser tests.
