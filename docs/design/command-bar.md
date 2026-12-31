# Command bar and toolbar-free window

Status: slices 1 to 4 done (command bar, sidebar header, no toolbar,
Favorites). Builds on ARCHITECTURE.md §4 and §11 and on
[sidebar.md](sidebar.md). Based on Chromium 157.0.8103.51.

## Goal

Arc's window has no toolbar. The sidebar's top holds the traffic lights,
the sidebar toggle and back, forward and reload, with a URL pill under
them. Typing a URL or a search happens in the command bar, a box that floats
over the page: Cmd+T opens it to make a new entry, and Cmd+L (or a click on
the pill) opens it on the current page's URL.

## Slices

1. **Command bar**: the floating box with omnibox suggestions, sidebar
   entries, spaces and commands. Cmd+T, Cmd+L and the sidebar's New Tab
   row open it. The toolbar is still there.
2. **Sidebar header**: traffic lights, sidebar toggle, back, forward and
   reload in the region's top row; the URL pill (host of the active tab)
   under it, which opens the command bar on the current URL.
3. **No toolbar**: the window's toolbar is hidden. Site info and an
   extensions button go on the pill, pinned extension icons in a row under
   it, downloads in a popover at the top of the sidebar, and the app menu
   and profile in a ⋯ menu. Bubbles that anchored to the toolbar anchor to
   those.
4. **Favorites**: a grid of large icon tiles above the space name, shared
   by every space of the profile.

## Slice 1: command bar

### Hosting

The bar is `chrome://compass-command-bar`, a top-chrome WebUI shown with
upstream's `WebUIBubbleManager`, as tab search is. That gives us a page
kept alive between openings (open is instant after the first), a bubble
sized to the page, focus handling and Esc to close. Each window has one
`CommandBar` (`browser/ui/views/command_bar/`), owned by `WindowFeatures`'s
view side: it shows the bubble centered over the top of the content area,
with no arrow, and pushes the mode and the starting text to the page when
it opens.

Closing it doesn't rely on activation alone. Upstream's bubble closes when
it loses activation, but one that never got it (the empty page asked for
the bar while the window was still coming forward, so the window, not the
bubble, became key) stayed until it was clicked into and then away. While
the bubble shows, `CommandBar` watches the window: a mouse press anywhere
in it outside the bubble closes the bar (a window `EventMonitor`), and the
window becoming active with the bubble still inactive activates the bubble,
so Esc and typing reach it. Test: `CommandBarBrowserTest.PressOutsideCloses`.

The bubble is its own widget, so keys the page passes on go to its focus
manager, not the window's, and the window's space shortcuts (Ctrl+1 to 9,
`SpaceShortcuts`) never saw them. `CommandBar` registers its own
`SpaceShortcuts` with the bubble while it shows: a space shortcut switches
the window and closes the bar, as choosing a space in its results does.
Test: `CommandBarBrowserTest.SpaceShortcutSwitches`.

`WebUIContentsWrapperT` checks the controller's name against the
`WebUIName` histogram variants, so a one-line patch adds
`.CompassCommandBar` there.

### Opening it

`BrowserCommandController::ExecuteCommandWithDispositionAndContext()` gets
a hook (patch) that offers each command to `compass::HandleBrowserCommand()`
first. It sits there, not in `HandleCommandWithDisposition()`, because with
upstream's `UseActionsForBrowserCommands` the command runs as a browser
action and never reaches the latter. It takes:

| Command | Mode | Starting text |
|---|---|---|
| `IDC_NEW_TAB` (Cmd+T, File menu) | new entry | empty |
| `IDC_FOCUS_LOCATION` (Cmd+L) | current entry | the active tab's URL, selected |

Code that calls `chrome::NewTab()` directly (session restore, Cmd+N, a
space with nothing to show) gets the empty page, not a new tab page (see "No
new tab page" below). The sidebar's New Tab row opens the bar in new-entry
mode. Dismissing the bar does nothing: no empty tab is left behind.

### No new tab page

Compass has no new tab page; the command bar is how a page opens.

- **The empty page**, `chrome://compass-empty` (`window_sync/empty_tab.h`,
  `CompassEmptyUI`): the window's theme color, and a faint "Click anywhere
  to search or enter a URL". Whenever it comes into view (page visibility),
  and on a click, it asks for the window's command bar in new-entry mode.
- **chrome://newtab loads it.** `AddCompassURLHandler()` rewrites
  `chrome://newtab` to it, ahead of upstream's own NTP rewrite, so every path
  that opened a new tab page (Cmd+N, `chrome::NewTab()`, a space switched to
  with nothing to show, startup) opens the empty page. The tab keeps
  `chrome://newtab/` as its shown URL, as upstream's rewrite does, so
  upstream's "replace the NTP" logic still works.
- **No entry.** The bridge gives an empty tab no sidebar node. If it
  navigates somewhere (upstream opens some pages in place of an NTP), it
  gets its Today entry then. It closes as soon as the window shows another
  tab, so it lasts only while it's shown.
- **The last tab.** Closing a window's last tab doesn't close the window.
  `Browser::TabStripEmpty()` (patch) asks `compass::KeepWindowWithNoTabs()`;
  the bridge says yes when the strip's last removal closed a tab (not a move
  to another window, not a hand-off, not the empty tab itself), and opens an
  empty tab in a task. A window that's closing (`closing_all()`, unload
  controller busy, quitting), swapping or switching spaces closes as before.
  Closing the empty tab (Cmd+W again) closes the window.
- **Little windows** have no command bar: their empty page goes on to
  `chrome://new-tab-page`, upstream's NTP, for its search box, and Cmd+Option+N
  opens that directly.

