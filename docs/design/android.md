# Compass for Android

A Chromium-based browser for Android phones and tablets. It joins the same
sync chain as the desktop and shows the same spaces and sidebar in a native
Kotlin + Jetpack Compose interface. Feature for feature, it matches the iOS
app (ios.md).

**Working on it:**

- `tools/compass gen portable --cpu android-arm64` sets up
  `out/Portable-android-arm64`.
- `tools/compass build -c portable --cpu android-arm64 compass_apk` builds
  `apks/Compass.apk` (`it.cipi1965.compass`): Chrome's browser with
  Compass's shell (`//compass/android`). `chrome_public_apk` still builds
  plain Chromium from the same tree, without the shell.
- Building from a Mac takes a few workarounds, which the tool applies:
  building.md, "Android from a Mac".
- Testing happens on an arm64 Android emulator on an Apple-silicon Mac
  (or Genymotion SaaS arm64 devices), with adb.

## Context

On iOS, WebKit is the only engine allowed, so the iOS app is a separate
Swift client: SwiftUI, WKWebView, and a Swift port of the sync stack. Android
has no such limit, so the Android app is built from the same Chromium
checkout, patches and `//compass` tree as the desktop.

This gets us:

- **One engine.** The same Blink on every device, whatever WebView the
  device has, or doesn't have.
- **The desktop's code.** The C++ sync engine runs on Android as is: chain,
  pairing, Nigori, `COMPASS_SPACES`, passwords, history, sessions and
  send-tab. So do the sidebar model and the Claude agent loop.
- **Extensions.** These come through upstream's desktop-Android work (below).

It costs:

- **Build time.** Builds are Chromium-sized: a full build is hours, while
  incremental builds are minutes.
- **Rebasing.** Every Chromium update rebases the Android side of the
  patches too, so the Android UI lives in `//compass` as far as possible and
  patches upstream files only for hooks.

**Decisions:**

- **Foundation:** a Chromium fork with Compass's own shell in Kotlin and
  Jetpack Compose. Chromium (156 and 157) builds Kotlin and Compose itself
  (`enable_compose` in its Android templates, Compose and Material 3 in
  `third_party/androidx`), and Chrome already ships Compose UI
  (`chrome/browser/ui/android/bricks/`).
- **UI scope:** the main screens are Compass's own. That covers the bottom
  bar, sidebar, spaces, tab picker, command bar, theme editor, pairing and
  Claude. Chrome's secondary screens (settings sub-pages, permission prompts,
  page info) stay, re-themed.
- **Extensions:** included from the start, through `is_desktop_android`.
- **Distribution:** Play internal testing, plus a signed APK on the GitHub
  release. No F-Droid: its build servers can't practically build a Chromium
  fork.
- **Push:** FCM, through a Compass Firebase project.
- **Target:** arm64 phones first, with an adaptive layout for tablets and
  foldables.

## Architecture

```
//compass
  android/                    the app: GN targets (android_apk templates, enable_compose = true)
    AndroidManifest.xml       it.cipi1965.compass
    java/src/it/cipi1965/compass/   Kotlin: CompassActivity, Compose UI, JNI bridge classes
    res/
  browser/android/            C++ halves of the bridges (jni_zero): spaces, pairing, sync status, Claude
  browser/sync, components/sync   shared with the desktop
  browser/sidebar             SpaceModel; its model part builds for Android, its Views/WebUI parts stay desktop-only
  browser/claude              shared agent loop and tools (common/claude/tools.json)
  config/args/android.gn      Android GN args, imported for --cpu android-arm64
  patches/                    shared; Android hunks are guarded by is_android, desktop-only ones by !is_android
```

- **The shell today (C1 spike).** `ChromeTabbedActivity` hands itself to
  `CompassShellHook` at the end of native initialization (a two-line patch;
  `ServiceLoaderUtil` finds the implementation, which only `compass_apk`
  has). `CompassBar` adds a Compose bar as its own layer of Chrome's bottom
  controls stack (`COMPASS_BAR`), so pages make room for it, and follows
  the current tab: back, the address, the tab count (Chrome's tab
  switcher), new tab and Chrome's menu. Chrome's top toolbar is hidden
  (`CompassShell.isPresent()`, checked by a patched
  `TopToolbarCoordinator`).