With "New Tab opens a tab" on, New Tab opens a start page instead ("Start
page").

Tests: `CommandBarBrowserTest.NewTabPageIsTheEmptyPage`,
`ClosingTheLastTabKeepsTheWindow`, `ClosingTheEmptyTabClosesTheWindow`.

### Results

`CommandBarPageHandler` runs one query at a time and sends one sorted list
per change:

- **Omnibox suggestions** from an `AutocompleteController` with the default
  omnibox providers, as `chrome://omnibox` builds it. Results come in
  several passes; each one resends the list. The default match is first,
  and Enter takes it. Its inline autocompletion shows after the typed
  text, in the selection's colors, while the caret is at the end; it's
  drawn over the field, never put in it ("Input methods" below). Right or
  End takes it as typed text, Delete removes it, Backspace deletes the
  last typed character. Tab takes the completion as typed text, caret
  at its end, and queries again, so more words can follow; with no
  completion in the field, Tab fills it with the selected search
  suggestion. Tab never moves focus out of the field. Up and Down work as
  in the omnibox: the field shows the selected row's `Result.fill_text`
  (the match's `fill_into_edit`: a search's query, a page's URL; an
  entry's or another device's tab's URL; the typed text for spaces,
  commands and Claude's rows), caret at its end, without querying it.
  Back on the first row, the typed text and its completion return.
  Typing goes on from what the field shows; Tab takes it and queries it.
  A later pass keeps the row the arrows chose while it's still listed.
  The pointer selects rows without filling the field.
- **Entries**: favorites and tab nodes of the profile's spaces whose title
  or URL contains every word of the query, at most five: favorites first,
  then the window's space, then the others. Shown as "Switch to". Choosing
  one in another space switches the window there first; choosing a
  favorite opens or activates it in this window, as a click on its tile
  does.
- **Spaces**: whose name contains the query, with their icon
  ([spaces.md](spaces.md), "Space icons"). Choosing one switches to it.
- **Tabs on other devices** ([sync.md](sync.md)): open tabs of the sync chain's other devices (the SESSIONS type,
  `OpenTabsUIDelegate`), whose title, URL or device name contains every
  word, at most six, grouped by device (most recently active device
  first). Subtitle "On <device> · <URL>". Choosing one opens the URL as a
  new Today entry of the window's space, in either mode. Not in incognito
  or with an empty query; nothing when Open tabs doesn't sync.
- **Commands**: a fixed list (new space, pin or unpin the current entry,
  add it to or remove it from Favorites, route this site to a space, copy
  URL, reload, history, downloads, extensions, settings), matched by name. Each shows a symbol of
  its own: `kCommands[]` names it (`Result.command_symbol`, Material
  Symbols' names), and the page draws the Solar icon `command_icons.ts`
  maps it to (ui/solar_icons/webui.json, [icons.md](icons.md)), sized
  and colored as the other rows' icons, in light and dark: add (New
  space), cloud_off (on this device), keep and keep_off (Pin, Unpin), star
  and do_not_disturb_on (Add to and Remove from Favorites), alt_route
  (Route this site to space…, which opens compass://settings/links with a
  rule for the tab's domain being made: [link-routing.md](link-routing.md);
  only for a page with a domain, not in incognito), link (Copy URL), refresh, history, download, extension, settings, move_to_inbox
  (Import from Arc), keyboard (Keyboard shortcuts), cleaning_services
  (Tidy Today), menu_book (Reader Mode and Leave Reader Mode,
  [reader-mode.md](reader-mode.md), while the active tab is an article or
  in Reader), code (Development Mode for This Site and Leave Development
  Mode, [dev-mode.md](dev-mode.md), for a web page), chat_bubble (Claude's
  chat row) and auto_awesome (Ask
  Claude's answer row). A name the page doesn't know shows a chevron, as rows without an icon
  of their own show one (a space without a symbol the spaces icon, Ask
  Claude the AI sparkles, others a globe). Commands that need an
  entry are left out when there's none. Pin and unpin are left out for a
  favorite. "Add to Favorites" puts the entry at the end of the grid (a
  pane leaves its split); its tab stays. "Remove from Favorites" moves it to
  the top of the window's Today, as unpinning does.

- **Ask Claude** ([ai-sidebar.md](ai-sidebar.md), A5): with "Answer
  Questions in the Command Bar" on, a line that reads as a question leads
  with an "Ask Claude" row (`ResultKind::kAskClaude`). Tab or Enter on it
  asks, and Claude's short answer streams in under the field in place of
  the results; Enter then (or "Continue in Chat") opens the chat with the
  question and the answer, typing goes back to the results, Esc closes.
  "About this page" on the row adds the current tab's title and host.

Order: the Ask Claude row for a question, commands the query names,
the default omnibox match, entries, the other omnibox matches, tabs on
other devices, spaces, the other commands. A query names a command when
its words are the first words of the command's name, whole ("settings",
"new space", "chat" for Chat with Claude; not "sett"): Enter then runs it,
and the default match's completion isn't put in the field. With an empty query in new-entry mode the list is the
window's Today entries, most recent first, then the commands.

Look: a search row shows the field's magnifier (an SVG, the same size and
direction), not a glyph. Search and command rows have no label at their
end (Enter's meaning is plain from the row); entries say "Open" or "Switch
to tab", the Ask row "Ask" or "Answer". On macOS the bubble is translucent
like a translucent sidebar: the frame and the page are clear
(`WebContentsSetBackgroundColor`), and the page's background, at 45%, tints
an `NSVisualEffectView` in the sidebar's material behind the window
(`AddBubbleBackdrop()`, `window_frame_mac.mm`), masked to the bubble's
rounded rectangle inside its shadow. The page learns it from
`loadTimeData`'s `translucent`. Windows and Linux keep the opaque bubble:
DWM's backdrop covers a whole window, not a bubble's rounded part.

### Accepting

- An omnibox match navigates to `match.destination_url` with the match's
  transition (plus `FROM_ADDRESS_BAR`): in a new foreground tab (a new
  Today entry) in new-entry mode, in the active tab otherwise. The typed
  text and match go to the profile's `ShortcutsBackend`, so the shortcuts
  provider learns from it as it does for the omnibox; history learns from
  the navigation itself. An `OmniboxLog` goes to the
  `OmniboxEventGlobalTracker` (omnibox metrics, the extensions omnibox API)
  and the `AutocompleteActionPredictor`, as `OmniboxEditModel::OpenMatch()`
  sends it: the text, the selected line in the controller's result, the
  disposition, the page classification, the time since the first edit
  after opening and since the default match last changed (-1 ms, "unknown",
  when the user didn't edit), and the providers' logs. Search prefetch and
  prerender aren't used, so their part of the log is skipped. A stale ID
  (the page behind, see `Accept()`) has no result to log and reports
  nothing.
- Cmd+Enter on an omnibox match opens it as a new entry in either mode.
- An entry is activated (opened if unloaded) in this window.

The bubble closes after any accept, and when the window loses focus.

### Pointer

Hovering a row selects it, but only after the pointer has really moved
while the bar is open. Blink sends a `pointermove` without movement when
the rows change under a resting pointer (the bubble appearing under it, a
new pass of results), and that mustn't take the selection away from the
default suggestion. The page remembers the pointer's screen position from
the first event after opening; a move selects only from a different
position, and only with a nonzero `movementX` or `movementY`.

### Input methods

The field's value is always what was typed (or, after Up and Down, the
row's text): the inline completion is `#ghost`, a layer over the input
that repeats the typed text invisibly and shows the completion after it.
It was a selection in the field, as the omnibox shows it, which broke
Vietnamese typing (#16):

- **An IME composing** (Windows' Vietnamese Telex, any CJK IME): results
  arriving mid-composition rewrote the value under the composition, and
  the IME's next replacement landed in the wrong place ("goôoogle"). The
  omnibox doesn't touch the text while composing either; it shows the
  completion in a label instead (`OmniboxViewViews`,
  `SetImeInlineAutocompletion()`), as the layer does all the time.
- **A keyboard that edits by Backspace and retyping** (EVKey, UniKey):
  for "oo" to become "ô" it sends Backspace and "ô". With the completion
  selected, Backspace deleted the completion, not the "o": "go" + "ô".

Keys an IME is composing with (`isComposing`, key code 229) don't act on
the results. The layer hides while the caret isn't at the end
(`selectionchange`) and when the typed text overflows the field.

### Tests

`CommandBarPageHandlerTest` (unit): result order for empty and typed
queries, other spaces' entries, stable IDs within a query, accepting each
kind of result, including a stale ID, and the omnibox log of an accepted
suggestion. `CommandBarBrowserTest`: Cmd+T then a URL and Enter makes a
Today entry, Cmd+L starts from the page's URL and loads in place, opening
again starts over, Esc closes it without a new tab, a pointer event
without movement doesn't change the selection, and the inline completion
stays out of the field through a Backspace and retype and through an IME
composition (`CompletionStaysOutOfTheField`, `CompletionDuringComposition`). The Esc test hands the key
to the contents' delegate (the bubble's wrapper), which closes it before
the renderer sees it; `SimulateKeyPress()` never reached it with the test
window in the background.

### Known gaps

- The hook sits in
  `BrowserCommandController::ExecuteCommandWithDispositionAndContext()`,
  which menus and accelerators go through whether or not upstream runs
  commands as browser actions. Anything that invokes the
  New Tab action item directly (upstream's app menu redesign, if enabled)
  still opens a plain new tab.

### Bangs

`!yt cute cats` (or `cute cats !yt`) searches YouTube for "cute cats",
whatever the default search engine (Discord idea "Bangs as a feature", after
DuckDuckGo's and Helium's). A bang alone (`!gh`) opens the site's front
page.

- **Where**: `compass::BangProvider` (`components/omnibox/bang_provider.h`)
  is an autocomplete provider, so the command bar, the toolbar's address
  field and Android's all have it. It's built into
  `//components/omnibox/browser` (BUILD.gn patch) and created with the
  builtin provider, under its type (`autocomplete_controller.cc` patch): no
  new provider type, which would mean changing upstream's metrics enums.
- **The match**: the default one, at 1600 (above an exact keyword's 1500),
  a suggested URL (`kNavsuggest`) with the query as its contents and the
  site as its description, so the command bar shows "cute cats · Wikipedia"
  with the site's icon; a bang alone shows the front page's URL. Not a
  search type: those need a search engine's keyword, and the controller
  replaces their description with the engine's name.
- **Parsing** (`compass::bangs::ParseBang()`, `bangs.h`): the first word or
  the last starting with "!" and something after it, ASCII, case ignored.
  "wow! cats" and "! cats" aren't bangs.
- **The list**: about 100 of Compass's own (`kBangs`, `bangs.cc`: search
  engines, Wikipedia in five languages, YouTube, Reddit, GitHub, Stack
  Overflow, MDN, package registries, shops, maps, dictionaries). Written
  here rather than taken from DuckDuckGo's or Helium's lists, whose terms
  don't suit a BSD project. In the query or the fragment a space is "+",
  in the path "%20".
- **The user's own**: a trigger that isn't built in is looked up among the
  search engines and site search shortcuts (Settings › General › Manage
  search engines and site search): `!wiki tea` uses the shortcut "wiki".
- **Off**: Settings › General › Bangs (`compass.search.bangs`, on by
  default). Off, "!yt cats" is an ordinary search again.
- **Help**: the help center's Bangs page (`help/.../guide/bangs.md`) lists
  every one. `tools/website/help_bangs.py` writes it from `kBangs`; run it
  after changing the list (`tools/tests/test_help_bangs.py` fails while the
  page is behind).

Tests: `BangsTest.*` (the list is sorted, every bang makes an https URL,
parsing, escaping), `BangProviderTest.*` (the default match, a bang alone,
site search shortcuts, what isn't a bang).

### Searching a site

As Arc's Tab to search: type the start of a site's name ("yout"), and the
field's end says "Search YouTube [Tab]". Tab puts the site's chip before the
field, empties it ("Search YouTube" as its placeholder), and the bar glows in
the site's color for a moment; what's typed next searches the site, and
Enter goes there. Backspace in the empty field takes the chip away and puts
back what was typed before Tab. Desktop command bar only.

- **Which sites** (`compass::site_search::SiteSearchService`,
  `browser/site_search/`, per profile, its own off the record):
  - the bangs' sites (one per host, the shortest name: "Google", not
    "Google Maps"; `bangs::FillSearchURL()` fills their URLs);
  - the profile's search engines and site search shortcuts, whose keyword
    also gives the engine's suggestions (the scoped query runs in keyword
    mode). One Chromium added by itself from a page's search form counts
    only while the site is in history;
  - **sites searched before**: a results page in history ("…?q=cats",
    "#!/search?query=cats" in an app's fragment; `LearnSearch()`: a
    parameter named as search fields are, whose value reads as words, not a
    number or an id; tracking and paging parameters dropped) makes that
    page's URL, with "{q}" for the query, the site's search. Named by its
    domain ("app.plex.tv" is "Plex"). Not off the record.
- **Nothing is stored.** The service reads every URL in history once
  (a `HistoryDBTask`), follows new visits, and reads it again a second after
  any deletion: a site whose results pages are gone from history is
  forgotten with them, and deleting all history forgets them all.
- **Which site a name offers**: one word, the start of the site's name,
  host or domain. Among several: the first the omnibox's results lead to,
  else the most visited, else the shortest name. Not for a question (Tab
  asks there).
- **In the site**: the search itself first, then the engine's suggestions,
  then what was searched there before (from history; with nothing typed,
  only those). A stale or empty Enter searches the typed text, or opens the
  site's front page.
- **Its color**: the site's icon's (`CalculateKMeanColorOfPNG()` of its
  favicon), if bright and saturated enough; else the window's accent. The
  chip, the glow and the selected row take it (`--site-color`, black or
  white text by luminance). No glow with reduced motion.
- **Tab** now: the Ask row asks; else an offered site is taken; else the
  completion, as before.
- **Off**: Settings › General › "Search sites with Tab"
  (`compass.search.site_scopes`, on by default).
- **Mojo**: `Query(text, prevent_inline_autocomplete, site_id)`;
  `SetResults(text, site_id, results, inline_autocompletion, site)`, `site`
  being the one searched or, if none, the one Tab would take.

Not yet: the toolbar's address field and Android's (upstream's keyword mode
covers search engines there); removing one learned site other than by
deleting its pages from history.

Tests: `SiteSearchLearnerTest.*`, `SiteSearchServiceTest.*` (built-in
sites, ranking, learning from history and forgetting with it, off),
`CommandBarPageHandlerTest.OffersASiteForItsName`, `SearchesASite`,
`CommandBarBrowserTest.TabSearchesASite` (hint, Tab, Backspace, Enter),
`CommandBarSiteSearchBrowserTest.SiteFromHistory`.

## Slice 2: sidebar header

### Where it lives

Upstream's vertical tab strip region already has a top row: the traffic
lights (as the caption-button exclusion), the collapse button and the combo
button (Everything menu and tab search). Its layout,
`VerticalTabStripTopContainer::CalculateProposedLayout()`, is written out
per button, so adding buttons to it would be a large patch that conflicts on
every update. Instead `compass::SidebarHeader` subclasses the container and
overrides that method: it takes upstream's layout and adds its own views
around it. The region patch constructs it in place of the upstream class
(one line).

The header's views are native, not part of the sidebar page: slice 3 puts
site info and the extensions button on the pill, and their bubbles anchor
to views.

### Contents

- **Back, forward, reload**: upstream's `BackForwardButton` (with its
  history menu on long press or right click) and `ReloadButton` (with its
  stop mode and menu), wired as `ToolbarView` wires them: back and forward
  run `IDC_BACK`/`IDC_FORWARD`, and the header observes the commands'
  enabled state. Reload switches to stop while the active tab loads.
  Reload is after forward ("Layout").
- **URL pill**: a full-width button under the row showing the active tab's
  host (`www.` dropped), or its full URL for schemes without a host, and
  "Search or enter URL" for a new tab page. Clicking it opens the command
  bar on the current URL, as Cmd+L does. A book button at its right end
  shows while the page is an article and toggles Reader
  ([reader-mode.md](reader-mode.md)).

### Layout

When the region is collapsed it hides the header with the rest of the
sidebar (window-frame.md). Expanded:

- The nav buttons sit at the right end of the top row, centered on the
  collapse button's center, to the left of the combo button if that has
  any visible part. If they don't fit between the collapse button and that
  edge, they and the collapse button shrink, icons too (20, 18, then 16),
  staying on one row (`RowButton`, `CollapseIconFitter`). At 19 DIP each
  they'd get too small to click, so reload goes instead (⌘R and the app menu
  still reload), on macOS in a sidebar narrower than about 170. They only
  wrap where the window's own buttons leave no room (Windows and Linux with
  the sidebar on the right). Test:
  `SidebarHeaderBrowserTest.TopRowShrinksInsteadOfWrapping`.
- The pill takes a row under everything else, with the region's horizontal
  padding.
- At the pill's right end, on web and file pages, a link button copies the
  page's address, as Arc's (#35; `SidebarHeader::copy_link_`,
  `IDC_COPY_URL`, the same toast as site info's Copy Link). Then, leftwards:
  Reader, Translate, the content setting icons. Test:
  `SidebarHeaderBrowserTest.CopyLinkButton`.

The combo button's two parts (Everything menu, tab search) are user prefs.
Compass defaults both to unpinned (tab_strip_prefs patch): the command bar
covers tab search, folders are the groups, and both commands are removed
(`IsRemovedCommand()`). A profile that had one pinned from before, or from
Chrome, has it unpinned again as it loads (`MigrateCompassProfilePrefs()`;
it showed clipped at the sidebar's edge, GitHub #57). Test:
`CompassPrefsTest.UnpinsTabSearchAndTheGroupsMenu`.

The toolbar is still shown in this slice; slice 3 hides it.

### Tests

Browser tests: the header shows the buttons and the pill in the expanded
region and hides them collapsed; back becomes enabled after a navigation
and goes back; the pill follows the active tab's host; clicking it opens
the command bar on the current URL.

## Slice 3: no toolbar

### Hiding it

`BrowserView::IsToolbarVisible()` asks `compass::ShouldHideToolbar()` first
(patch). It returns true when the window's `SidebarHeader` holds the
toolbar's controls (see below), which is only in vertical tab mode. The
tabbed layout then gives the toolbar no space, as it does in fullscreen. The
`ToolbarView` is still built and keeps running: the location bar's model,
page actions, the extensions and download controllers all live there, and
the rest of the browser reaches them through `ToolbarButtonProvider`.

The location bar can't take focus while the toolbar is hidden (upstream's
`UpdateFocusBehavior()`). Cmd+L opens the command bar anyway.

### Moving the controls

Rather than rebuilding them, the header takes upstream's own views out of
the toolbar and adds them to itself. Bubbles that anchor to them (the
extensions menu, extension popups, the downloads bubble, the app menu) then
appear in the sidebar with no further change:

| View | Found by | Goes to |
|---|---|---|
| Extensions container (pinned extensions and the extensions button) | `kToolbarExtensionsContainerElementId` | a row under the pill |
| Pinned toolbar actions (downloads while there are any, actions the user pinned) | `kPinnedToolbarActionsContainerElementId` | next to the extensions, without upstream's divider after them |
| App menu button | `VIEW_ID_APP_MENU` | under the sidebar's page, before the spaces, unseen ("The app menu's button") |

The profile menu is a submenu of the app menu, so the avatar button stays in
the hidden toolbar. Everything else in the toolbar (home, the split tabs
button, media, battery saver) stays hidden too.

The toolbar's own code keeps its pointers to the moved views. Its
`FlexLayout` only lays out its own children, and its responsive overflow
controller skips elements it can't find among them.

Timing: the header exists before the toolbar is initialized
(`BrowserView::AddedToWidget()` calls `ToolbarView::Init()` after its
children were notified), so `BrowserView` calls `compass::AttachToolbar()`
right after `Init()` (patch). The views go back to the toolbar, at their
old index, in two cases: when the window switches to horizontal tabs (the
header listens to `RegisterOnModeChanged()`), and at the start of
`~BrowserView()` through `compass::DetachToolbar()` (patch). The latter is
needed because `BrowserView` deletes the top container (and the toolbar,
which has members that use these views) before the vertical region.

### The app menu's button

The sidebar page draws it (`#appMenu` in `resources/sidebar/app.html.ts`):
three lines (Solar's hamburger menu) before the spaces, mirroring "+" at the
row's other end. It was three dots in the top row, before back (GitHub #35,
item 2), until 2026-12-22.

Upstream's button stays, in the header's slot, for its menu, the bubbles that
point at it and the keyboard. It can't be seen (its slot's layer is
transparent) or clicked, and lies where the page's is
(`PageHandler.AppMenuButtonMoved()`, `SidebarHeader::SetAppMenuBounds()`), as
wide as the spaces' row: upstream aligns the menu's right edge with the
button's, which at a button's width would put the menu off the window. The
page's button (and "+") hovers as the top row's: a 32 DIP rounded square in
`kColorToolbarInkDropHover`. It opens the menu with `ShowAppMenu()`, and shows upstream's focus
and open menu (`Page.SetAppMenuState()`). It's hidden from assistive
technology, which has upstream's. With the toolbar shown ("Toolbar on top")
the menu is there, and the page's button goes.