- **Spaces (C2, C3).** `//compass/browser/android` runs the desktop's
  model on Android: `SpacesAndroid` (per profile) owns the `SpaceList` and
  its `SidebarStore` (the same "Compass Sidebar.json") and maps Chrome's
  tab IDs to nodes: a new tab is a Today entry, a restored one takes its
  saved entry, a closed one leaves Today (a pinned tab or favorite stays,
  unloaded). `SpacesBridge` (jni_zero) gives Java a JSON snapshot of what
  the sidebar shows and takes the shell's tab events and actions. The
  sidebar (`SidebarUi.kt`) is the iOS app's panel up from the bottom (a
  swipe up on the bar's address; full or half height, its grabber moves
  it), in the space's tint: the favorites grid, the space's name and ⋯ menu
  (rename, theme, "Sync to your other devices" (sync.md, "Spaces that don't
  sync"), delete), Pinned, Today with Clear and New Tab, and a bar
  with Settings, the spaces and a new tab; a sideways swipe goes to the
  next space. A long press on an entry pins it, makes it a favorite, moves
  it to Today or to another space (with its tab), copies its link, or
  closes or unpins it; unpinning an entry whose tab is open leaves the tab
  in Today.
  Chrome's tabs of every space stay in the window's TabModel; the sidebar
  shows the window's space's. Chrome's own archiving of inactive tabs is
  off (`TabArchiveSettings` patch): Today and the archive do that.
- **The page follows the space** (`SpacePage`, spaces.md, "Switching, step
  by step"). Since one TabModel holds every space's tabs, the shell keeps
  the page on screen in the window's space:
  - another space shown (picked in the sidebar or by Claude, added, a
    launcher shortcut's, or the next one after a delete) shows its last
    entry: the one shown last in this session, else the one used last,
    loaded if need be (`SpacesAndroid::LastActiveEntry()`, the desktop's
    `GetLastActiveNode()`), or the start page when it has none. Beside the
    pane it does at once; under a phone's sidebar as that closes, so
    looking through the spaces loads nothing, and going back to the first
    one leaves the page alone. An entry or a new tab picked meanwhile stays.
    iOS keeps the page until an entry is picked;
  - a tab picked elsewhere (the tab picker, a swipe on the bar, undo) takes
    the window to its space, as on iOS, and so does the tab Compass comes
    back with at launch. Favorites and the start page are in every space
    (but a favorite only one space shows is that space's page: "Favorites per
    space", below);
  - after a close, or once the page's entry moves to another space, the
    window stays in its space: its last entry with an open tab, else the
    start page, never the other space's tab Chrome would pick;
  - an incognito tab stays; the page under it follows once it's gone;
  - deleting a space closes its tabs, without undo.
- **Favorites per space** (#77; sidebar.md): Settings → Separate Favorites for
  Each Space, the desktop's pref of the window's profile, which
  `SpacesAndroid` follows. The snapshot has the favorites the shown space
  shows, "only_here" on its own, and their long-press menu has Show Only in
  This Space or Show in Every Space, with more than one space. One whose space
  isn't there ("space_gone") always has the second. A favorite of its own can
  be the space's last entry. Deleting a space leaves its favorites, with their
  open tabs.
- **The archive (P1),** as on iOS and the desktop (sidebar.md, "Today
  auto-archive"), on the desktop's `SpaceModel::Archive()`. Closing a Today
  entry's tab sends the entry to its space's archive
  (`SpacesAndroid::TabClosed()`), however it closes: the row's ×, Close,
  "Archive" in the long-press menu, Today's Clear, a flick in the tab
  picker, or Chrome's own closes. Undo (the shell's snackbar) brings the
  entry back out of the archive, at the top of Today
  (`TabClosureUndone()`). An entry with no open tab is archived directly
  (`ArchiveNode()`). The archiver runs as on the desktop, 30 s after the
  spaces load and every 10 minutes after that: it archives the Today
  entries that went unseen for their space's delay and closes their tabs
  (`OnTabsArchived()`, no undo). An entry shown in a window is kept, and
  so is one whose tab plays sound (Chrome's tab models); each
  window's bridge reports the tab it shows, and both the tab a window
  leaves and the one it shows are stamped as last active, so the clock
  starts when an entry leaves the screen. The space's ⋯ menu has
  "Archive", a sheet of the space's archived entries, newest first, with
  their age (a tap puts one back at the top of Today and opens it, × drops
  one, Clear drops them all), and "Archive Tabs After…" (12 or 24 hours, 7
  or 30 days, or never: the space's `archive_after`, which syncs).
- **Pinned URL (P2)** (sidebar.md, "Pinned URL"). A pinned tab's or
  favorite's long-press menu, while it's on another page than its pinned
  URL, has "Use This Page as Pinned URL" (`SetSavedUrl()` with the page)
  and "Back to Pinned URL", which loads the pinned URL in its tab, or sets
  an unloaded entry's page back to it ("Favorite URL" for favorites).
  Closing one's tab takes it back to its pinned URL, unloaded
  (`SpacesAndroid::TabClosed()`).
- **Drag and drop (P5)** in the sidebar (`SidebarUi.kt`, `EntryDrag`): a
  long press on an entry picks it up (its menu opens as before, and goes
  once the finger moves); the entry follows the finger and drops by the
  row under its middle: above or below an entry, into a folder (its
  middle; not a live folder), at the top of Pinned or Today (their
  headers or New Tab), or into the favorites (the grid). A line or a fill
  shows where. `SpacesAndroid::MoveNodeTo()` moves it on the model's own
  rules (`CanMove()`, `Move()`; across spaces `MoveToSpace()`), with its
  tab. Not yet: dropping on another space's icon (the menu's "Move to"
  does that), dragging favorites or a split's panes, and scrolling the
  list while dragging.
- **Folders and dividers** (sidebar.md, "Icon and color", "Dividers" and
  "Folder style"; `NodeLookUi.kt`):
  - **Icon and Color…** in a folder's (not a live one's) and a divider's
    long-press menu opens a sheet (`NodeLookSheet`): the color (none, the
    space palette's seven, or Any Color, the theme editor's pad and
    lightness in a sheet of its own) and the icon (the usual folder, or none
    for a divider; 14 symbols; "…" and 🙂 open the pickers of a space's
    icon). It goes to the node at once, a dragged color at most every 50 ms:
    `SpacesBridge.setNodeColor()` ("#rrggbb") and `setNodeIcon()`. The
    snapshot's `color`, `emoji` and `symbol`; a symbol this version doesn't
    know shows as none, and stays.
  - **Dividers** are rows of the snapshot's type `divider`. The space's
    menu's **New Divider** asks for a title, which can stay empty, and adds
    one at the end of Pinned (`addDivider()`). Their long-press menu has
    Rename, Icon and Color…, "Move to" the other spaces, and Delete. They
    drag as other entries, but not to Today or the favorites
    (`SidebarUi.dropTarget()`, `IsDividerForToday()`); Clear Today takes
    those a folder brought.
  - Settings › **Folder Style** (`FolderStyle`, on this device only): Plain,
    Guide Line (under the folder's chevron) or Cards. The list's rows are
    flat, so `TreeRow` works out what each draws of its folders' lines and
    cards, up to the next row's.
  - Tests: `SidebarStateTest.readsLooksAndDividers`,
    `dividersDropOnlyInPinned`.
- **Link folders (P11)** (sidebar.md, "Link folders"), the desktop's
  rules: a link opened in the background from a page in the sidebar (the
  link's long-press "Open in new tab", Ctrl+click or middle click with a
  keyboard: Chrome's `FROM_LONGPRESS_BACKGROUND` launch types, not
  selected) gathers with that page in a Today folder. The shell passes the
  tab's parent with it (`Spaces.linkOpener()`, `SpacesBridge.tabOpened()`),
  and `SpacesAndroid::TabOpened()` places it with the window's
  `LinkFolders` (`browser/sidebar/link_folders.h`, the desktop's rules for
  clients that add a link's entry themselves; one per window, not saved).
  An opener loose in Today gets a folder in its place (a split goes in
  whole), one in a Today folder adds the link there, and a pinned entry,
  favorite or another space's entry gets a folder at the top of Today,
  reused while it's there. Inside it, a link goes after its opener's
  previous link, else right after the opener. A link whose tab has no page
  yet keeps its opener until it does (`link_openers_`). The folders are
  marked as this device's (`MarkLinkFolder()`), so "Name Link Folders"
  names them (P12). Tests: `LinkFoldersTest`.
- **The link menu** (`LinkMenu`, `LinkMenuUi.kt`): a long press on a
  link, an image or the page opens Compass's sheet in place of Chrome's
  dialog, as iOS's context menu: the link (or the image's thumbnail) at the
  top, then its items in cards, each with its icon. Chrome's
  populator still builds the items and runs them
  (`ContextMenuHelper` asks `CompassShell.createContextMenu()` for the menu
  and hands it the items; a mouse's or a highlight's menu stays Chrome's
  popup), so its actions, the extensions' items and their submenus all
  work. On a link: Peek, **Open in New Tab** (Compass's: a new tab, shown),
  **Open in Background** (Chrome's "Open in new tab", which opens in the
  background and joins the page's link folder), Open in Incognito, **Open
  in Little Window** and **Pin** (Compass's: a new Pinned entry of the
  shown space, without a link folder), Open in New Window; then Copy Link,
  Copy Link Text, Download Link and Share Link in a card of their own; an
  image's items after them ("Preview image" is Peek Image: Peek's card). In
  an incognito tab Little Window and Pin aren't offered. Tab groups' and the
  reading list's items are left out.
- **The Site sheet** (`SiteSheet`, `SiteSheetUi.kt`): the page menu's
  Site Settings opens Compass's sheet in place of Chrome's page info,
  which drops from the top toolbar Compass doesn't have. It shows the site
  and its connection (secure, not secure, dangerous:
  `SecurityStateModel`), the permissions the site was given or denied (a
  switch each, and Reset Permissions; a permission still at "ask" isn't
  listed), the site's own settings as iOS's Site Settings has them
  (Desktop Site, which reloads the page, Sound, Pop-ups and Redirects,
  Automatic Picture-in-Picture, JavaScript), and All Site Settings,
  Chrome's page for the site (stored data, every permission). It reads and
  writes through `WebsitePreferenceBridge`. Compass's own pages and
  chrome:// pages still get Chrome's page info.
- **A long press inside Peek's card** opens the link menu too (Chrome's
  populator for a page without a tab, `ContextMenuMode.THIN_WEB_VIEW`, with
  a `ThinWebViewContextMenuItemDelegate` naming the window's activity):
  Open in Background, Open in Incognito and Open in New Window open tabs of
  the window (`Peek.CardLinkOpener`), **Peek** loads the link in the card
  itself, and the copy, download and share items are Chrome's.
- **The little window's address suggests** as it's edited: Chrome's
  autocomplete for the card's profile (`AutocompleteController`, as the
  command bar's) runs on what's typed, and its suggestions (searches, and
  pages with their title over the URL) list over the page; a tap loads one
  in the card.
- **Filling in Peek's card**: the keyboard's accessory (passwords,
  addresses, cards) keys its state to the window's current page
  (`getCurrentWebContents()`), so suggestions for the card's page never
  showed. While the card shows, `Peek` hands it the card's page
  (`ManualFillingComponent.CompassPage`, which `ManualFillingMediator`
  asks first). Not tried yet: the emulator has no saved logins to offer.
- **Messages** (Chrome's banners: "Save password?", "Pop-up blocked",
  downloads, ...): they rise from the bottom of the window to just above
  Compass's bar, as iOS's save banner, rather than drop from the top, and a
  swipe down dismisses them. Chrome still queues, times and runs them
  (`MessageContainer.setFromBottom()`, set by `MessageContainerCoordinator`
  under the shell): the container sits at the bottom, over what the bar
  covers of the window (`DisplayCutoutController.getCompassBottomInset()`,
  and its observer as the bar shows and hides); the banners' translation and
  the swipe are mirrored, and a banner unfolds upward.
- **Dialogs**: tab-modal dialogs (permission prompts, a page's `alert()`,
  the extension install prompt) dock at the bottom of the window as a card,
  12dp off its edges, over the bar as Compass's sheets are, rather than in
  the middle (`TabModalPresenter.setCompassBottomDock()`, set by the bar).
  Their contents stay Chrome's (Material 3 already, with the precise or
  approximate location choice).
- **Peek (P14)** (peek.md; ios.md, "Peek"; `Peek`, `PeekUi.kt`): a
  link's page in a card over the window, without a tab.
  - **Long-press a link:** Chrome's menu starts with **Peek**, which
    shows the link in the card (the "Preview page" item, renamed and moved
    to the top; Chrome's preview page is left out of a Compass window's
    menu). Chrome's other items stay.
  - **Links from pinned tabs and favorites** that open a new tab
    (`target=_blank`, `window.open()` on a tap) peek too, as on the desktop
    and iOS: `addNewContents()` offers the new WebContents to the shell first
    (a foreground tab with a user gesture, from a tab that's a pinned entry
    or favorite), so the page keeps its opener.
  - **The card** is a sheet up from the bottom on a phone (to just under the
    status bar) and a centered card in a wide window (840dp and up), over
    the dimmed window. Its bar has a grabber, the page's icon, title (only
    its host until it has one) and host, **Open** and ×; a bar under it shows
    loading.
  - **Close:** ×, back, Esc, Ctrl+W, a tap on the dim, dragging the bar
    down, `window.close()`, or another tab shown. The page goes.
  - **Open** (Ctrl+O): the page becomes the window's active tab, a new
    Today entry of its space, with its history, scroll position and form
    state: `ChromeTabCreator.createTabWithWebContents()` adopts the same
    WebContents, as Chrome does for a page's popups.
  - Inside the card, links load in the card; one that opens a new tab or
    window opens a tab of the window (from its URL), and the card closes.
  - A PDF opens in a new tab, and the card closes: Chrome's viewer is a tab's
    native page, and without a tab `DownloadController` dropped the PDF and
    left the card blank (issue #99). A link that only downloads a file closes
    the card too; the download goes on (`download_controller.cc` patch).
  - How: the page is a WebContents of the source tab's profile (incognito
    too) in a `ThinWebView`, as Chrome's preview page
    (`EphemeralTabCoordinator`): a view with its own compositor, which
    attaches the helpers a page needs there
    (`ChromeThinWebViewInitializer::AttachTabHelpers()`: autofill, content
    settings, permission prompts on), and a tab adopting it adds the rest. Open moves the
    page to the window's compositor and the ThinWebView goes after.
    ThinWebView already makes the page a tab for the performance manager;
    since Chromium 159 the adopting tab's `TabFeatures` sees that and
    doesn't do it again (before, Compass gave the card's page the popup
    blocker early to avoid a `CHECK`; 159 made the blocker a tab feature).
  - Tried in the emulator: a long press's Peek, × and Open; a link from
    another app at a cold start and with Compass running, Open in Home (a
    Today entry, no reload) and back to close. Not yet tried: a pinned
    tab's links, the ⌄ menu, a wide window.
- **Little windows (P15)** (little-window.md; ios.md, "Little windows"):
  with Compass as the default browser, a web link from another app opens
  in Peek's card over what the window shows, not among the tabs.
  - `maybeHandleUrlIntent()` asks the shell first
    (`openLinkFromOtherApp()`, `LittleWindow.linkFromOtherApp()`): a VIEW
    intent for an http(s) page that Chrome would open in a new tab, not
    Compass's own intents or Chrome's trusted ones (its other windows,
    Custom Tabs' "Open in Compass"), not its widgets or shortcuts, not for
    incognito. Apps that open links in a Custom Tab keep it: that's their
    own little window.
  - At a cold start the link comes before the shell; it waits for it, and
    Chrome restores the tabs as for a plain launch, under the card. The
    sidebar doesn't come up (On Launch is for the launcher's launches).
  - The page is of the window's regular profile (never incognito). The bar
    has ×, back, the address (the title and host; a tap or Ctrl+L edits the
    URL, and Go loads what's typed, an address or else a search, in the
    card) and **Open in <space>**, naming the space shown, with ⌄ listing
    the window's profile's spaces when it has more than one (same profile
    only: the page can't change its website data). Either makes the page
    the newest Today entry of that space, as it is; another space is shown
    first. The bar takes the shown space's tint.
  - A second link replaces the first. Ctrl+[ (or Alt+←) goes back, Ctrl+R
    reloads, Ctrl+O opens.
  - **Settings → Browsing → Open in a Little Window** (on by default; the
    app preference `compass_little_window`): off, links from other apps
    open as tabs, as Chrome does.
  - Tests: `LittleWindowTest` (which intents, the setting).
- **Links routed to spaces (P13)** (link-routing.md; ios.md, "Links
  routed to spaces"): a web link from another app on a domain with a rule
  opens as a new Today tab of the rule's space, which the window shows,
  instead of the little window.
  - **Which links:** those the little window takes
    (`LittleWindow.linkFromOtherApp()`), whatever its setting. With no rule
    (or the rule's space gone), the little window, or with Open in a
    Little Window off a new Today tab of the shown space
    (`CompassBar.openLinkFromOtherApp()`). Never incognito.
  - **The rules** are the window's profile's, the desktop's `LinkRules` on
    its `SpaceList` (the sidebar file, synced with the spaces);
    `SpacesBridge` matches a link (`LinkRuleSpace()`: its host, then each
    parent domain), normalizes a domain (`NormalizeLinkRuleDomain()`), and
    sets, removes and lists them. At a cold start the link waits for the
    spaces to load (`Spaces.runWhenLoaded()`). Another profile's rules
    don't route a link that arrives in this window.
  - **The little window's ⌄ menu** has **Always Open <domain> in ›** for a
    page with a domain (so ⌄ shows with one space too): the profile's
    spaces, the rule's checked; picking one makes or changes the rule and
    opens the page there.
  - **Settings → Browsing → Sites in Spaces:** the rules by domain with
    their space (its emoji or initial on its color) or "Space deleted"; a
    tap changes the space or deletes the rule; Add Site takes a domain or a
    URL (a note when it isn't a site's domain, or what it will match).
  - Tried on a Pixel 8a: a link with no rule in the little window, Always
    Open example.com in Main, the next example.com link from another app
    straight to a Main tab, and the rule in Settings, deleted there.
- **Auto picture-in-picture (P17)** (picture-in-picture.md; ios.md, "Auto
  picture-in-picture"): leaving a tab whose video plays with sound shows
  the video in picture-in-picture, and coming back to the tab puts it back
  in the page. Upstream does it on Android behind
  `media::kAutoPictureInPictureAndroid` (`AutoPictureInPictureTabHelper`,
  made by `TabFeatures`, following the tab models), which
  `compass::RegisterFeatureOverrides()` turns on, with the desktop's
  browser-initiated auto picture-in-picture and the content setting allowed
  by default (picture-in-picture.md). The window is Chrome's
  `PictureInPictureActivity`. Settings → Site Settings → Automatic Picture
  in Picture turns it off (the content setting's default).
  - **Leaving the app, not yet.** The shell tells the tab helper when the
    window is left (`addOnUserLeaveHintListener`) and back
    (`PipBridge.setWindowLeft()`, `pip_bridge.cc`: the desktop's window
    hidden and shown again, `OnOcclusionStateChanged()`), and Chrome does
    start its picture-in-picture activity, but Android refuses it: Home
    stops the app's activity starts for a few seconds ("Background activity
    launch blocked! … appSwitchState: 0"), and the start comes after the
    page's round trip. Android's own way is the activity entering
    picture-in-picture as it's left (`setAutoEnterEnabled`), which takes
    the whole window, page and all; Chrome uses it only for a video already
    in fullscreen (`FullscreenVideoPictureInPictureController`). Its
    setting row ("When You Leave Compass", `compass.pip.on_leaving_window`)
    waits for it.
  - Tried on a Pixel 8a (Android 16): switching away from a playing video
    opens the window, and switching back closes it.
- **Easels** (easels.md): boards open in the desktop's editor page
  (chrome://easel). The entry points here:
  - **New Easel** is the first item of the space header's ⋯ menu: a board
    (`EaselBridge.newEasel()`, `easel_bridge.cc`) with its tab pinned at
    the end of the shown space's Pinned (Today's top without one), opened.
  - **Capture to Easel** is a row of the page menu (web pages, not
    incognito). It takes the whole visible page, not a dragged region: a
    drag over a phone's page fights its scrolling, and the board's editor
    crops an image. A list of the boards (the last used first, then New
    Easel) picks where it goes; `EaselBridge.capture()` copies the page's
    surface with the desktop's code (`//compass/browser/ui/easels:core`)
    and a toast says where it went.
  - **Refresh** isn't on Android yet: a page renders only in a view
    attached to a window, so `RefreshCapture()` says so here.
  - A board's tab shows the easel (`SiteIcon()`), and its saved title
    follows the board's (`EaselTitleFollower`, run by `SpacesAndroid`).
- **Reader mode (P16)** (reader-mode.md; ios.md, "Reader mode"): a page
  that reads as an article gets a book at the end of the bar's address
  pill; a tap shows the article over the tab in the desktop's reader page,
  and again goes back to the page, untouched underneath.
  - **The reader page** is the desktop's `chrome-untrusted://compass-reader`
    (`ReaderUntrustedUI`, its CSP and `ReaderArticleStore`), built for
    Android in `//compass/browser/android:reader` and registered by
    `compass::RegisterAndroidWebUIConfigs()` from the Android branch of
    `RegisterChromeWebUIConfigs()` (the `chrome_web_ui_configs.cc` patch;
    the desktop's registry is desktop-only). It's a WebContents of the
    tab's profile in a ThinWebView over the page and under the bar
    (`Reader`), so the look, the toolbar (×, Listen, Aa), the settings and
    their storage (the reader page's localStorage, per profile) are the
    desktop's.
  - **Is this an article?** `ReaderBridge.check()` (`reader_bridge.cc`)
    runs `Readability-readerable.js` and `reader.js` `check()` in the
    page's isolated world, as the desktop's `ReaderTabState`: when the
    shown tab finishes loading (and 2 s later), 1 s after a same-document
    navigation, and when a tab is shown that wasn't checked for its URL.
    `parse()` reads the article into the store and gives its token.
  - **Where:** the book in the pill (tinted while in Reader), Show/Hide
    Reader in the pill's long-press menu, a Reader tile in the page menu
    (any web page: one without an article shows the reader page's "no
    article" message), and Shift+Alt+R with a keyboard (the desktop's keys
    on Windows and Linux).
  - **Leaving:** the book or Shift+Alt+R again, the reader's × (its
    `window.close()`), Back, Esc, or a new document in the tab. A link in
    the article loads in the tab (which leaves Reader); one that opens a
    tab opens one. Reader is per tab: switching away takes the view away
    and coming back shows it again.
  - **Listen** reads on with the screen off or in another app. Chromium's
    Web Speech can't: on Android it stops all speech once the app has no
    visible activity (`TtsEnvironmentAndroidImpl::CanSpeakNow()`), so the
    reader page hands its text to the app instead. `Reader` gives the page
    a `compassReaderHost` (Chromium's Java bridge, as Lens's overlay does;
    only its `@JavascriptInterface` methods show) whose `listen()` starts
    `ReadAloudService`: Android's own text-to-speech (the voices Web Speech
    has there) in a `mediaPlayback` foreground service, with a media
    notification and lock-screen controls (play/pause, stop) through a
    `MediaSession`. Engines can't pause, so a pause stops and play starts
    that paragraph over. It pauses for a call or directions (audio focus)
    and when headphones come out; the page hears how it's going
    (`ReaderBridge.setListenState()`: `<html data-compass-listen>` and a
    `compass-reader-listen` event, from the isolated world). Leaving Reader
    or closing its tab stops it; one article at a time. The service is in
    `:base_java` with the other services the system starts by class; the
    host's methods carry `@UsedByReflection`, or R8 drops them. Not yet:
    headset and keyboard media keys. Android sends them to the session of
    the app whose audio plays, and that's the TTS engine's, not Compass's.
    Tried on the emulator (2026-12-09): reading on with the screen off and
    from the home screen, pause/play/stop from the notification and from the
    page, and leaving Reader.
  - Tried on a Pixel 8a: Wikipedia's book, the article with Listen and Aa,
    ×, Back, and a link loading in the tab.
- **Splits (P6)** (ios.md, splits on the phone; sidebar.md, "Split tabs"):
  the desktop's split entries (two to four tabs, synced) open on the phone
  as on iOS. A split of two shows both panes, one above the other (side by
  side when the window is wider than tall), each under a title strip; the
  front pane is outlined in the space's accent and the bar acts on it; a
  tap on the other pane's strip brings it to the front. A split of three or
  four shows one pane at a time under a pane picker. `SplitView`,
  `SplitUi.kt`.
  - **Two pages at once.** Chrome draws one tab, the window's active one:
    the front pane. The other pane's page is borrowed into a ThinWebView
    (a compositor of its own, as Peek's and Reader's), with no delegate of
    its own, so it keeps its tab's, its helpers and its place in the tab
    model; it takes touches and scrolls by itself. The space it takes is
    Chrome's browser controls': a `COMPASS_SPLIT` top layer (the strips,
    and the top pane when the bottom one is in front) and `CompassBar`'s
    bottom layer (the bottom pane when the top one is), so Chrome's page
    ends at the pane; side by side, `CompositorViewHolder` leaves the other
    pane's width beside the page (`setCompassSideInsets()`). Only the bottom
    pane runs under the bar. Chrome's toolbar, which those controls would
    show, isn't drawn under the shell.
  - **Handing the page back.** The borrowed page goes back to the window
    (`setTopLevelNativeWindow()`) when its tab is about to show
    (`TabObserver.onShown()`, so before Chrome attaches its view), closes,
    or the split ends; its layer goes back into its tab's content layer
    (`SplitBridge.returnLayerToTab()`: the ThinWebView's compositor took it
    as its root, and the tab puts it there only once). A pane with no tab
    opens in a background tab (`Spaces.openInBackground()`), and shows once
    it has one; a tab restored frozen loads.
  - **The sidebar:** a split's row holds its panes side by side, the one on
    screen in bold; a tap on one opens the split with it in front. The
    long-press menu has, as on iOS, **Split With…** (a tab beside it),
    **Add to Split…** (a tab into a split beside it with room, or on a
    split a tab beside it), and on a split **Separate Tabs** (the desktop's
    `Unsplit()`), Pin, Archive, Move and Close, which archives it whole.
    Not in the favorites, live folders or incognito. `SpacesBridge.split()`
    and `unsplit()` are `SpaceModel::Split()` and `Unsplit()`.
  - **Tablets** (a docked sidebar, `Spaces.isDocked()`; issue #33): every
    pane shows, laid out as the split's entry says (sidebar.md, "Split
    layouts": side by side, stacked, or a grid of three or four), at its
    sizes, while each pane gets 280 dp wide and 200 dp high (`fits()`);
    else as on a phone. `SplitGeometry` places them (the desktop's and the
    iPad's rules). The front pane is Chrome's page, its rectangle carved by
    the top layer, the bottom layer and the side insets together; every
    other pane is borrowed into a ThinWebView of its own (`mBorrowed`, by
    tab). The long-press menu of a split has **Layout…** there (Side by
    Side, Stacked, and Grid for three or four; `SpacesBridge.setSplitLayout()`).
  - **Resizing:** a handle on each line between panes (in a grid, the
    column line and the row line) drags it. On a tablet the sizes go to the
    split's entry when the drag ends, saved and synced (each pane at least
    120 dp while dragging); a double tap makes them equal. On a phone, a
    split of two keeps its share (20% to 80%) while the app runs, not
    saved: the phone lays panes out by itself.
  - **Dragging panes:** a long press on a pane's strip picks it up;
    dropped on another pane, it goes before or after it (the half it's
    dropped on) in a row or a column, and the two swap in a grid or a split
    of two. In the picker, a long press
    on a segment picks it up and it drops at the place it's dragged to.
    Both are moves in the model (`Spaces.onMoveNodeTo()` into the split),
    so the sidebar's row and other devices follow.
  - **Other profiles:** a window shows one profile's spaces and its
    `SplitView` reads that window's model, so a split in another
    profile's space shows in that profile's window, as its entries do (not
    tried with two profiles).
  - Tried on the emulator: Split With and Add to Split, both panes stacked
    and side by side (beside the docked sidebar too), swapping the front
    pane both ways, three panes under the picker, Separate Tabs, and an
    archived split restored (its second pane opening in the background).
- **On Launch (P3)** (`OnLaunch`), as on iOS: Settings → On Launch is
  **Sidebar** (the default: the sidebar comes up over the restored tab) or
  **Last Tab** (the tab last shown, sidebar down; if there's none once
  Chrome has restored its tabs, or it's on the start page or incognito,
  the sidebar). It's the first window's launch in the app's process, and
  only for a launch from the launcher: a link from another app, or
  Compass's tile, widget and shortcuts, show what they open. The tab last
  shown is the one Chrome restores as selected, and the space is the last
  one a window switched to (the list's active space, which the sidebar
  file keeps), so a launch opens on it. The setting is an app preference
  (`compass_on_launch`), not synced, as on iOS.
- **Sync (C2, C5).** `CompassSyncService` runs on Android as on the
  desktop (chain, pairing, Nigori, the notifier), without what needs
  windows: the refresh on a window's activation becomes the app coming
  back (`ApplicationStatusListener`). COMPASS_SPACES runs the desktop's bridge on
  `SpacesAndroid` (`compass_spaces_sync_android.cc`): an entry is in use
  while it has a tab. The sync screen (`SyncScreen`, from the sidebar's
  Sync row) joins a chain with a pairing code or the recovery code,
  starts one, adds devices and approves them, and turns data types on
  and off, through `SyncBridge` (the desktop's `SyncController`).
  "Show recovery code" asks for the screen lock first, as the desktop asks
  `device_reauth` (sync.md, "Recovery code"): a `BiometricPrompt` with
  `BIOMETRIC_STRONG | DEVICE_CREDENTIAL` (the device credential alone on
  Android 10), then `SyncController::GetRecoveryCode()`; the words stay
  out of the JSON snapshot. With no screen lock it doesn't ask, as the
  desktop, and says so under the words. While they show, the window is
  `FLAG_SECURE` (no screenshots, a blank Recents thumbnail; cleared only
  if Compass set it, since incognito sets it too), and leaving the screen,
  leaving the app (`onStop`) or sync stopping hides them. "Start a new
  chain" shows the new chain's words once, alone and `FLAG_SECURE`,
  without the screen lock (as the desktop's "Start sync"), until "I saved
  it" (`SyncBridge.clearNewWords`); then Restart. A
  desktop's pairing QR code (`compass-pair:?server=…&code=…`, sync.md)
  opens in Compass from the camera (`PairInviteActivity`, which registers
  the scheme) and joins with it.
- **Sync's transport data.** Android's `SyncServiceImpl` prunes per-account
  sync prefs to the OS's Google accounts (at startup and when they change);
  local sync has no account, so its cache GUID and birthday are keyed to the
  empty Gaia ID and were dropped, and every launch synced as a new client
  (a new device each time, every type's data downloaded again). The
  `components-sync-android-sync_service_android_bridge.cc` patch keeps the
  empty Gaia ID's entry. Together with the spaces bridge starting once the
  spaces load (`compass_spaces_sync_android.cc`), a paired Pixel 8a gets the
  chain's spaces, favorites and profile list.
- **Profiles (P7), phase 1.** As on the desktop (sync.md, "Profiles"),
  every profile of the chain is a Chromium profile with its own sync
  account: the home's COMPASS_SPACES bridge carries the chain's profile
  list (`GetLocalProfiles()`, `OnChainProfiles()`), and
  `CompassSyncService` creates the ones this device doesn't have
  (`CompassProfileCreator`). The desktop's `SpaceDirectory` keeps every
  profile's spaces in one order; on Android it's built with
  `SpacesAndroid` in place of `SpaceService` (`//compass/browser/android:spaces`),
  which reports to it as it's created, loaded and destroyed. The snapshot
  lists every profile's spaces (`own` for the window's profile, `profile`
  its name, `profile_count`); the sidebar's row shows them all with a
  wider gap where the profile changes, and the space header names the
  profile when there's more than one. `SidebarState.spaces` stays the
  window's profile's (moves, swipes, shortcuts), `allSpaces` is the row.
  - **Reordering the row (issue #48).** A long press on a space's icon
    picks it up (`SpacesBar`, `detectDragGesturesAfterLongPress`); it
    follows the finger and the others make room
    (`SidebarUi.spaceDropSlot()`, `spaceShift()`), and the row shows the
    new order at once on the drop. `SpacesBridge.moveSpace()` →
    `SpacesAndroid::MoveSpace()`: with the directory, as the desktop's
    `MoveSpace()`, it moves there, and the space's profile's list follows
    (`PullOrderFromDirectory()`), so sync sends it. A list moved by sync
    puts the directory in its order (`PushOrderToDirectory()`, from
    `OnSpaceMoved()`), so the row shows what another device sent. TalkBack
    gets Move left and Move right.
  - **A second Chromium profile on Android.** Chrome on Android has one
    profile, made from `StartupData`. Three patches let the chain's other
    profiles load:
    - `ProfileImpl` takes the startup data's prefs only for the profile it
      was built for; another profile loads its own
      (`LoadPrefsForNormalStartup()`) and gets a proto database provider on
      its key at once (services built with it, such as the image fetcher
      GCM's factory asks for, need it), which its storage partition takes
      later (`TakeDefaultProtoDatabaseProvider()`).
    - `GCMDriver.create()` makes a driver for each profile instead of
      throwing, and messages go to the profiles that own their app_id
      ("Profiles in Chrome's own code", below).
    - `ChromeBrowserMainPartsAndroid::PostProfileInit()` runs only the
      common per-profile part for a later profile.
    With them, Android creates the chain's profiles (`ReconcileProfiles()`),
    loads the listed ones (`SpaceDirectory::LoadListedProfiles()`) and lists
    the chain's profiles it has but doesn't list (`ListChainProfiles()`). A
    profile with spaces is listed as it gets them (`SpacesAndroid::Get()`),
    and the profile creator writes the directory's file at once. Tried on a
    Pixel 8a with a three-profile chain: each profile's spaces sync in its
    own account, and tapping another profile's space opens it in that
    profile's window.
- **Profiles, phase 2: a window per profile.** Chrome on Android gives a
  window one regular profile (`ActivityProfileProvider`:
  `getLastUsedRegularProfile()`) and two tab models, so a window shows one
  profile's spaces, and showing another profile's space swaps windows, as
  the desktop swaps a window's view (profiles-in-place.md):
  - `ChromeTabbedActivity.createProfileProvider()` asks
    `CompassShellHook.createProfileProvider()` first (patch); the window
    has its ID by then. `WindowProfiles` keeps each window's profile (its
    directory's name, by window ID, in app preferences) and provides it,
    with its primary OTR profile for incognito, as soon as the profile
    manager is ready (`ProfileManager.Observer`, as
    `ActivityProfileProvider`; a supplier's callbacks are posted, and a
    window restored at launch asks for its profile before they'd run). A
    window made for a profile, or relaunched for it, loads it then and
    there (`ProfilesBridge.loadProfileSync()`: `ProfileManager::GetProfile()`,
    only an existing profile in the user data directory); any other window
    takes the last used profile and keeps it (Chrome's own provider follows
    the last used profile, which another profile's window changes). A
    profile that's gone gives the window the last used one.
  - Tapping another profile's space (`Spaces.onSpaceClicked()`) shows it
    in a window of that profile: a running one comes forward
    (`AppTask.moveToFront()`) and shows the space itself
    (`CompassBar.handleIntent()`, since Chrome makes a new task for a
    window it didn't start), else `ACTION_OPEN_SPACE` with the profile's
    directory goes to one closed with its tabs (through
    `MultiWindowUtils.launchIntentInMaybeClosedWindow()`), or opens a new
    window for it as Chrome's own new windows, without animation. The
    window left behind leaves Recents (`AppTask.setExcludeFromRecents()`)
    until it's resumed again, so Recents shows the window in use.
  - The shell's own parts already take the window's tab model's profile
    (spaces, bar, settings, sync, history, extensions, Claude), so they
    follow. Chrome's own code that reads `getLastUsedRegularProfile()` gets
    the window in front's profile (each window marks its profile as last
    used when it comes forward), which is right for what a window opens
    (Chrome's settings, its downloads page); what no window starts is in
    "Profiles in Chrome's own code", below.
- **Profiles in Chrome's own code.** What no window starts used to act on
  the last used profile:
  - **Intents for one profile's window.** Chrome's own intents for a page
    of one profile carry its directory (`CompassShellHook.EXTRA_PROFILE_DIR`);
    `LaunchIntentDispatcher` (patch) asks the shell, which opens the intent
    in a window of that profile (`WindowProfiles.launchInProfile()`: a
    running one brought forward, else one closed with its tabs, else a new
    one) instead of Android's last used window. Only Chrome's own (trusted)
    intents name a profile; other apps' lose the extra.
  - **Site notifications.** A page a notification opens (`clients.openWindow()`)
    comes through `ServiceTabLauncher` (patch: the profile's directory) and
    `ChromeAsyncTabLauncher`, so it opens in the notification's profile's
    window, where its service worker finds it. The notification's settings
    button opens that profile's site settings (`SettingsActivity` patch:
    the intent's profile becomes the last used one, which its screens read).
  - **Sent tabs.** Each profile's `AndroidNotificationHandler` knows its
    profile: it auto-opens entries only in that profile's windows, and its
    notification's tap, dismiss and timeout act on that profile's entries and
    open the page in its window.
  - **Downloads.** Each profile's aggregator gets a notification bridge
    (`OfflineContentAggregatorNotificationBridgeUiFactory` patch), so every
    profile's downloads show notifications; a notification's cancel, pause,
    resume and open go to every profile's bridge, and the one that has the
    download (GUIDs are unique) acts. The native `DownloadManagerService`
    takes every regular profile, not only the first. Compass's Downloads
    screen shows the window's profile's
    (`OfflineContentAggregatorFactory.getForProfile()`, patch: `get()` is
    the last used profile's as it was first called, for the whole process).
  - **"Close Incognito tabs"** (its notification) ends every profile's
    Incognito profile.
  - **Web push and GCM.** Each profile has a GCM driver; the Java `GCMDriver`
    (patch) sends a message to the drivers whose profile owns its app_id
    (`GCMDriverAndroid::OwnsAppId()`: a handler added for it, or a prefix
    handler that owns it; push owns only its profile's subscriptions,
    `PushMessagingServiceImpl::OwnsAppId()`), before it's decrypted with that
    profile's keys. Before this every message went to the first profile,
    which couldn't decrypt another profile's push and unsubscribed an
    unencrypted one it didn't know, deleting the other profile's
    subscription. A message no loaded profile owns starts loading the
    profiles that aren't (`GCMDriverAndroid::SetProfilesLoader()`, set by
    `GCMProfileServiceFactory`) and waits as a lazy subscription's message
    does, replayed when the profile's handler is added; with every profile
    loaded it's stale and goes to the first driver, as upstream (which
    unsubscribes it). App IDs every profile shares (sync invalidations,
    sharing) go to every profile that has a handler for them; their FCM
    token is shared too (Instance ID is per app and subtype, not profile).
  - **Passwords in other apps.** The picker lists every profile's passwords,
    under a header per profile when there's more than one, as iOS's AutoFill
    extension; saving asks which profile when there's more than one
    (`ProfilesBridge.listProfiles()`: the switcher's order).
- **Profiles, phase 3.** A space's menu has "Move to <profile>" for each
  other profile of the chain, after a confirmation that its tabs leave
  their sites' sign-ins behind.
  `SpacesBridge.moveSpaceToProfile()` is the desktop's
  `MoveSpaceToProfile()` (spaces.md, "Assigning a profile"): a space of
  the target profile takes its ID, name, icon, theme, archive delay,
  entries and archive, and the old one goes. Open tabs can't change
  profile, so the window closes them (`SpacesAndroid::ReleaseTabsOf()`
  hands them back first, so the entries stay) and shows the space in the
  target profile's window. Settings has a Profiles section when the chain
  has more than one: each profile's name, its spaces, and which one this
  window shows. Tried on the Pixel 8a: switching between profiles keeps
  two windows, a cold start with both restored works, and a space moved
  to another profile shows up there.
- **A profile's last space** (issue #47), as on the desktop: it can be
  moved to another profile or deleted (Delete only while another profile
  has spaces: never the last space of all). The profile then leaves the
  switcher with a fresh "Home" kept for later (`RemoveFromProfile()` in
  `spaces_bridge.cc`, the desktop's `RemoveSpaceFromProfile()`), and a
  deleted space's window shows its neighbor in the switcher, another
  profile's. Before, both needed a second space in the window's profile.
- **Remove from All Devices** (sync.md, "Removing a profile from every
  device"): a tap on one of the chain's other profiles in Settings ›
  Profiles (not the window's own), or on one only the other devices have
  ("Only on your other devices"), asks first, then
  `SyncBridge.removeProfileEverywhere()`. A profile removed elsewhere is
  unlisted here and its sync stops; Android can't delete a profile, so its
  data stays on disk.
- **Claude (C8).** The desktop's Claude client, key storage and page
  reader (`//compass/browser/claude`, without Claude Code) build for
  Android. Other providers (OpenAI, Gemini, an OpenAI-compatible server;
  ai-providers.md) answer through the same C++: the sheet's Settings page
  starts with a Provider list and its privacy note, then the provider's
  key (and, for a compatible server, its URL and Model ID), its server
  override and models; the subscription-token switch and auth style are
  Anthropic's only. The snapshot's `set_up` (a usable key or server, and a
  model) gates the sheet. `ClaudeBridge` runs a chat about the page on screen: each
  question carries the page's text (read in an isolated world, as on the
  desktop; incognito pages stay out), and the reply streams into a
  Compose sheet (`ClaudeChatUi.kt`, the bar's ✦); what's sent while it
  replies is queued (claude.md, "The queue": `ClaudeChatState.queued`,
  `ClaudeChat.sendQueued()`). The key is the
  desktop's encrypted `ClaudeCredentials`. Claude acts with the desktop's
  tools (`ClaudeTools`): the page tools (read, find, click, type, scroll,
  navigate, screenshot) on the tab the question is about, and, with "Let
  Claude use the whole browser" on (a switch in the sheet, the desktop's
  pref), the desktop's browser tools (claude.md, "Browser tools") over the
  sidebar (`ClaudeTabsAndroid`, on `SpacesAndroid`): list_tabs lists
  Favorites and each space's Pinned and Today with the desktop's ids (`n`
  and 8 hex digits for entries, `s` for spaces, `t` and the Android tab ID
  for tabs outside the sidebar); open, select, activate, close (a Today
  entry goes to the archive, as the user's close; `remove` takes it out),
  move (`SpacesAndroid::MoveNodeTo()`), rename, folders, splits, mute (a
  loaded tab), switch and create spaces, history, downloads and sending a
  tab to another device. What needs the window (showing an entry, loading
  one in the background, switching its space) goes to the chat's window in
  Java (`ClaudeTabsAndroid::Window`, `ClaudeChat` over `Spaces.showNode()`,
  `openInBackground()`, `switchToSpace()`); an unloaded entry of a space
  the window doesn't show loads through activate_tab or switch_space. The
  bridge runs the loop the desktop's chat page runs: a reply that asks for
  tools gets their results and goes on, up to 20 rounds a question. The
  sheet shows each tool as a quiet line between the replies. tools.json's
  `platforms` gains "android". Tried in the emulator against a scripted
  fake Claude server: every browser tool. The header has the model
  menu (the desktop's known models, `compass.claude.model`), and Claude
  keeps memories as on the desktop (claude.md, "Memory"): the memory
  tools, a "Saved to memory" line with Undo, and Memory in the sheet's ⋯
  menu to see, add, edit (tap one) and delete them; they sync with the
  spaces.
  - **Files and developer tools** (claude.md, "Files" and "Developer
    tools"): the sheet's ⋯ menu has Settings: Files Off,
    Save Files (into the shared Downloads folder, which the Files app
    shows) or Use a Folder (a folder of Downloads, by name, made if it
    isn't there; `compass.claude.files_folder` keeps its path), and "Let
    Claude use developer tools". The path is the shared Downloads
    (`Environment.getExternalStoragePublicDirectory()`), not Chromium's
    download directory, the app's private one. Android lets Compass make
    files there and read its own; files other apps put in the folder can't
    be read. Each message starts with the desktop's `<context>`
    (`BuildMessageContext()`: date, scope, files, developer tools, Boosts).
  - **The sheet** (`ClaudeChatUi.kt`), Material 3 on the wallpaper's
    colors: a header with Claude's mark, the model menu (the known models
    and the endpoint's, once Test Connection listed them), New Chat, a
    size toggle (about half the screen, as iOS's medium detent, or nearly
    all of it) and ⋮ (Memory, Boosts, Claude in the Sidebar, Settings,
    Change Key). An empty chat offers suggestion chips. Questions sit in
    tonal bubbles; Claude's answers are plain text on the sheet. Under the
    conversation: "This page" and "Whole browser" chips, and a rounded
    field with a send (or stop) button. Settings pages are Material lists
    in rounded groups.
  - **As on iOS:** the page goes with a question when "This page" is on
    and the chat doesn't have it yet (each page once a chat; the user's
    message shows its title); a failed reply offers Retry (the question as
    it was sent); a declined or cut-off reply says so ("Claude declined to
    answer this.", "The answer was cut off at its length limit."); a
    screenshot shows in its tool row; up to 40 tool rounds a question.
    With the sheet closed while Claude works, a "Claude is working…" pill
    with Stop floats over the bar, and the sidebar outlines the tab Claude
    acts on (a pulsing tertiary outline on its row, split or favorite).
  - **Connection** (Settings): the server (empty for the Claude API; a
    gateway's URL, https or http to this device, `ParseBaseUrl()`), how
    the key is sent (x-api-key or Bearer), and Test Connection, which lists
    the models the key can use (`ClaudeClient::ListModels()`).
  - Tried in the emulator against the fake server: the connection and
    Test Connection, page once, a refusal, an error and Retry, a
    screenshot row, the pill and the sidebar's outline.
  - **Thinking and tool rows.** Requests ask for adaptive thinking with
    summaries, 64,000 tokens at most, and on the Claude API itself the
    desktop's thinking binding (`drop_block`) and server-side fallback
    (claude.md, "The request"). Signed thinking blocks (and redacted ones)
    go back unchanged with the turn's tool calls; one cut off without its
    signature doesn't. The sheet shows each thinking block as a "Thinking…"
    row ("Thought" once it ends) whose tap shows the summary, and each tool
    as a row naming what it acted on ("Looking for something on the page:
    magnetic north"), "…" while it runs and "failed" on an error, whose tap
    shows its input and what it answered (text, at most 4,000 bytes;
    screenshots as a note).
  - **Markdown.** Claude's replies render from Markdown, as the desktop's
    chat does (`ClaudeMarkdown.kt` over `MarkdownParser.kt`, tested in
    `MarkdownParserTest`): headings, paragraphs, lists (nested, numbered),
    quotes, fenced code (scrolls sideways; an unclosed fence while the
    reply streams is code to the end), tables and rules; bold, italic,
    strikethrough, inline code and links (`[text](url)`, `<url>` and bare
    http(s) URLs; only web and mail links). A link opens in a new tab and
    the sheet steps aside. Nothing is read as HTML; the user's own
    messages stay as typed.
  - **Subscription tokens** (claude.md, "Settings"): "Accept the risks of
    subscription tokens" (`compass.claude.accept_token_risks`, off) in the
    sheet's Settings, and under the key field when it holds a token from
    `claude setup-token`. Off, such a key is refused before anything is
    sent (`NeedsTokenRisksAccepted()`); on, it goes as `Authorization:
    Bearer` with the OAuth beta (`ClaudeClient`) and the chat's system
    prompt starts with Claude Code's line (`kOAuthSystemLine`). Claude in
    the sidebar already followed the pref (`ClaudeQuick`). Tried in the
    emulator against the fake server: refused while off; with it on, the
    request's headers and first system block.
  - **Approvals.** A write, a cookie or storage change and a Boost's
    JavaScript wait for the user in a card above the field: Allow, For
    This Chat (that tool until New Chat; not for a Boost's JavaScript) and
    Deny; "N more waiting" when there are several. Stop and New Chat deny
    what waits (`ClaudeBridge::Ask()`, `Answer()`, `DenyAll()`).
  - **Boosts** (boosts.md): the sheet's ⋯ menu has Boosts: "Let Claude
    make Boosts" and the list, each with its switch and ✕. A change Claude
    makes shows as "Saved Boost for <site>" with Undo.
  - Tried in the emulator against the fake server: every file and
    developer tool, the approvals, a CSS Boost applied to the page after a
    reload, a JavaScript one asked first and undone, editing a memory.
- **Boosts** (boosts.md): the desktop's store (`BoostStore`) and injector
  (`BoostInjector`, a component extension's user scripts) run on Android
  too (`//compass/browser/boosts:boosts`, and the patched
  `chrome_browser_main_extra_parts_profiles.cc`, profiles `BUILD.gn` and
  component extension allowlist), and sync with the spaces as on the
  desktop (`compass_spaces_sync_android.cc`). No editor yet: Claude makes
  them, and the Claude sheet's list turns them on and off and deletes
  them.
- **Claude in the sidebar (P12)** (ai-sidebar.md, A7): the desktop's
  services, `LinkFolderNamer`, `TodayTidier` and `ShortTitler`, build for
  Android as they are, over `SpacesAndroid` in place of `SpaceService`
  (`browser/ui/claude/sidebar_spaces.h`, the `claude_sidebar` target), on
  the desktop's `ClaudeQuick`, prompts and prefs. `ClaudeSidebarBridge`
  (one per window, on its regular profile) makes them and passes on what
  they do.
  - **Settings:** the sheet's ⋯ menu has Claude in the Sidebar: each
    feature's switch (off by default, and off until a key is saved) and its
    model (`ClaudeBridge::SetFeature()`, `SetFeatureModel()`; the snapshot's
    `features`).
  - **Names:** a folder's long-press menu (new: folders had none) has
    Rename (the user's name: `SetFolderName(kUser)`, so Claude doesn't name
    it again), and Undo Name while its name is Claude's, else Suggest a
    Name (a folder with entries, not a live one, the switch on). A name
    from Claude sparkles: the folder's icon turns to ✦ and the name fades
    in (`onFolderNamed()`). Link folders this device makes (P11) are named
    on their own at 3, 6 and 12 entries, as on the desktop.
  - **Tidy Today:** "Tidy" before Clear in Today's header, dimmed below 5
    loose entries, "Tidying…" while Claude answers. The result ("Tidied
    into N folders", with Undo, or why not) shows for 8 s: in the sidebar
    when it's open (on a phone it's a sheet, a window over the window's
    toast), else in the toast over the bar (`UndoToast.showMessage()`).
  - **Shorter tab titles:** the snapshot's tab rows carry
    `short_title`, which the row shows; `SpacesAndroid` passes on
    `OnNodeShortTitleChanged()`.
  - **Ask in the command bar:** a question (`LooksLikeQuestion()`, the
    browser's language) gets "Ask Claude" first, with "About this page"
    for a web page (its title and host). Return or a tap asks; the answer
    streams into a card in place of the results; typing goes back to them.
    Continue in Chat (or Return once answered) opens the sheet on a new
    chat that starts with the exchange (`ClaudeBridge::Seed()`).
  - Never in incognito. Tried in the emulator against a fake Claude
    server (each feature's request: titles and hosts only, the feature's
    model).
- **Wide windows (C10).** At 840dp and wider (tablets, unfolded
  foldables, desktop windows), the sidebar is a pane on the left, as on the
  desktop: `Spaces` moves Chrome's coordinator over by its width and puts
  the pane next to it, and follows the window's size. The bar then starts
  with a sidebar button, as on iPad, that puts the pane away and brings it
  back. Narrower, it's the drawer. With a keyboard, the shell takes the desktop's Compass keys
  (Ctrl for Cmd) before Chrome's (`CompassBar.dispatchKeyEvent`, through
  the activity patch): Ctrl+S puts the pane away or opens the drawer,
  Ctrl+T, Ctrl+L and Ctrl+K open the command bar, Ctrl+Shift+E opens
  Claude, Ctrl+Shift+C copies the URL and Ctrl+D pins the tab or unpins
  it, as the desktop's (`SpacesBridge.togglePin()`, the shared
  `TogglePinned()`; in place of Chrome's bookmark). Chrome's other
  shortcuts stay.
- **Multiple windows (C10).** Each window shows a space of its own, as on
  the desktop (`SpacesBridge`, one per window, keeps it; the start page
  follows its window's). The list's active space is the last one a window
  switched to, and new windows start on it. Tabs opened in a window go to
  its space's Today. Opening an entry whose tab is in another window moves
  the tab here with Chrome's own move between windows, so page state
  survives (sidebar.md, "Move on focus"); a moved tab keeps its entry.
- **Passwords in other apps (C6)** (`it.cipi1965.compass.autofill`), as
  the iOS AutoFill extension does: `CompassAutofillService` is an Android
  autofill service. On another app's login form (or a page in another
  browser) it offers "Compass passwords…", which opens the picker
  (`PasswordPickerActivity`): it asks for the screen lock (if there's one),
  starts Compass's browser process if it isn't running, and lists the
  saved passwords (`PasswordsBridge`, over the profile's password store),
  the app's or site's first: the site matching the form's web domain, or
  an app's package words (com.example.app: example). The one picked fills
  the form; only its password crosses to Java. Compass's own pages fill
  through Chrome's autofill. The sidebar's "Passwords in other apps" opens
  Android's setting to choose Compass. Saving from other apps (P10): the
  fill response carries a `SaveInfo` (password, and the username if there
  is one) when Compass can tell whose login it is: a web view's domain
  (`https://<domain>/`) or an app's signing certificate
  (`android://<SHA-512, URL-safe base64>@<package>/`, Chrome's form for app
  logins, affiliation_utils.h). When the user picks Save in Android's
  prompt, `PasswordSaveActivity` starts the browser if needed and
  `PasswordsBridge::Save()` adds the login (replacing one with the same
  site and username). The picker lists an app's own saved logins first.
- **Passwords** (#36). Chromium 159 keeps Android's passwords only in
  Google Play services, through a part of it (the "internal backend") that
  only Google's Chrome has: every other build gets
  `PasswordStoreEmptyBackend`, which saves and fills nothing, and Settings
  says "Google Password Manager: Stopped working on this device". Compass
  keeps them in the login database, as on the desktop:
  - the database and `PasswordStoreBuiltInBackend` build on Android again
    (the password_store/BUILD.gn patch), and the store factories make it
    (`chromium_src/.../password_store_backend_factory.cc`), with the
    affiliation service and its source adapter as the desktop's (the
    profile and account store factory patches). Passwords are encrypted
    with OSCryptAsync's POSIX key, as on Linux without a keyring: the
    app's private storage is what protects them;
  - the browser_prefs.cc patch stops deleting "Login Data" at each profile
    load (Chromium's cleanup of the old database);
  - "Offer to save passwords" and "Sign in automatically" are the
    profile's prefs (`PasswordManagerSettingsServiceImpl`, the settings
    service factory patch), not Play services';
  - sync: the PASSWORDS type runs in full-sync mode with the profile's
    store, as on the desktop (the password_data_type_controller.cc patch:
    Chromium made Android's transport-only, into an account store that
    sync wipes), and needs no Play services version
    (`chromium_src/.../split_stores_and_local_upm.cc`);
  - Settings › Passwords is Compass's (`PasswordsActivity`): the two
    switches, the saved passwords with search, and a login's sheet to copy
    the username, show, copy or change the password (after the screen
    lock, `ScreenLock`, once per visit) or delete it, plus a row to
    Chrome's payment methods and addresses. Chrome's code opens it wherever
    it would open Google Password Manager (`CompassShellHook.showPasswords()`,
    the PasswordManagerHelper patch: the keyboard accessory's "Manage
    passwords", the "Password saved" message), and its Autofill settings
    row is "Passwords", without the warning (the PasswordsPreference
    patch). Passwords from before Chromium 159 are gone: its cleanup
    deleted the database.
- **Extras (C9),** in `it.cipi1965.compass.extras` and the manifest's
  `extra_application_definitions`: a Quick Settings tile (new tab with the
  command bar), widgets (search; Quick Actions: search, Incognito, Claude,
  the sidebar; Today: the active space's first four Today entries, which
  `Spaces` publishes to `TodayWidgetProvider` as they change, so it shows
  them while Compass isn't running; Other Devices: the sync chain's other
  devices' open tabs, which `DevicesWidget` publishes from Chrome's
  `ForeignSessionHelper`; both through `ListWidgetProvider`), a "Pin to
  Compass" share target, and a
  launcher shortcut per space (dynamic, from `Spaces`).
  **App search** (Spotlight's role on iOS): after the spaces, the
  favorites and the shown space's Pinned entries are launcher shortcuts
  too, with their favicons, so the launcher's search finds them; one opens
  its entry (its tab, in its space, `Spaces.openEntry()`). Android caps an
  app's dynamic shortcuts (`getMaxShortcutCountPerActivity()`, usually 15,
  two of them Chrome's), so it's the first dozen or so in the sidebar's
  order; other spaces' Pinned entries aren't in the snapshot and aren't
  listed. They reach the
  shell through `CompassIntents` (its own actions to Chrome's launcher
  alias), which `CompassBar` handles at launch and on new intents.
  Pin to Compass opens the shared link and pins it to the active space,
  then a sheet (`PinPickerUi.kt`, as the iOS share extension's picker)
  moves it to the favorites, another space's pinned tree or one of its
  folders (live folders aside; the snapshot lists each space's
  `pinned_id` and `folders`).
- **The bar floats over the page**, as on iOS: the page runs under the
  capsule, with no strip behind it. It isn't one of Chrome's bottom
  controls, which the page would end above (the renderer's compositor
  clips the viewport to the controls' shown height whatever
  `controlsResizeView` says), but a view at the bottom of Chrome's
  coordinator, kept clear of the system's navigation bar from the window's
  root insets (Chrome's views take the insets before the bar would see
  them). It slides away as the page scrolls down and back as it scrolls up,
  at the top of the page, on another page and on another tab
  (`GestureStateListener.onVerticalScrollDirectionChanged()` on the shown
  tab's WebContents). The bar keeps a layer of no height in Chrome's stack
  (`COMPASS_BAR`), only so the strip Chrome paints under the navigation bar
  (its bottom chin) takes the bar's color. A PDF (Chrome's viewer, a
  native page) doesn't run under it: its edit button and drawing tools sit
  at its bottom, so the page gets a bottom padding as tall as what the bar
  covers (`CompassBar.keepPdfClear()`, issue #30).
  - **Pages that don't scroll** end above the bar instead (`PageBottom`):
    nothing would slide it away from their last row, a video player's
    controls or a chat's field. The bar's layer takes the bar's height while
    it shows, so 100vh, 100dvh and `bottom: 0` all end there, and the page's
    own background shows around the capsule. `CompassBar` asks the page how
    far it scrolls (a script in an isolated world: the scroll height, 0 with
    `overflow: hidden`) as it paints, loads, moves to another URL or changes
    size, and after a touch, since a page can open a player at any time. A
    page that then scrolls by no more than the bar's height counts as one
    that doesn't: it did fit the whole window. A swipe still slides the bar
    away, and the page takes its place; only a page that scrolls by that
    little keeps the bar, or it would come and go. While the keyboard is up
    the page keeps its height, and the keyboard is measured from the page's
    end (`mPageKeyboardInset`, in place of the window's in Chrome's
    `ApplicationViewportInsetTracker`). Pages that scroll run under the bar
    as before, their fixed footers too until the first scroll.
  - **Fullscreen.** A page's fullscreen (a video's) takes the whole window:
    the bar, a wide window's sidebar pane and a split's other pane go until
    it ends (`FullscreenManager`).
  - **The keyboard.** The bar goes while the keyboard is up, as Chrome's own
    bottom toolbar does, and comes back as it closes. It used to float over
    the keyboard, and the bottom safe area counted the keyboard with it
    (399 CSS px in place of 63), though the page had already made room for
    the keyboard: a page with its input at
    `bottom: env(safe-area-inset-bottom)` moved it up twice, to under its
    header. The safe area is 0 meanwhile, as in Chrome.
  - **Safe area.** As in Safari, a page that asks for
    `viewport-fit=cover` gets the bar in its bottom safe area while the
    bar shows: `env(safe-area-inset-bottom)` is how much of the window the
    bar covers, and 0 (or the navigation bar's) while it's slid away, so a
    footer at `bottom: env(safe-area-inset-bottom)` sits above the bar and
    follows it. A page that ends above the bar (above) gets 0: Blink takes
    Chrome's bottom controls off, but not with three-button navigation nor
    on some tablets (`isEdgeToEdgeBottomChinSupportedByDevice()`), so there a
    cover page runs under the bar even when it doesn't scroll, and the safe
    area alone keeps its bottom clear. `CompassBar.pushSafeArea()` hands the value to Chrome's
    `DisplayCutoutController` (`setCompassBottomInset()`, a patch), which
    merges it into what it pushes to Blink (`setDisplayCutoutSafeArea()`).
    Other pages' fixed footers (no `viewport-fit=cover`, or no `env()`) sit
    under the bar while it shows. A page Peek or a little window handed to
    a tab gets the safe area from its next load: the tab never heard the
    page's `viewport-fit`.
  - **Scrolling.** `onVerticalScrollDirectionChanged()` and each scroll's
    start (`onScrollStarted()`'s direction) move the bar. A page Peek
    handed to a tab only has the second: its `GestureListenerManager`
    listens for direction changes on the card's view delegate, which the
    tab replaced. A fling's start isn't used: Chromium reads its direction
    from fields a fling doesn't fill (`gesture_listener_manager.cc`).
  - Tried in the emulator with a `viewport-fit=cover` page whose footer
    uses `env(safe-area-inset-bottom)`: 63 CSS px with the bar, 0 without;
    alerts still show.
- **Tab picker (C4)** (`TabPicker`, `TabPickerUi.kt`), from a swipe up on
  the bar left of the address, as on iOS: the window's tabs as cards in a row over the space's
  tint, least recently shown at the left and the tab on screen centered.
  A tap shows a card's tab, a flick up closes it (Chrome's undo snackbar
  brings it back), a drag down closes the picker; it switches between
  regular and incognito tabs (the glasses, when there are some), and its
  one button opens a new tab. Thumbnails are Chrome's (`TabContentManager`),
  the tab on screen captured as the picker opens.
  Incognito tabs lock with Chrome's own setting ("Lock Incognito tabs when
  you leave", in Privacy and security): its unlock screen comes up
  whenever the window turns to them, from the picker too.
- **The command bar** (`CommandBar`, `CommandBarUi.kt`), as on iOS: a
  sheet in the space's tint with the field ("New tab in <space>", or "Go
  to" with the page's address selected) and cards: the typed address or
  search, the sidebar's entries to switch to (Today's while the field is
  empty), search suggestions and history, from Chrome's
  `AutocompleteController`, and tabs on other devices (command-bar.md:
  sync's open tabs through Chrome's `ForeignSessionHelper`, every word in
  the title, URL or device name, at most six, the most recently active
  device first; one opens as a new Today entry). On a phone it fills the
  screen; on a wide window (the sidebar docked) it's the desktop's
  floating box: a panel in the space's tint, at most 640 dp wide, near the
  top of the page area over the page dimmed at 32%, growing with its
  results down to the keyboard, closed by a tap outside it or Back. It
  comes in fading and growing from 96% and a little above (250 ms, Material's
  emphasized decelerate) as the page dims, and goes quicker the other way
  (150 ms); on a phone it fades and rises 24 dp. The keyboard goes as it
  starts closing, and `CommandBar` hides its view once the animation is over
  (`onClosed()`).
- **History** (`HistoryScreen`, `HistoryUi.kt`), from the page menu, in
  place of Chrome's: as the iOS app's, a search field over the visits
  (Chrome's `BrowsingHistoryBridge`, a page at a time as the list scrolls),
  newest first under Today, Yesterday and their dates; a tap opens one in
  the tab, × removes it, Clear… opens Chrome's Clear Browsing Data.
- **Downloads** (`DownloadsScreen`, `DownloadsUi.kt`), from the page
  menu, in place of Chrome's download home: the profile's downloads from
  Chrome's `OfflineContentProvider` (`OfflineContentAggregatorFactory`),
  newest first, kept up to date while open; those under way show their
  progress with Pause or Resume and ×; a tap opens a finished one, a long
  press deletes it (after asking). Settings opens Chrome's download
  settings.
  - **Files that might be harmful.** Chromium asks "File might be harmful
    – Download anyway?" for an APK and other dangerous types as they
    start; the data keeps coming meanwhile, and until the user answers,
    the download stays under way (a hidden `.pending-` file in Downloads). Upstream, with
    `kMaliciousApkDownloadCheck` off (Chrome turns it on from its servers,
    with Safe Browsing's APK checks Compass doesn't have), Back on the
    prompt cancelled the download and one whose tab was gone was removed
    without asking, while the notification sat at 100%. Compass always
    takes the feature's way for the prompt alone (`DangerousDownloadDialogBridge`,
    `dangerous_download_dialog_bridge.cc` and `download_controller.cc`
    patches): the prompt waits for a window, comes back each time one
    resumes until answered, and only Cancel (or ×) discards the download.
    It's app-modal, as with the feature (`DangerousDownloadDialog` patch):
    upstream's tab-modal one is drawn in the window's views, and the
    Downloads screen, opened over them by the notification's tap, hid it
    while it still counted as shown, so Review did nothing (issue #28).
    Its notification says "Waiting for your OK · Tap to review", without
    Pause or progress (`SystemDownloadNotifier`,
    `DownloadNotificationService` and `DownloadNotificationFactory`
    patches; the text from `CompassShellHook.downloadAwaitingOkText()`);
    a tap opens Compass's Downloads screen, with the prompt over it. Where
    Chrome's code would open its download home (that tap, a download that
    can't be opened), `DownloadUtils.showDownloadManager()` asks
    `CompassShellHook.showDownloads()` first (patch), which sends
    `CompassIntents.ACTION_DOWNLOADS` to the window; Incognito's keep
    Chrome's, as Compass's screen lists no Incognito downloads. The Downloads
    screen shows such a download as waiting, with Review (or a tap on it),
    which shows the prompt again (`DangerousDownloadDialogBridge.review()`),
    and ×; while its data still comes in, with how much and a progress bar
    ("Waiting for your OK · 20 MB of 60 MB"). Finished downloads go to the shared Downloads folder through
    MediaStore, as upstream; the app's private folder Chromium reports
    is only where it starts.
- **The start page** (`StartPage`, `StartPageUi.kt`) replaces Chrome's new
  tab page (`NativePageFactory` patch): as the iOS app's empty page, the
  space's tint; for an incognito tab, a dark page with what incognito
  keeps. As on the
  desktop's empty tab, a tab on it has no sidebar entry until it goes
  somewhere (`SpacesAndroid`).
- **Look.** The shell has the iOS app's layout (ios.md) in Material You's
  style (`CompassStyle.kt`): the dynamic color scheme (`CompassTheme`),
  tonal surfaces and Material 3 shapes and components (list items, tonal
  buttons, menus with leading icons, a snackbar for undo, a FAB), with the
  space's tint behind the sidebar, the picker and the start page
  (`spaceTint`) and site icons from Chrome's favicon database (`Favicons`,
  `SiteIcon`). `CompassTheme` provides `onSurface` as the content color:
  the shell draws its own backgrounds rather than sitting in a `Surface`,
  where text without a color of its own would be black.
  Components shared across Compass's apps come from Compass UI's Compose
  kit (`third_party/compass_ui/android`, compiled into `:java` from its
  sources): `SwitchRow` for every on/off setting, the cards (`CardGroup`,
  `CardSection`, `CardRow`, and `ListIcon` under `MenuIcon`), the bottom
  sheet (`ModalSheet` under `CompassSheet`, which passes Material's modal
  insets), and `PageHeader` for full-screen pages' bars (`CompassPageHeader` passes Compass's back arrow
  and its spoken label, `compass_back`).
  - **Space themes** (spaces.md, "Gradients", "Intensity and grain",
    "Theme editor"; the iOS app's `SpaceTheme`, ported in `SpaceTheme.kt`):
    the snapshot carries each space's `colors` (the color, then the
    gradient), `intensity`, `grain` and `appearance`
    (`SpacesAndroid::Snapshot()`), and `SpacesBridge::SetSpaceTheme()` sets
    them all. `SpaceThemed()` puts the tint on the backdrop of the theme's
    mode (automatic follows the system unless the tint decides) and picks
    the text's mode by contrast, as the desktop's `GetTintColorMode()` and
    `GetTintTextMode()`; `spaceTint()` paints the three stops from the top
    left to the bottom right at the intensity's opacity, with the desktop's
    grain tile over them (overlay), fading over 280 ms. The sidebar (sheet
    and pane), the start page, the tab picker and the command bar use them.
    Above the default intensity, Material's `primary`, `onSurfaceVariant`
    and outlines move toward the text's color in proportion (all the way at
    full opacity): Material made them for its own surfaces, and on a strong
    tint secondary text fell to about 2:1.
  - **The theme editor** (`ThemeEditorUi.kt`, from the space's ⋯ menu,
    after iOS's `ThemeEditor`): a full-height sheet in the theme being
    edited, with the mode (automatic, light, dark), the pad (hue round the
    center, saturation out; the big dot is the color and takes the
    gradient along), − and + for one to three colors, the palette and a
    lightness slider (with the pad, any color: Android has no system color
    picker), the gradients (`SpaceTheme.PRESETS`), intensity and grain, and
    the space's icon. What changes goes to the space at most every 50 ms
    and when the sheet closes.
  - **Space icons** (spaces.md, "Space icons"): the theme editor's Icon
    card (`SpaceIconChooser`, `SpaceIconUi.kt`) has no icon (the initial),
    the quick glyphs (the first 28, the old symbols), the glyph button and
    the emoji button; onboarding's space step has the same quick row and
    glyph button. The glyph button shows a grid, or the space's glyph when
    it isn't a quick one (then marked, its description "More symbols, " and
    the glyph's label), and opens the glyph picker
    (`SpaceGlyphPickerSheet`): a title, a search field and all 304 glyphs
    in their categories' sections (headings), scrolled to the chosen one,
    which is marked in the accent; each tile's description is its label.
    The search (`SpaceGlyphSearch`) wants every typed word to start a word
    of the glyph's label in the current language or in English, its name
    or its category's label (either language), ignoring case and accents;
    results stay in their sections, "No symbols found" when none. The emoji
    button opens the emoji picker (`EmojiPickerSheet`): a search field,
    the groups as tabs and the group's emoji or the search's results, by
    the desktop's rules (`EmojiData.search()`), an emoji typed or pasted
    being the only one. Picking sets the icon at once
    (`SpacesBridge::SetSpaceIcon()`, saved and synced as
    `symbol:<name>`). The glyphs are Solar Linear
    (`res_symbols/drawable/compass_space_<name>.xml`, white, 24 dp, tinted)
    and `SpaceSymbols.kt` (`CATEGORIES`, `ALL`, `find()`; labels in the
    locale's language), both written by `tools/solar_icons.py
    generate --only android.json` from `ui/space_glyphs/space_glyphs.json`
    (icons.md); never edit them by hand. A name this version doesn't know
    shows the initial. The emoji are Compass UI's
    `generated/android/raw/compass_emoji_data.txt`, which its
    `tools/update_emoji_data.py` writes with the web kit's `emoji_data.ts`. The sidebar's switcher, Peek's spaces and Sites in
    Spaces' rules draw them (`SpaceGlyph`). Tests: `EmojiDataTest`,
    `SpaceGlyphSearchTest`.
  - Icons are Solar's (docs/design/icons.md): Linear, and Bold where an
    icon shows a filled or active state (the `_fill` drawables). They're
    the `compass_sym_*` vector drawables in `android/res_symbols/drawable`,
    written by `tools/solar_icons.py` from `ui/solar_icons/android.json`
    (white, 24 dp, tinted by Compose's `Icon`, the widgets' `android:tint`
    and the notification); to add one, add it to the map, run
    `solar_icons.py update --only android.json` and list it in BUILD.gn's
    `symbols_resources`. The space glyphs (`compass_space_*`) are Solar
    too (above, "Space icons"); nothing on Android is Material Symbols any
    more (`android/material_symbols.md`).
  - **The bar** (`CompassBarUi.kt`) is the iOS app's: the sidebar, back,
    forward, the address (the site's icon and host), + and ⋯ in a floating
    capsule. The sidebar button opens the sidebar on a phone (issue #30:
    its swipe alone went unseen) and puts a wide window's pane away or
    brings it back. Settings → Sidebar Button (`SidebarButton`, on by
    default) takes the phone's away, for the swipe alone, as before; iOS
    has the same setting.
    Swiping up on it opens, by where the finger starts, the tab picker
    (left of the address), the sidebar (on it) or the command bar (right
    of it); a sideways swipe goes to the next or previous tab. A long press
    on the address has Reload, Copy URL, Share, Find on Page and the
    desktop or mobile site; one on + a new incognito tab.
  - **The page menu** (`PageMenu`, `PageMenuUi.kt`), from ⋯, replaces
    Chrome's app menu: the address with back, forward, copy and reload;
    Find, Ask Claude, Pin and Share; Downloads and History; the window's
    extensions; Site Settings and Settings. Its actions are the bar's or
    Chrome's own (`onMenuOrKeyboardAction` with its menu item IDs).
  - **Find on page** (`FindBar`, `FindBarUi.kt`) is Compass's: a floating
    capsule over the keyboard with the text, "2 of 7", the previous and
    next match and Done, over Chrome's `FindInPageBridge`. Chrome's find
    bar is part of the toolbar the shell hides.
  - **Undo closing**: tabs closed from the sidebar, the picker or Today's
    Clear show a Material snackbar over the bar ("Closed “Title”", Undo;
    four seconds, or a flick down) instead of Chrome's
    (`UndoToast`, `UndoToastUi.kt`): a closure the tab model holds pending
    shows it, Undo cancels the closure and its end commits it; the
    `UndoBarController` patch keeps Chrome's snackbar away.
    A Today tab brought back gets its entry back from the archive (P1).
  - **Settings** (`CompassSettings`, `CompassSettingsUi.kt`), from the
    sidebar's gear (at the top, beside the space's ⋯, since #35; iOS the
    same) and the page menu, a Material settings screen. It
    moves on Material's shared axis X (30 dp and a fade, 300 ms): in from
    the trailing edge and back out there, and each of its pages forward
    from the list and back to it, over an opaque surface; the list keeps
    its scroll (`SettingsHost`), and the view goes once it has closed
    (`onClosed()`). Sync, then the Chrome settings pages
    Compass keeps, each opened at its page (passwords, clear browsing data,
    site settings, privacy, …), and Passwords in Other Apps, Claude and
    Extensions. Search Engine is Compass's own page (P8): the engines
    Chrome offers (`TemplateUrlService`: its prepopulated ones, and the
    default if it's another), the default checked; a tap makes one the
    default (`setSearchEngine()`), unless policy set it. Privacy and
    Security is Compass's own page too (no Safe Browsing, which does nothing
    on Android: docs/design/privacy.md): switches for blocking
    third-party cookies (`profile.cookie_controls_mode`: block third-party,
    or Chrome's default of Incognito only), always using secure connections,
    preloading pages (`PreloadPagesSettingsBridge`: standard or none) and
    Do Not Track; what policy sets is shown but can't be changed. Clear
    Browsing Data and More Privacy Settings open Chrome's pages. Site
    Settings is Compass's own as well: each permission's default for every
    site (location, camera, microphone, notifications, pop-ups, automatic
    downloads, sound, JavaScript; `WebsitePreferenceBridge`'s categories:
    on asks first or allows, off blocks), and All Sites and Exceptions on
    Chrome's page.
  - **Default Browser**, the first row of Browsing, says whether Compass
    is Android's browser app (`RoleManager.ROLE_BROWSER`) and asks for it
    with Android's own dialog (`createRequestRoleIntent()`, as Chrome's
    `DefaultBrowserPromoManager`). When Compass already is the browser app,
    the row opens Android's Default apps settings
    (`ACTION_MANAGE_DEFAULT_APPS_SETTINGS`) instead, to pick another; so
    does an answer in under half a second, which isn't the user's (a
    dialog Android didn't show, after "Don't ask again" on versions that
    honor it; Android 16 in the emulator showed the dialog again). The row
    reads the role again when the window comes back. Tried in the
    emulator: set, cancelled, and already set. Chrome's own startup promo (from the third
    launch, `TabbedRootUiCoordinator`) is upstream's and may still show.
- **Branding so far.** The app is "Compass" with its own launcher icon (an
  adaptive icon from the glyph, `android/res/`, overlaying Chrome's
  `ic_launcher`), and there's no first-run experience.
- **The shell.** `CompassActivity` keeps Chrome's browser machinery: native
  start-up, Profile, the TabModel, the compositor, downloads, permissions,
  autofill, payments and Custom Tabs. Chrome's toolbar and tab switcher are
  replaced with a Compose UI in a `ComposeView`. Milestone C1 settles where
  exactly the shell plugs in. The first candidate is an activity derived
  from ChromeActivity with its own layout.
- **Bridges.** Kotlin sees the C++ models through jni_zero.
  - Spaces and the sidebar tree come up as `StateFlow`s, and user actions
    go down as calls. The Android UI therefore runs on the desktop's model
    rules: `SpaceModel::CanMove`, UniquePosition, client tags, Today and
    auto-archive.
  - Pairing, sync status and Claude get bridges of their own.
- **Versions.** Compose and AndroidX are the versions Chromium pins
  (`third_party/androidx/bill_of_materials.json`); they move with Chromium
  updates.

## Features

| iOS (ios.md) | Android |
|---|---|
| Floating bottom bar, collapses on scroll, swipe between tabs | A Compose bottom bar on Chromium's browser-controls offsets; a horizontal swipe on the bar switches tabs |
| Tab picker, command bar | A Compose grid; an M3 search bar over Chromium's omnibox suggestions, history, spaces and "Tabs on <device>" |
| Sidebar: spaces, favorites, pinned tree, Today, archive | A Compose drawer on phones and a permanent pane on tablets (window size classes), fed by the SpaceModel bridge |
| Space themes and editor | A Compose editor (`ThemeEditorUi.kt`) with the mode, pad, palette, gradients, intensity and grain; the theme tints the sidebar, the picker and the start page and picks their light or dark mode |
| Undo closing, incognito lock | Chromium's TabModel undo, shown as a snackbar; the incognito profile behind a BiometricPrompt lock |
| Passwords and the AutoFill extension | Chromium's password manager over the login database ("Passwords" above) on the PASSWORDS sync type, plus its Android Autofill and Credential Manager integration for other apps |
| History, sessions, devices, sent tabs | Chromium's own sync types against `server/`; sent tabs arrive by FCM |
| Web extensions | Chromium's desktop-Android extensions, with installs from the Chrome Web Store |
| Content blocking | The desktop's ad blocker (docs/design/ad-blocker.md): Settings › Ad Blocker and the Site sheet's switch; extensions too |
| Downloads, PiP, find, desktop site, multiple windows | Chromium's own |
| Widgets, Control Center control, quick actions, share sheet | App widgets, a Quick Settings tile, dynamic shortcuts per space, and a share target that pins to a space |
| Claude | A Compose bottom sheet over the shared C++ agent; tools from `common/claude/tools.json`, whose `platforms` gains `"android"` |
| Pairing: QR code, code, recovery code | A Compose flow over the desktop's pairing code (side B) |
| What's New after an update: the sidebar's card and the sheet | The same in Compose (`WhatsNewUi.kt`), the version from the Play versionCode (docs/design/whats-new.md, "Android") |

## Extensions

Upstream Chromium is bringing extensions to desktop-class Android devices.
The GN arg `is_desktop_android` turns on `enable_desktop_android_extensions`,
and code ported so far is guarded by `enable_extensions_core`
(`extensions/buildflags/buildflags.gni`). Compass builds with it on
(`config/args/android.gn`). `enable_desktop_android_extensions` alone
doesn't build: the extensions code also needs what `is_desktop_android`
brings, such as the WebUI new tab page.

The first targets are installs from the Chrome Web Store, 1Password and
uBlock. Gaps upstream hasn't filled yet get `//compass` code or small
guarded patches.

Upstream's extensions UI (the puzzle menu, pinned actions, popups) is part
of Chrome's tablet toolbar, which Compass replaces. Compass has its own
extensions sheet instead (`Extensions`, `ExtensionsUi.kt`), opened from the
menu's extensions item: it lists the window's extension actions through
upstream's `ExtensionsToolbarBridge`, runs one on a tap, and shows its popup
with Chrome's `ExtensionActionPopup` anchored to Compass's bar. It also
links to chrome://extensions and the Chrome Web Store. Its bridge's native
side is registered on the window, which `ChromeActivity.onDestroy()`
destroys before its `DestroyObserver`s run, so the sheet is a task feature
of the window (`ChromeAndroidTaskFeature`) and drops the bridge when the
task removes it, as upstream's `ExtensionsToolbarCoordinatorImpl` does;
destroying a window otherwise crashed (a `CHECK` in `~UnownedUserDataHost`),
as when Android trims a window hidden from Recents. There is one actions
model per window, so under the shell Chrome doesn't make its own
(`ToolbarManager` patch). `compass_apk` needs `is_desktop_android`.

`is_desktop_android` also brings upstream's desktop-Android feature
defaults (`ChromeBrowserFieldTrials::RegisterFeatureOverrides()`), made
for Android PCs. One block of them forced ANGLE on Vulkan
(`kDefaultANGLEVulkan`, `kVulkanFromANGLE`, `kSkipVulkanBlocklist`); the
browser hands it to the GPU process as a command-line override, which
skips ui/gl's driver checks (`IsDefaultANGLEVulkan()`). On a Poco F3
(Adreno 650, a 2021 Vulkan 1.1 driver) ANGLE then had no GLES 3 context,
the GPU process quit and the browser with it, at every launch (#17). The
field trials patch drops those three, so phones draw as in Chrome: ANGLE
on the device's GLES driver, with the Vulkan blocklist.

A popup is a card apart from the page: rounded, 12dp off the window's edges
and 8dp off the bar. Its page lays itself out within that space: upstream
lets a popup's page grow to 800x600dp and then cuts the window to the
screen, which on a phone hid half of a wide popup like 1Password's. The
popup gives its page the window's width and the larger side of the bar,
less the margins, as the most it may take (`ExtensionActionPopupContents`'s
`setMaxSize()`). The card's corners clip the page, so it draws into a
TextureView rather than a SurfaceView.

**Unlock with biometrics** (`ExtensionUnlock`), as iOS's Face ID unlock
(docs/design/ios.md, "Web extensions"): desktop 1Password unlocks with its
desktop app's biometrics over native messaging, which nothing offers on a
phone. The same script as iOS's watches the extension's pages (its popup,
and its pages in the shown tab) for a visible password field. It runs in an
isolated world of the page (`ExtensionUnlockBridge`, only on
`chrome-extension://` pages), which can't post to the browser, so the
browser asks it for news every 400 ms while such a page is shown. After the
user types the password and the field goes away, Compass offers "Unlock
<name> with biometrics?". The password is sealed with the public half of a
new RSA key pair in the Android Keystore whose private half needs a strong
biometric for each use and is dropped when a fingerprint or face is added
(sealing needs no prompt, as iOS's Keychain write needs no Face ID); the
sealed bytes are in the app's preferences. When the field shows up again,
the biometric prompt opens the password and the script types it in and
submits it as iOS does (Enter, then the button beside the field, then the
form). If the field is still there 10 s later, the password is forgotten
and a dialog says so. "Not now" stops the offers for that extension. The
extensions sheet shows "Unlocks with your fingerprint or face" and a
"Forget password" button; removing (or turning off) the extension forgets
it too. Needs Android 11 (strong-biometric keys).

The Web Store offers installs only to a desktop browser, so the shell gives
chromewebstore.google.com a "Desktop site" exception the first time it runs
(`Extensions`); the user can change it in site settings. The install prompt
is a tab-modal dialog, like a page's `alert()`: Chrome shows those only
while its browser controls are fully shown, and under the shell the
controls that count are the bottom ones, where Compass's bar is
(`ChromeTabModalPresenter` patch).

## Sync and push

- **Sync.** Sync is the desktop's, unchanged (sync.md). The Android client
  reports `OS_TYPE_ANDROID` and its form factor through Chromium's own
  DeviceInfo code.
- **Removing a device.** The sync screen's device list (`SyncScreenUi.kt`)
  has Remove on every row but this device's, behind an `AlertDialog`
  ("Remove <name>?", Remove / Cancel; its text points to Reset sync on a
  computer, the screen having none), with errors under the list. It calls
  `SyncBridge.removeDevice(guid)`, over the desktop's
  `CompassSyncService::RemoveDevice()`; the snapshot carries each device's
  `guid`, `removing` and `remove_error`. A device removed elsewhere has
  `removed` in the snapshot and shows the service's message with only
  "Leave the chain". A push registration answered with the removed-device
  403 reports it too. See sync.md, "Removing a device".
- **Push.** `server/push` gains an FCM sender (`fcm.go`, FCM HTTP v1 with a
  service account) next to the APNs one.
  - Registration takes `platform: "apns" | "fcm"`, with APNs as the default
    so current iOS clients keep working.
  - The client is `CompassPushAndroid` (`browser/sync`), started with the
    sync notifier. It gets an FCM token for Compass's Firebase project (its
    sender ID) through Chromium's own Instance ID driver, which uses Play
    services, so no Firebase library is added. It registers the token as
    iOS registers its APNs token (`POST <server>/compass/push`,
    `platform: "fcm"`), and a wake-up (a message to its Instance ID app)
    refreshes SEND_TAB_TO_SELF. Chrome's send-tab-to-self then shows the
    tab's notification. A device that leaves the chain removes its
    registration (`DELETE <server>/compass/push`), as iOS does.
  - The message carries nothing but `type: "send-tab"`: the tab comes by
    sync, encrypted, as on iOS (send-tab.md).
  - The server needs the project's service account key
    (`COMPASS_SYNC_FCM_CREDENTIALS`); it lives with the server's
    configuration, never in this repository.
- **Company sign-in** (sync.md, "Company sign-in (OIDC)"). The C++ is the
  desktop's (`CompassSyncService`, `LoginClient`). The sync screen
  (`SyncScreenUi.kt`, `SyncScreenState.kt`) shows the `login_required`
  state with "Sign in to <provider>", the code while a sign-in runs (Open
  the page, Cancel), and "Signed in as name (email)". The service doesn't
  open tabs on Android: `SyncBridge` (native) opens the server's page
  through the Java `SyncBridge.LoginPages` of the screen that started the
  sign-in (`SyncScreen.open()`, a new tab over the screen), once per page,
  and closes it when the sign-in ends if it still shows the server's
  origin, then shows the sync screen again.
- **A free server on Cloudflare** (sync.md, "A free server on Cloudflare",
  "Updating a server", "Push on a Cloudflare server", "Inviting friends").
  The C++ is the desktop's: `CompassSyncService`'s `StartOnCloudflare()`,
  `StartOnCloudflareSignIn()`, `GetServerUpdate()` and `UpdateServer()` run
  on Android too, with `CloudflareDeployer`, `CloudflareOAuth` and
  `AccessClient`.
  - *The server's script.* Android ships no sidebar pak, so the bundled
    Worker (`server/cloudflare/dist/compass-sync.{js,version}`) goes in
    chrome://easel's pak there, the Compass pak Android has
    (`resources/easel/BUILD.gn`, an Android-only `build_sync_worker_grdp`
    under the same `sync_worker/` paths); the service reads it from
    `kCompassEaselResources` on Android and `kCompassSidebarResources` on
    the desktop.
  - *Sign in with Cloudflare.* As on the desktop, `CloudflareSignIn` opens
    Cloudflare's consent page in a regular Compass tab, watches that tab's
    navigations for the redirect to `https://compassbrowser.org/oauth/cloudflare`
    (it never loads), checks its state and trades the code (PKCE) for a
    token, then closes the tab. On Android the tab comes from the
    profile's tab model (`TabModelList`, the window on screen first,
    `TabModel::OpenTab()`) and closes with `TabModel::CloseTab()`. Not a
    Custom Tab, which can't hand an https redirect back without App Links,
    and not a WebView, which would share no sign-in with the browser.
    `SyncStatus::cloudflare_sign_in` is true while the tab is open (and
    the code is being traded); `SyncBridge` tells the Java screen that
    started it (`SyncBridge.LoginPages.cloudflareSignIn()`), which steps
    aside for the tab and comes back when it closes, signed in or not.
    "Update with Cloudflare" signs in the same way. Pasting an API token
    (Use an API token instead) skips the tab.
  - *The sync screen.* When sync is off, under Start a new chain: "I have an
    invite" (Invite link, Join and start sync) and "No server? Set up a free
    one on Cloudflare" (the Phone notifications switch, on by default and
    passed as `push_relay`; Sign in with Cloudflare; Use an API token
    instead, with a button opening Cloudflare's API Tokens page in a tab).
    The setup's progress (`server_setup`) shows under it, the buttons off
    meanwhile, and a new chain's words follow as for Start a new chain.
    When sync is on and the chain owns the server's access list, "People
    on your server": the update card ("A newer version of your server is
    ready.", what it adds, Update with Cloudflare or a token), friends
    (Remove, behind an `AlertDialog`) and open invites (Revoke), the Phone
    notifications switch (only on a server that has the setting and a
    relay), Invite a friend (a name; Make an invite link; the link with
    Share and Copy link). The wording is the desktop page's
    (`sync_page.{html,ts}`).
  - *The bridge.* `SyncBridge` asks for the people (then for an update)
    once per server when sync comes on, again each time the screen opens
    and after each change, and keeps them in the snapshot (`people`,
    `server_update`, `invite_link`, `people_error`, `people_busy`,
    `update_error`); the push switch moves at once and settles on the
    server's answer.

- **Sharing** (sync.md, "Rooms: clients"). The desktop's `RoomService`
  runs on Android too (created with the COMPASS_SPACES holder,
  `compass_spaces_sync_android.cc`). `RoomsBridge`
  (`browser/android/rooms_bridge.*`, `RoomsBridge.java`) gives the shell JSON
  answers, slow ones through a request ID. `ShareSheet` (`ShareSheet.java`,
  `ShareSheetUi.kt`) is the share sheet (Start sharing; the invite link's
  role, expiry and uses, copied to the clipboard; Invite by email on company
  sign-in servers; People with role menus and Remove; open links with
  Revoke; Your name for sharing; Leave or Delete for everyone) and the join
  screen (what, server, the space to put it in, Join). The sidebar offers
  Share… on a pinned folder, Share Easel… on an easel tab, Share Space… in
  the space's ⋯ menu, shows a badge on shared rows and the banners of items
  this profile lost (`SidebarState.shared`, `roomNotices`). Invite links
  open `JoinRoomActivity` (VIEW intents for `https://compassbrowser.org/join`,
  not autoVerify, and `compass://join`), which hands the link to the shell
  (`CompassIntents.ACTION_JOIN_ROOM`).

## Building

- **Checkout.** A checkout builds both desktop and Android once `.gclient`
  says `target_os = ['mac', 'android']`. Android builds go in
  `out/<Config>-android-arm64`.
- **Host.** Chromium supports Android builds only on Linux. Compass also
  builds them on Apple silicon Macs: building.md, "Android from a Mac".
- **Configs.**
  - `portable` (non-component release, no symbols) makes test APKs.
  - `release` (`is_official_build`) makes the Play bundle and the GitHub
    APK.
  - Test APKs are large, about 500 MB unstripped. Release builds are far
    smaller.
- **Desktop-only code.** Patches that add `//compass/browser/*` to targets
  Android also builds gate it with `if (!is_android)`, and their C++ hooks
  with `#if !BUILDFLAG(IS_ANDROID)`. Inside `//compass`, a BUILD file that
  Android loads keeps its desktop targets under `if (!is_android)`, because
  GN resolves every target of a file it loads. Each milestone ungates what
  it brings to Android. Today Android gets `components/sync`, the protocol,
  strings, `common`, `browser:url_handler`, `browser:feature_overrides`,
  `browser/prefs` and `browser/updates:hooks`.
- **Strings.** The shell's text is in `res_strings/values/strings.xml`
  (English) and `res_strings/values-<lang>/strings.xml` (`it`, `es`, `fr`,
  `pt` for Brazilian Portuguese, `zh-rCN` for Simplified Chinese and
  `zh-rTW` for Traditional Chinese), in the
  `:strings_resources` target (`res/` can't hold them: a resource directory
  belongs to one target, and `res/` is `:icon_resources`'s). Every name
  starts with `compass_` so it can't override an upstream string. Chrome's
  APK template keeps the locales in `platform_pak_locales`
  (`aapt_locale_allowlist`), so a `values-<lang>` directory, listed in
  `android/BUILD.gn`, is all a new language needs. `:base_java` has resources too (`resources_package
  it.cipi1965.compass`) for the autofill service's label. Text that comes
  from shared C++ over JNI (sync, sharing, Claude, ad blocker errors) is
  localized on the C++ side, not here. Sentences that name a kind
  of thing (space, folder, easel) are whole strings per kind, since Italian
  agrees articles and adjectives with the noun's gender.
- **Signing.** The upload keystore, the Play service account and the FCM
  service account are kept out of the repository. Play holds the app
  signing key (Play App Signing); the build is signed with the upload key
  (building.md, "Android releases (Google Play)").

## Milestones

| # | Scope | State |
|---|---|---|
| C0 | Tooling: `--cpu android-arm64`, `config/args/android.gn`, the Mac-host patches and fix-ups, and a stock Chromium build from the Compass checkout with every patch applied; desktop-only code gated off | Done |
| C1 | The app and the shell spike: `//compass/android:compass_apk` (package, name, icon) and `CompassActivity`, with a Compose bottom bar over Chrome's tabs and compositor | Done; the shell lives in Chrome's tabbed activity (`CompassShell`) rather than an activity of its own |
| C2 | SpaceModel bridge; sync joins a chain from a debug pairing screen | Done |
| C3 | Sidebar, spaces, favorites, pinned tree, Today and archive in Compose | Done |
| C4 | Bottom-bar gestures, tab picker, command bar, theme editor, undo closing, incognito lock | Done (the bar scrolls away, a swipe on its address switches tabs; incognito lock and undo are Chrome's) |
| C5 | Pairing UI (QR code, code, recovery code), profiles, and Settings sections for Compass | Done: pairing by code, recovery code and QR code (from the camera); profiles (P7); Compass's own Settings screens (P8) |
| C6 | Passwords and Autofill for other apps, history, sessions, devices; sent tabs over FCM (`server/push/fcm.go`) | Done; other apps fill but can't save into Compass |
| C7 | Extensions: Web Store installs, 1Password, uBlock, and the desktop's extension list | Web Store installs, the extensions sheet and biometric unlock (`ExtensionUnlock`) done; uBlock Origin Lite and 1Password's popup tested |
| C8 | Claude: chat sheet, page tools, browser tools | Done (page tools; the desktop's browser tools over the sidebar); not yet tried with a real key |
| C9 | Widgets, Quick Settings tile, shortcuts, share target | Done |
| C10 | Tablets and foldables, keyboard shortcuts, multiple windows | Done |
| C11 | Release pipeline: official build, Play testing tracks, APK on the GitHub release | Working on it: the app bundle (`compass_bundle`), versionCodes from the release version, `compass play upload` to a track, and the listing and App content drafts in `android/play/` (building.md, "Android releases (Google Play)"); on internal testing since 2026-11-18, closed testing in Google's review; `compass release publish-android` signs the release APK with the release key and puts it on the version's GitHub prerelease and in the update feeds: that APK updates itself, the Play bundle never does (updates.md, "Android: the GitHub APK"). `compass play upload` (internal testing by default, `--track production` for the store) and `compass play status` run as a service account since 2026-11-18 (building.md, "Android releases") |

## Parity with iOS

What the iOS app (ios.md) does that Android doesn't yet, in the order
planned. The first group is mostly shell work; splits are the large
piece left.

| # | Scope | Notes |
|---|---|---|
| P1 | Archive | **Done** (above, "The archive"). Closing a Today entry sends it to the space's archive; "Archive" in the sidebar's long-press menu; an archive view from the space menu (sidebar.md's rules, as on the desktop) |
| P2 | Pinned URL | **Done** (above, "Pinned URL"). "Use This Page as Pinned URL" and "Back to Pinned URL" for a pinned tab or favorite; closing one goes back to its pinned URL |
| P3 | On Launch | **Done** (above, "On Launch"). Settings → On Launch: Sidebar (default) or Last Tab; the last shown tab and space are kept as they change, and a launch opens on the last space |
| P4 | Tab picker gesture | **Done** (C4: `CompassBarUi.kt`, "The bar"; the picker opens when the swipe ends rather than following the finger). Swiping up on the bar left of the address pill opens the tab picker, as on iOS (pill: sidebar; right: command bar) |
| P5 | Sidebar drag and drop | **Done**, within the shown space and into the favorites (above, "Drag and drop"); onto other spaces through the menu. Reorder entries and move them between folders, Pinned and Today, and onto other spaces |
| P6 | Splits | **Done** (above, "Splits"). "Split With…" and "Add to Split…" in the long-press menu; a split of two shows both panes (stacked, side by side in landscape) with a handle to resize them, three or four one pane at a time under a pane picker; panes drag to reorder |
| P7 | Profiles | **Done** (above, "Profiles", phases 1–3). Every profile of the chain synced in its own account, as iOS M8 and the desktop do; their spaces in one sidebar, favorites per profile |
| P8 | Compass settings | **Done** (above, "Settings"): search engine, privacy, site settings; a site's own exceptions and the rest on Chrome's pages. Compass's own Settings screens for what's still Chrome's: search engine, privacy, site settings; Chrome's screens stay for the rest |
| P9 | System extras | The share target picks a space and folder (done, above, "Extras"). Today, Quick Actions and Other Devices widgets (done, above); app search for favorites and Pinned entries (done, above, "Extras": launcher shortcuts, the first dozen or so); a space per Do Not Disturb mode or work profile if Android allows it (the Focus filter's role) |
| P10 | Passwords from other apps | **Done** (above, "Passwords in other apps"). Other apps' logins save into Compass (Autofill's save request), not only fill |
| P11 | Link folders | **Done** (above, "Link folders"). A link opened in the background gathers with its page in a Today folder, by the desktop's rules (sidebar.md, "Link folders"; ios.md, "Link folders") |
| P12 | Claude in the sidebar | **Done** (above, "Claude in the sidebar"). Names for link folders (automatic, Suggest a Name and Undo Name), Tidy Today, shorter tab titles, Ask in the command bar (ai-sidebar.md, A2–A5; ios.md) |
| P13 | Links routed to spaces | **Done** (above, "Links routed to spaces"). A web link from another app on a domain with a rule opens as a new Today tab of the rule's space; **Always Open <domain> in ›** in the little window's ⌄ menu; Settings → Sites in Spaces (link-routing.md; ios.md, "Links routed to spaces") |
| P14 | Peek | **Done** (above, "Peek"). Long-press a link to look at it in a card over the page without opening a tab; a pinned tab's links peek; Open keeps the page (peek.md; ios.md, "Peek") |
| P15 | Little windows | **Done** (above, "Little windows"). With Compass as the default browser, a web link from another app opens in Peek's card over what the window shows, not among the tabs (little-window.md; ios.md, "Little windows") |
| P16 | Reader mode | **Done** (above, "Reader mode"). The desktop's Reader on the shared package (`common/reader/`) for a page that reads as an article (reader-mode.md; ios.md, "Reader mode") |
| P17 | Auto picture-in-picture | **Tab switches done** (above, "Auto picture-in-picture"): leaving a tab whose video plays with sound shows it in picture-in-picture, and coming back puts it back; Site Settings turns it off. Not yet: leaving the app, which Android blocks as it's started (a background activity launch) |

Profiles, still the last used profile's (above, "Profiles in Chrome's own
code"): a downloaded file opened in a tab, and the downloads page from a
notification, open in the last used window; Android's "Manage space", the
bookmarks widget, Custom Tabs' warm-up and voice search use the last used
profile; other profiles' interrupted downloads don't resume by themselves
after a restart; profiles share the FCM token of app IDs they all use.
Tried on the emulator (2026-12-01) with a two-profile chain from a headless
desktop and a local server: a tab sent to the second profile opens in its
window (not the window in front); its downloads show notifications whose
Pause acts; an encrypted push and one without a payload to the second
profile both show, the subscription stays, and tapping one opens its page in
the second profile's window. Not tried: notification taps for sent tabs
(the local server sends no FCM), the site settings button, passwords in other
apps with two profiles.

Chrome's look is restyled where it showed most: the link menu and page
info are Compass's, and messages and tab-modal dialogs sit at the bottom
with the bar (above, "The link menu", "The Site sheet", "Messages",
"Dialogs"). Still Chrome's: its settings pages (re-themed), the keyboard's
password and address bar above it, and app-modal dialogs.

Peek and little windows, not yet: the opener for a link
the card opens in a tab (it opens from its URL), and other profiles' spaces in
Open in <space>'s menu. A pinned tab's links that Chrome sends as a
navigation in a new tab (not a new WebContents) still open tabs. Chrome's own top toolbar also
shows for a few seconds on a cold start before the shell hides it.

Built but not yet tried end to end: the Claude tool loop with a real key,
pairing with a desktop by QR code or code, a sent tab arriving by FCM,
autofill in another app with saved passwords, and 1Password from the Web
Store.

## Verification

- **Each milestone:** build the APK and install it on a Genymotion SaaS
  arm64 device (Pixel 9, Android 14) with gmsaas and adb, plus screenshots
  through adb.
- **Unit tests.** The C++ sync and model unit tests run in the Android
  build as well. The shell's state and logic have junit/Robolectric tests
  on the host's JVM (`//compass/android:compass_junit_tests`, `android/junit/`:
  the sidebar's snapshot, drops, the page and its space (`SpacePageTest`),
  which pages end above the bar (`PageBottomTest`),
  On Launch, the Claude sheet's state, the
  sync screen's Cloudflare setup and people (`SyncScreenStateTest`);
  `out/<dir>/bin/run_compass_junit_tests`). Compose instrumentation tests
  are still to come.
- **End to end:**
  1. Pair with a desktop Compass by QR code.
  2. Spaces, the pinned tree, favorites and themes match both ways.
  3. Passwords fill in another app.
  4. A tab sent from the desktop shows a notification.
  5. 1Password installs from the Web Store and fills a login.
  6. Claude reads the page.
  7. Check the layout in a phone profile and a tablet profile.
- `go test ./server/push/...` with an FCM fake.

## Risks

- **Rebase cost.** `chrome/android` changes a lot upstream. Keeping the
  shell in `//compass` and hooking in at few points keeps updates
  manageable.
- **Desktop-Android extensions are still upstream work in progress.**
  Parts may be missing or change between versions.
- **Mac host.** Upstream calls it "best-effort", so a Chromium update can
  break it. The fix-ups are small and checked on every build, and a Linux
  host stays possible.