Test: `CompassSidebarBrowserTest.AppMenuIsBeforeTheSpaces`.

### Site info

A button at the pill's left shows the page's security icon (the location
bar model's `GetVectorIcon()`) and opens page info anchored to itself. It
builds the bubble as `ShowPageInfoDialogImpl()` does, with its own anchor.
It's hidden on the new tab page, which has no page info. With the extensions and downloads in site info (below), it shows there
too and opens them.

### Where other bubbles go

- **Permission prompts** use `GetPageInfoAnchorConfiguration()`, which asks
  `compass::GetPageInfoAnchorConfiguration()` first (patch): the site info
  button with an arrow at the top left, where Chrome's permission chip
  would be, or the pill on pages without site info. Collapsed, nothing of
  the header is drawn and upstream falls back to a corner of the page, as
  in fullscreen. The chip itself lives in
  the hidden location bar and never shows; upstream then uses bubbles, as
  in fullscreen.
- **Page action bubbles** (bookmark star, passwords, translate, zoom,
  cookie controls, ...) anchor to icons in the hidden location bar, or to
  the top container when `ToolbarView::GetBubbleAnchor()` finds the
  location bar not drawn: the top right of the page. Three patches pass
  those anchors through `compass::GetToolbarBubbleAnchor()`, which swaps an
  anchor inside the hidden toolbar (or the top container) for the pill,
  collapsed too (see Layout): `ToolbarView::GetBubbleAnchor()`,
  `ToolbarView::GetPageActionBubbleAnchor()` and the
  `LocationBarBubbleDelegateView` constructor, which most page action
  bubbles derive from. The constructor also takes the arrow from
  `compass::GetToolbarBubbleArrow()`: top left once it anchors to the pill,
  since the pill is at the window's left.
- **Every other bubble** passes through `compass::AdjustBubbleForSidebar()`
  when its widget is created (patch: `ChromeViewsDelegate::OnBeforeWidgetInit()`,
  which sees every widget before its frame exists). A bubble still anchored
  in the hidden toolbar, or to the top container, moves to the header's
  bubble anchor as above. A bubble anchored anywhere in the header (the
  pill, an extension's button, the downloads button, the app menu, a content
  setting icon) gets its arrow on the leading side, so it opens toward the
  page: right becomes left, and a top or bottom center arrow becomes left.
  This covers bubbles that pick their own anchor and arrow (extension
  popups, the downloads bubble, `ToolbarView::GetBubbleAnchor()` callers
  that aren't `LocationBarBubbleDelegateView`s). Bubbles that change their
  anchor after they show aren't seen again.
- **Bubbles anchored anywhere in the header** while collapsed: see Layout.

### Content setting icons

The location bar's content setting icons (pop-ups or cookies blocked,
camera in use, a quiet permission prompt for notifications from abusive
sites, ...) show inside the pill at its right, in upstream's
`WebAppContentSettingsContainer`: web app windows hide the location bar too
and show these icons in their frame. The header is the icons' delegate (the
active tab's contents, the browser's bubble model delegate) and hides them
while it doesn't hold the toolbar's controls. `LocationBarView` updates them
whenever it updates its own (patch: `RefreshContentSettingViews()`), and the
header does on active tab changes. The pill's text makes room for the icons
that show. Upstream's left-hand activity indicators (the permission
dashboard) aren't used: as in web apps, camera and microphone show as icons
here too. Clicking an icon opens its bubble, which opens toward the page.
Collapsed, they hide with the header (window-frame.md).

### Keyboard

The header is inside the vertical tab strip region, which is an accessible
pane: the next pane shortcut (F6, Cmd+Option+Down on macOS) skips the
hidden toolbar and lands in the header. Focusing the toolbar
(`IDC_FOCUS_TOOLBAR`, macOS's "Move focus to the window toolbar") gives the
region pane focus starting at the back button (patch:
`ToolbarView::FocusToolbar()` asks `compass::FocusToolbarControls()` first).
Escape returns focus to where it was. Focusing the app menu
(`IDC_FOCUS_MENU_BAR`: Alt+F, F10; not on macOS) gives the region pane
focus on the header's app menu button (patch:
`ToolbarView::SetPaneFocusAndFocusAppMenu()` asks `compass::FocusAppMenu()`
first); pressing it again returns focus to the page, as upstream does.
Collapsed, the header isn't drawn, so neither works (window-frame.md).

### Layout

Expanded: the top row ends `[back][forward][reload]`, reload at the
trailing column: upstream's `ReloadButton` (stop while loading, its menu
and modifiers). The pill's right end has copy link, the
Shield, Reader and Translate. The pill row is the pill alone, and the extensions and pinned
actions (downloads among them) always have a row of their own under it,
aligned right; without any, there's no row. The pinned actions' divider,
which upstream puts before the app menu, is squeezed to no size while the
header holds them (their layout shows and hides it) and given back its size
and margins with the toolbar.
Collapsed, the region hides the header (window-frame.md); while it narrows
toward that, below `kCollapseSnapWidth`, the header lays out collapsed:
only, under upstream's layout,
the content setting icons that show, in a centered column (their
container's `BoxLayout` turns vertical when the header's bounds say it lays
out collapsed, which lays it out again).

The extensions and pinned actions size themselves (an animating layout)
to the space their parent reports as available, and drop icons that don't
fit. A `FillLayout` slot reports its own size, so the header's layout gives
each slot an available width (the header's, the extensions sharing it with
the pinned actions). Without that, a container that started small (an
extension already pinned at startup) could never grow, and its icons stayed
hidden.

Expanded on hover, the region is still collapsed but as wide as expanded,
so the header lays out as expanded below upstream's collapsed row, as the
page does (the switch is at `kCollapseSnapWidth`, as upstream's).

A bubble that anchors to a hidden button would point at nothing, so while
collapsed the header expands the sidebar for it. It watches every button
in the header (`Button::AddAnchorCountChangedCallback()`, rescanned when
views come and go under it; bubbles highlight their anchor button while
shown): while any of them has an anchored bubble or menu, it
holds a `kKeepExpanded` lock on the region, which expands it on hover
whatever the setting. The bubble follows its anchor as the sidebar
expands, and the sidebar collapses again when it closes.

### Tests

Browser tests: the toolbar isn't visible and has no height; the three views
are in the header and drawn; the app menu opens from there; switching to
horizontal tabs puts them back in the toolbar and shows it, and switching
back moves them again; site info opens page info anchored to its button;
collapsed, none of the header's controls or content setting icons are
drawn (back in the pill once expanded); `IDC_FOCUS_MENU_BAR` focuses the
header's app menu; anchoring to a button in the extensions slot, or to the
pill, expands the collapsed sidebar, laid out as expanded, until the anchor
goes; permission prompts anchor to site info (upstream's corner of the
page while collapsed); the toolbar's bubble anchors, page action anchors and a
`LocationBarBubbleDelegateView` anchored in the location bar end up on the
pill, the latter with a top left arrow; an extension pinned before the
window opens shows its icon (a `PRE_` test installs it, with animations on).

The header and sidebar fixtures turn rich animations off, so motions end
as they start. With frames (an unlocked screen),
`BrowserAnimationController::Reset()` with the motion that is playing ends
it without stopping its animator, and the next frame fails
`CHECK(current_motion_)`.

### Known gaps

- The site info icon updates on navigation and loading changes, not on
  `VisibleSecurityStateChanged()` alone (for example mixed content found
  after load).
- The permission chip in the location bar never shows; prompts are
  bubbles under site info, and quiet prompts are icons in the pill.

## Placement

The bar's top sits where its tallest (556: the field over the results at
their max-height) would be centered vertically, but at least 48 from the
top; it's centered horizontally on the page beside the sidebar (the
contents container) by default. General
› Appearance › **Center the command bar on** (`compass.command_bar.centering`,
`prefs::CommandBarCentering`, a profile pref) can center it on the whole
window instead, sidebar included, which puts it in the screen's middle when
the window fills it (#12). `CommandBar::Show()` reads it each time it opens.

## Toolbar on top

General › Appearance › **Show the toolbar** (`compass.toolbar.show`,
`prefs::kShowToolbar`, a profile pref, off; on Claude's settings catalog)
keeps upstream's toolbar: back, forward, reload, the address field, the
extensions, pinned actions and the app menu, across the top of the window
beside the sidebar, as Chrome's vertical tabs have it. The sidebar keeps
its tabs.

- `SidebarHeader::ShouldHoldToolbarControls()` is vertical tab mode and not
  this pref; `UpdateToolbarControls()` takes or returns the controls as for
  the horizontal switch (Slice 3), live when the pref changes. Every hook
  that redirects to the header (bubble anchors, page info, focus) already
  asks `HoldsToolbarControls()`, so upstream's own behaviour comes back.
- The header keeps upstream's top row only (traffic lights, the collapse
  button), which upstream lines up with the toolbar's height
  (`SetToolbarHeightForLayout()`): no back, forward, reload or pill.
- Ctrl+L focuses the address field, as upstream (`HandleBrowserCommand()`
  passes `IDC_FOCUS_LOCATION` on); New Tab still opens the command bar.
- "Extensions and downloads in site info" is greyed out: the toolbar has
  them.

### Compact toolbar and toolbar color

Two settings under "Show the toolbar" in Design › Address bar, shown while
it's on (#50):

- **Compact toolbar** (`compass.toolbar.compact`, off): 36 DIP high instead
  of 46 (on macOS with the sidebar collapsed, as tall as the traffic
  lights' area, 38, since they're in it). Buttons are 28 DIP (their insets 3 less,
  `GetCompactToolbarButtonInsetReduction()`, patch in
  `ToolbarButton::GetTargetInsets()`), the address field 28
  (`GetCompactLocationBarHeight()`, patch in `LocationBarView`'s sizes) and
  the margins 4 above and below (`GetToolbarInteriorMargin()`, patch in
  `ToolbarView::LayoutCommon()`). Only in Compass's toolbar; a change
  re-themes the window, which sizes them again.
- **Toolbar color** (`compass.toolbar.color`): Space (0, the default) or
  Page (1). With Page, `ToolbarLook` paints the active page's theme color
  (`<meta name="theme-color">`), else its background color, blended just
  enough (`color_utils::BlendForMinContrast()`) that the toolbar's icons
  and text, which follow the space's theme, stay readable. It repaints on
  tab switches and when the page's colors change. A theme color those icons
  can't be read on gives way to a background they can: GitHub and Reddit
  declare a dark one for light pages too (#62, `PickPageToolbarColor()`). The address field is then
  a veil of the icons' color over it (`GetToolbarLocationBarColor()`), so
  it suits any page without being made again.

### Site name only and centered address

Two more switches there, both off, for the toolbar's address field:

- **Show only the site's name** (`compass.toolbar.site_name_only`), as the
  sidebar's pill: `BrowserLocationBarModelDelegate` asks
  `ShowsOnlySiteName()` (`toolbar_address.h`). Clicking the field, or Ctrl+L,
  shows the whole address.
- **Center the address** (`compass.toolbar.center_address`):
  `PlaceToolbarAddress()` puts an address that fits in the middle of the
  whole field, not of the room between its buttons; a long one starts where
  it did.

Test: `SidebarHeaderBrowserTest.SiteNameOnlyAndCentered`.

### Its look

The toolbar is the top of the page's card (window-frame.md), in Compass's
look rather than Chrome's (`SidebarHeader::StylesToolbar()`,
`UpdateToolbarStyle()`):

- The toolbar has the card's top corners (`kContentCornerRadius`), and the
  page's are square, so the two are one card: upstream's tabbed layout asks
  `compass::HasToolbarInCard()` (`content_frame.h`, patch) for the card's
  radii, the toolbar's corners and the top container's behind them.
- It takes the space's look, as Compass's bubbles (`ComputeBubbleLook()`,
  bubble_look.h): `ToolbarLook`, the toolbar's first child (ignored by its
  layout), paints the look's background with the card's top corners and
  its hairline along the bottom, between the toolbar and the page;
  upstream's background is off meanwhile. The address field is the look's
  card color (`GetToolbarLocationBarColor()`, patch). A space switch
  reseeds the window's theme, which repaints both.
- The load bar runs along the toolbar's bottom edge, over the hairline,
  full width (window-frame.md, "Load bar").
- The empty pane opens no bar, neither as it comes into view (at startup,
  say) nor on a click: the address field is where it opens. New Tab still
  opens it, centered.
  Its hint says "Search or enter a URL in the address bar above" instead
  of "Click anywhere…" (`EmptyPage.SetToolbarShown()`, sent when the page
  binds and when the pref changes).
- Buttons hover as the header's: 8 DIP rounded rectangles as tall as its
  pill (`GetSidebarHeaderButtonCornerRadius()`/`HighlightSize()`).
- The address field is a rounded rectangle (8 DIP), as the header's pill,
  not a capsule (`GetToolbarLocationBarBackground()`, patch in
  `LocationBarView::RefreshBackground()`), with a matching focus ring; the
  site chip ("Not secure") has 6 DIP corners, as the buttons inside the
  pill.
- No profile button (the sidebar's ⋯ menu has the profile) and no dividers
  after the extensions or the pinned actions.
- The sidebar's top row and macOS's traffic lights are centered on the
  toolbar's middle (`GetToolbarCenterYInWidget()`; `GetWindowTitlebarHeight()`).
- It is as wide as the card. Upstream keeps the toolbar clear of the
  caption buttons (`GetBoundsWithExclusion()`), which left a gap on
  Windows, where they sit above the card, and, with the sidebar collapsed
  on macOS, a strip of the top container's color beside the traffic
  lights. In the card, the toolbar takes the card's width, the top
  container isn't widened over the collapsed sidebar, and caption buttons
  beside it go in its leading inset (`SetToolbarLeadingInset()`, patches
  in the tabbed layout and `ToolbarView::LayoutCommon()`), on its look.
- There, macOS's traffic lights would sit 13 DIPs from the window's edge,
  only 5 from the card's: they move right until they're as far from the
  card's edge as from its top (`GetCaptionButtonsShift()`), gliding with
  the sidebar's collapse (the card's leading edge, so not as it shows on
  hover). `SetCaptionButtonsShift()` moves the buttons at once, and
  upstream's frame adds the shift to their inset
  (`-_minXTitlebarWidgetInset`, patch) so AppKit's own layouts agree; the
  toolbar's leading inset grows by as much.
- With the sidebar collapsed, a button at the toolbar's start (after the
  traffic lights) expands it. It takes over from the header's collapse
  button where that one is, centered on it (`RecordToggleCenter()`): it
  shows once the card's edge has passed under it as the sidebar collapses
  and hides as it passes back, and meanwhile back and the rest already
  sit where they'll be beside it (`GetToolbarExpandButtonInset()`), so
  neither the toggle nor the toolbar jumps. It has the collapse button's
  icon and tooltip (`UpdateToolbarExpandButton()`, upstream's
  `kActionToggleCollapseVertical`).

Switching back gives each of these upstream's again.

Tests: `SidebarHeaderBrowserTest.ShowToolbar`, `ToolbarSpansTheCard`.

## Compact

General › Appearance › **Compact command bar** (`compass.command_bar.compact`,
a profile pref, off; on Claude's settings catalog) makes the bar denser for
people who find Arc's spacing too loose (#12): the field is 44 tall instead
of 59 (15px text instead of 18px), result rows 32 instead of 46 with 2
between them instead of 4, and 4 above and below the list instead of 8.
The list's max-height stays 480, so more rows fit. `CommandBar` reads the
pref each time the bar opens and passes it in `Page.Open()`; the page sets
a `compact` attribute on its host, which `app.css` styles. Placement (above)
centers its tallest, 533 instead of 556 (`kCompactMaxHeight`).

Test: `CommandBarBrowserTest.Compact`.

## Start page

Off by default: New Tab opens the command bar alone, and a tab exists once a
result is picked ("No new tab page"). General › Appearance › "New Tab opens a
tab" (`compass.new_tab.opens_tab`) turns on a start page, as Compass had
before the command bar.

- **New Tab opens a tab.** `IDC_NEW_TAB` and the sidebar's New Tab button go
  to `OpenStartPage()` (`ui/new_tab/new_tab_page.h`) first.
  `TabStripBridge::OpenNewTabEntry()` opens `chrome://newtab` in the
  foreground and gives the empty tab a Today entry, titled New Tab
  (`IDS_NEW_TAB_TITLE`) with no URL, that keeps both until the tab shows a
  page. Unlike the window's own empty tab, it stays when the window shows
  another tab, and a window's own empty tab goes when one opens. Being
  today's and having no restorable URL, it isn't saved.
- **The bar over it**, as over a fresh window: in current-entry mode (at the
  address field with the toolbar shown), so what's picked loads in that tab
  and the entry takes its page. Coming back to it opens nothing; a click
  does (`EmptyPageHandler.ShowCommandBar(clicked)`).
- **What it shows** (`compass.new_tab.page`, `NewTabPage`), a menu under the
  switch:
  - *Empty*: the empty page, with the space's tint.
  - *Picture*: "Choose…" copies the file (JPEG, PNG, WebP, GIF, AVIF, up to
    32 MB) into the profile's folder under a new name
    (`compass.new_tab.image`, read only to Claude) and deletes the previous
    one. `chrome://compass-start-page/<file>` serves only the current one,
    with its MIME type; the empty page covers itself with it instead of the
    tint, the hint on a dark pill at the bottom. A window's own empty page
    shows it too.
  - *Website*: the field takes what's typed as `FixupNewTabURL()` reads it
    ("example.com" is https://example.com/; http(s) only) into
    `compass.new_tab.url`. New Tab loads it in a new foreground tab, a
    Today entry like any other, with no bar.
  - *An extension's new tab page*: each installed extension that has one is
    listed by name (`GetNewTabExtensions()`), as `compass.new_tab.extension`.
    It loads as the website does. While it's off or removed, New Tab shows
    the empty page.
- **The page knows** through `EmptyPage.SetStartPage(entry, image_url)`:
  the entry's tab title, and the picture.

Tests: `CommandBarBrowserTest.StartPageNewTabOpensAnEntry`,
`StartPageEntryReplacesTheEmptyTab`, `StartPageImage`, `StartPageWebsite`,
`StartPageExtension`.

## Toolbar actions in site info

Status: desktop, 29 November 2026. Asked for by users who want the sidebar
for tabs: the row of extensions and downloads under the pill takes room.
Zen puts them in its site popup; so does Compass, with a setting.

### The setting

"Extensions and downloads in site info" (Settings › General › Appearance;
`compass.sidebar.toolbar_actions_in_site_info`, a profile pref, not
synced). On for new profiles; a profile that had the row before keeps it:
`MigrateCompassProfilePrefs()` writes the pref at the first load that finds
it unset, true when the pref store was just created
(`INITIALIZATION_STATUS_CREATED_NEW_PREF_STORE`), false otherwise. A
profile imported from Arc or another browser has its preferences before
its first load, so it counts as an old one and keeps the row.

### The header

`SidebarHeader` still holds the extensions and pinned actions (their
controllers, popups and the downloads bubble need them in the window), but
with the setting on (`ShowsToolbarActionsInSiteInfo()`) lays their slots
out hidden, with the width they'd have, and the header ends under the pill.
The setting applies at once (a `PrefChangeRegistrar`).

- Bubbles anchored in the hidden slots (an extension's popup, the
  extensions menu, the downloads bubble, also the partial one a new download
  opens) move to the site info button, else the pill
  (`AdjustBubbleForSidebar()`, `GetSiteInfoAnchorView()`; the new tab page
  too, below), with
  the leading arrow, as other header bubbles.
- While downloads are in progress, the site info button has a ring around
  it, filled as far as they've come (a quarter while a size isn't known):
  `SidebarHeader::DownloadProgress` watches the profile's
  `DownloadManager` (`AllDownloadItemNotifier`), and `ProgressRing` is the
  button's background.
- The new tab page and an empty window have no page info, but the site
  info button stays while the setting is on, with a sliders icon ("Extensions
  and downloads"): it opens a popup of its own (`ShowSiteActionsBubble()`)
  with the Extensions grid alone. Off, it's hidden there, as before.

### Pinned extensions

With the setting on, pinned extensions keep a row of their own under the
pill (Discord "UI Refresh", idea 1), and the popup still lists them,
first, beside the others and the extensions menu; the row goes with the
last one unpinned (`SidebarHeader::ShowsPinnedExtensionsRow()`, which follows the
profile's `ToolbarActionsModel`). Downloads and the other pinned actions
stay in the popup. The row is the pinned extensions only: the extensions
button hides while the popup holds the toolbar actions (its Extensions tile
opens the same menu; `SidebarHeader::UpdateExtensionsLook()`, shown again
back in the toolbar), and the hover outline around them is transparent
(`kColorToolbarIconContainerBorder`, `compass_color_mixers.cc`). Downloads
can join them at the row's end: a right click on its tile in the popup
pins it there (Pin), one on its button there unpins it (Unpin;
`DownloadsRowMenu`, `compass.sidebar.downloads_in_row`, off by default;
upstream's menu again in the toolbar); its tile stays in the popup.
More pinned extensions than fit the header's width wrap onto more lines,
each aligned right, Downloads beside the first, rather than dropping the
ones that don't fit as the toolbar does (`compass::IconContainerLayout`,
upstream's `FlexLayout` that upstream's toolbar icon containers get
through a patch; it wraps only when the container has `kWrapsIconsKey`,
which `UpdateExtensionsLook()` sets for the row). Tests:
`SidebarHeaderSiteActionsBrowserTest.DownloadsPinsToTheRow`,
`SidebarHeaderSiteActionsBrowserTest.PinnedExtensionsHaveARow`,
`SidebarHeaderSiteActionsBrowserTest.PinnedExtensionsWrap` and
`IconContainerLayoutTest.*`.

### Address actions

The site's actions are tiles in the site information popup, and the user
chooses which also have a button in the pill (2026-12-15):

- **Which:** Pin Tab (or Unpin), Screenshot, Share, Copy Link, Reader (on
  an article), Translate (on a page in another language; disabled
  otherwise) and Compass Shield (on a web page while the ad blocker is on).
  Their tiles always show, in that order, disabled where the page doesn't
  have them (`SiteActionsView::AddQuickActions()`).
- **Pinning:** a right click on a tile shows Pin to Address Bar, or Unpin
  from Address Bar; on a button in the pill, Unpin from Address Bar
  (Translate's menu has it at the end). `AddressActionMenu`
  (`views/site_actions/address_actions.h`).
- **Where it's kept:** `compass.sidebar.address_actions`, a list of ids
  (`pin_tab`, `screenshot`, `share`, `copy_link`, `translate`, `shield`),
  empty for a new profile; Reader is `compass.sidebar.show_reader_button`
  (its setting in General), off for a new profile. Profiles made before
  that keep Translate, Shield, Copy Link and Reader unless they changed them:
  `MigrateCompassProfilePrefs()` writes both prefs at the first start, as
  the old defaults for an existing profile and empty for a new one. Not
  synced.
- **The pill:** right to left, reload, Copy Link, Compass Shield, Reader,
  Translate, then Share, Screenshot and Pin Tab; each shows while pinned,
  the page has it, and (except Reader and Translate) the sidebar is wide
  enough. The tiles and buttons run the same code: `TogglePinTab()`,
  `TakeScreenshot()`, `SharePopup` (the system's picker on macOS, a menu
  elsewhere); Translate and Shield through the header
  (`SidebarHeader::PressTranslate()`, `ToggleShieldPanel()`), whose menu
  and panel point at site info while their button isn't in the pill.
  Pin Tab's button shows Pin or Unpin however the tab gets in or out of
  Pinned (a drag, the command bar): the header watches the window's space
  (`SidebarHeader::PinStateObserver`), and stops as the window closes.
- **In the toolbar:** with "Show the toolbar" on (Compass's toolbar,
  `SidebarHeader::StylesToolbar()`), the same buttons are in the toolbar's
  address field, at its trailing end, pinned and unpinned the same way.
  `LocationBarView::Init()` adds an empty slot (`CreateAddressButtonsSlot()`,
  patch) that `LocationBarView::Layout()` places as its last trailing
  decoration; `SidebarHeader::UpdateAddressButtonsPlace()` moves the
  header's buttons into it while the toolbar shows and back into the pill
  when it hides (and before the toolbar goes, `SetToolbar(nullptr)`), so
  one set of buttons and one update path serve both. There they always
  have room. The slot shows while one of them does.
- **Test:** `SidebarHeaderSiteActionsBrowserTest.AddressActionsPinAndUnpin`,
  `AddressActionsInTheToolbar`.

### The site information popup

`compass::AddSiteActions()` (`browser/ui/views/site_actions/`), called by
upstream's `PageInfoMainView` under its header (patch), adds a
`SiteActionsView` for a tab of a window whose header holds the toolbar's
controls, whatever the setting, or that shows Compass's toolbar (#50; there
without the Extensions grid, which the toolbar has, and with the address
field's site icon as the anchor of what a tile opens,
`SidebarHeader::GetSiteInfoAnchorView()`):

- A row of four tiles: **Pin tab** / **Unpin tab** (the command bar's
  move into or out of Pinned; disabled for a favorite and off the record),
  **Capture screenshot** (screenshots.md; http, https and files),
  **Share**, **Copy link** (`IDC_COPY_URL`, so it leaves out tracking).
- **Share** never offers Chromium's own send-tab menu (its sign-in and
  account wording are Google's). It offers the sidebar's "Send to Your
  Devices" instead, over Compass sync, only when sync offers it
  (`compass::send_to_devices`, `browser/ui/send_tab/`, shared with the
  sidebar's tab menu: at most five devices, the toast after sending).
  - **macOS**: the system's share picker (`NSSharingServicePicker`,
    `share_picker_mac.mm`) for the page's URL, beside site info as the
    popup closes: "Send to <device>" for each device and Create QR code
    first, then the system's (AirDrop, Messages, Mail, Notes, ...). For web
    pages and files.
  - **Windows and Linux**: a menu: Send to Your Devices (a submenu of the
    devices), Create QR code, Cast…, Save page as….
- With the setting on, "Extensions": a grid of Downloads (always: with
  no recent downloads it opens the downloads bubble's Downloads and
  Screenshots tabs, which `downloads_bubble.cc` anchors to site info when
  there's no downloads button; the button's own image while it shows),
  other pinned actions that show, every extension with an action (pinned first, as the
  extensions menu lists them; its icon with its badge, its tooltip), and the
  extensions menu (each extension's site access, pinning, Manage). A tile
  runs the extension's action (`ExecuteUserAction()`, as the menu's
  entries), the pinned action's `ActionItem`, or toggles the menu, then
  closes the popup. A right click on an extension's tile opens its menu,
  the toolbar button's model as a toolbar action (Pin or Unpin, site
  access, Manage, Remove), run as a views menu by `ExtensionTileMenu`.
  Upstream's `ExtensionContextMenuController` isn't used: it takes the
  source for a `MenuButton` and locks its `MenuButtonController`, which a
  tile doesn't have (a crash on right click in 20261219.0031).
- The tiles are cards of the popup's look (`BubbleLook`), four a row;
  `PageInfoLook` leaves the section uncarded.

### Tests

`CompassPrefsTest` (new profiles on, at every later start too; existing
ones off unless turned on). `SidebarHeaderBrowserTest.SiteInfoHasActions`
(the row of tiles without the setting); `SidebarHeaderSiteActionsBrowserTest`:
`NoRowUnderThePill` (held, not drawn, and back when turned off),
`HiddenActionsBubblesAnchorToSiteInfo` (site info, on the new tab page
too), `NewTabPageOpensTheExtensions`, `DownloadsTileOpensTheDownloads`, `SiteInfoListsTheExtensions` (an extension's tile has its right-click
menu, opens its popup on site info and closes the popup), `ExtensionsMenuTileOpensTheMenu`,
`PinTilePinsTheTab`. The other header tests run with the setting off.

### Not yet

- The tiles don't follow changes while the popup is open (a badge, a new
  download).

## Slice 4: Favorites

Arc's Favorites are a grid of large icons at the top of the sidebar, the
same in every space. A favorite behaves like a pinned entry: it outlives its
tab, shows dimmed while unloaded, and a click opens or activates it. Its tab
doesn't change when the window switches spaces.

### Model

Favorites are a `SpaceModel` of their own kind (`SpaceModel::Kind::kFavorites`),
owned by the profile's `SpaceList` next to its spaces but not one of them: it
has no name, isn't in `spaces()` or the switcher, and `FindSpaceOf()` never
returns it. Its pinned root holds only tabs: no folders, no splits, and
nothing goes in its Today root. Reusing `SpaceModel` gives favorites the same
observers, node IDs and `MoveToSpace()` as the spaces, so moving an entry
into Favorites and back is a move between models that keeps the node, its ID
and its live tab, as moving between spaces does.

Persisted in the sidebar file as a top-level `"favorites": [<node>...]`
(tabs only). Files without it load with no favorites, so the version stays 2.

### Tabs

`TabStripBridge` mirrors the favorites as well as the window's space:

- Strip order: live favorites first, then Pinned, then Today.
- A favorite's tab closing unloads the entry, as for Pinned. A favorite that
  navigates updates its URL and title, as a pinned entry does.
- Clicking a favorite that's live in another window moves its tab here
  (move on focus), as for any entry.
- Session restore: restored tabs first try to take over an unloaded
  favorite with the same URL (a `RestoredTabMatcher` for the favorites),
  then the space's entries.

Switching spaces leaves favorites' tabs in the window: only tabs whose node
is in the space being left move out (steps 1 and 6 of the switch). A closing
window hands them off with its other tabs.

### Adding and removing

In the sidebar page:

- Dragging a tab entry from Pinned or Today onto the grid makes it a
  favorite, at the slot it's dropped on. Its tab stays where it is. Folders
  and splits can't be dropped there.
- Dragging a tile within the grid reorders it.
- Dragging a tile into Pinned or Today moves it into the window's space. Its
  live tab then follows the rules for moving an entry between spaces
  (spaces.md, "Moving entries"): a tab live in a window showing another space
  moves to a window showing this one, or to the parking window.
- A tile's × closes its tab (it unloads); on an unloaded tile it removes
  the favorite. Same as a pinned entry.

`MoveNode()` handles these: it's the same call, with the favorites root or a
favorite as one side. The page learns the favorites through `Tree.favorites`
and the same per-node diffs (node IDs are unique across models).

### UI

The grid sits at the top of the sidebar page, above Pinned: square tiles
with the favicon, four to a row at the default width, more as the sidebar
widens. The active tile is highlighted, unloaded ones dimmed. Hovering a tile
shows its hover card. With no favorites, the grid takes no space, and a drop
zone ("Drop here to add to Favorites") appears only while an entry is dragged.

### Keyboard

Tiles join the sidebar's keyboard navigation (sidebar.md, "Keyboard
navigation") as rows before Pinned: they take the focus (`tabindex="-1"`),
the sidebar stays one tab stop, and tabbing in lands on the active entry
even when it's a favorite. Leaving the grid or the list by Tab leaves the
sidebar.

| Key on a tile | Does |
|---|---|
| ← → | Previous or next tile |
| ↑ ↓ | The tile above or below; ↓ from the grid's last row goes to the first row of Pinned (from a shorter last row's column, to the last tile first) |
| Home, End | First tile, last row of the list |
| Enter, Space | Opens or activates it |
| Delete, Backspace | As its ×: closes its tab, or removes an unloaded favorite |

↑ from the first row of Pinned goes to the last tile.

### Tests

Unit: the favorites model takes only tabs; favorites are saved and loaded
(and an older file without them loads); the bridge puts live favorites
first, unloads a favorite whose tab closes, and keeps favorites' tabs across
a space switch; restored tabs take over favorites; the page handler sends
the favorites in the tree and handles moves into, within and out of them.
Browser tests: drag a Today entry onto the grid, switch spaces, and its tab
is still the window's; click an unloaded favorite to open it; move between
tiles and into Pinned with the arrows, and Enter on a tile activates it.
Command bar unit tests: favorites are listed first and accepting one opens
it without switching spaces; add and remove move the entry; pin and unpin
aren't offered for a favorite.

### Known gaps

- The collapsed sidebar narrows the grid to one column of tiles, as wide as
  the sidebar.
