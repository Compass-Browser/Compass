# Peek

Status: first slice done. Based on Chromium 157.0.8103.51.

## Goal

Arc's Peek: look at a link without opening a tab. Option+click on a link
shows its page in a card over the current page. Close it and nothing is
left behind; keep it and it becomes a Today entry without reloading.

## Using it

- **Option+click** a link (upstream downloads it). Arc puts Peek on
  Shift+click; Compass keeps Shift+click for a new window, as upstream.
- **Links from pinned tabs and favorites** that open a new tab with a plain
  click (`target=_blank`, `window.open()` on a click) peek too, as in Arc,
  so a pinned app stays put. Cmd+click and middle click still open a
  background tab (with the opener's link folder), Cmd+Shift+click a
  foreground tab.
- **Open Link in Peek**, in a link's context menu after the other ways to
  open one (`peek_context_menu.h`), in a tab of a window with Peek.
- The page shows in a rounded card over the content area, which dims. The
  close (×), open, split view, back, forward and copy link buttons sit in
  a column beside the card's top trailing corner (the last four as Arc's,
  issue #32); the
  page's title and host (or only its host until it has a title) sit in a
  pill above its leading corner, the full URL as its tooltip.
- **Close:** Esc (after the page, which may use it), Cmd+W, the ×, a click
  on the dimmed area, `window.close()`, switching tabs or spaces, or a click
  on the rest of the window (sidebar, frame). Another app taking focus
  doesn't close it, nor does the window getting it back from another app or
  a system dialog (Windows Hello after a passkey): the card takes it back.
- **Move and resize** (issue #78): drag the title to move the card, its edges
  and corners to resize it. See "Moving and resizing".
- **Keep:** Cmd+O or the open button: the same WebContents becomes the
  active tab, so a new Today entry (the strip's bridge adopts it as any new
  tab), with its history, scroll position and form state.
- **Keep in split view:** the split view button keeps it the same way, then
  splits its entry with the one the window showed under the card
  (`Peek::OpenInSplit()`, `SpaceModel::Split()`), when the two can split.
- **Back and Forward** go through the page's history in the card, each
  dimmed where there's nowhere to go. **Copy link** copies its link as Copy
  URL does (`chrome::CopyURL()`: without tracking parameters, with its
  toast), and Peek stays. So does the Copy Link shortcut while Peek shows
  (issue #102).
- Inside the card, links load in the card; links that open a new tab or
  window (`target=_blank`, `window.open()`, Cmd+click) open in the window as
  from the tab, and the new tab showing closes Peek. Option+click in the
  card loads the link in the card.
- The window's shortcuts work from the card (Cmd+T, Cmd+L, ...).

## How

### Getting the click

Blink turns Option+click on a link into the download policy, and
`RenderFrameImpl` sends `DownloadURL`, which carries no modifiers. Upstream
waits the double-click time (500 ms, `ui::kDoubleClickTimeMs`) first, so an
Option+double-click selects text instead; a Blink patch
(`HTMLAnchorElementBase::HandleClick()`) navigates at once, so the card
shows on the click. An Option+double-click on a link peeks (the second click
finds the page already there). A one-condition patch in
`RenderFrameImpl::BeginNavigation()` sends GET http(s) navigations with that
policy as `OpenURL` instead, whose disposition is `SAVE_TO_DISK` (a
disposition renderers may already send). Other downloads (`<a download>`,
blob/data URLs, posts) still go as `DownloadURL`.

`BrowserWebContentsDelegate::OpenURLFromTab()` hands `SAVE_TO_DISK` from a
tab to `compass::PeekOrDownload()` (patch): a normal window with a sidebar
peeks; anything else (app windows, popups, a post) is downloaded from the
browser (`RenderFrameHost::CreateDownloadUrlParameters()`), as upstream
would have.

### The card

`compass::Peek` (`browser/ui/views/peek/`), one per window, owned by the
sidebar view next to the command bar, found with `Peek::From(browser)`.

- The page is a `WebContents` of the window's profile with the helpers it
  needs while peeked at (`AttachPeekHelpers()`: permissions, autofill and
  passwords, zoom, dialogs, infobars); since 159 there's no
  `TabHelpers::AttachTabHelpers()`, and `TabFeatures::Init()` adds the rest
  when it becomes a tab. Not `extensions::TabHelper`: its tab id, for a
  page in no tab strip, made the PDF viewer call `chrome.tabs` for a tab
  that isn't there and never load the PDF (issue #22); with no tab id it
  runs as in a `<webview>`. A page from a pinned tab's link (`Adopt()`)
  comes with a `SessionTabHelper`, which the window gives every new
  `WebContents` it creates, and so a tab id: Peek removes it (issue #22,
  the PDF viewer again); `TabFeatures` makes a new one if it becomes a tab.
  A page prerendered for a new tab comes with `extensions::TabHelper` too,
  which crashed without the tab id: both go, and come back with the tab.
  `Peek` is the page's `WebContentsDelegate`
  (navigation, new contents, keys, file choosers, camera and microphone).
- `Peek` is also the page's `WebContentsModalDialogManagerDelegate` and
  dialog host: tab-modal dialogs (a passkey's, HTTP auth, a client
  certificate) show at the top of the card, at most its size. Without a
  delegate, `CreateWebModalDialogViews()` crashed the browser (issue #24).
  The page gives it to the window when it becomes a tab.
- The window taking the focus from the card, in the same event, is a click
  on the rest of the window: Peek closes. The window getting it later, back
  from another app or a system dialog, gives it back to the card
  (`OnWidgetActivationChanged()`, `card_had_focus_`): Windows Hello, which
  opens over the foreground window (the card) and gives the focus to the
  window when it goes, closed Peek mid-sign-in (issue #24).
- The card is a frameless, translucent child widget covering the content
  area (`contents_container()`), following it as it moves or resizes
  (sidebar collapse, window resize). It paints the dim (rounded like the
  content card, 12 DIP), the card (10 DIP, the page clipped with
  `SetNativeViewCornerRadii()`) and the buttons.
- Opening, the card fades in and grows from 92% of its size around its
  center, in 160 ms (ease out). The page is a native view on macOS, out of
  reach of layer opacity and transforms, so the whole widget fades
  (`Widget::SetOpacity()`, the window's alpha) and the card's bounds grow,
  the page laying out again as they do. No animation when rich animations
  are off (tests, Reduce Motion).
- Cmd+W and Cmd+O reach the window as `IDC_CLOSE_TAB` and `IDC_OPEN_FILE`
  (menu shortcuts); `compass::HandleBrowserCommand()` gives them to Peek
  while it shows. The page's delegate also takes them before the page
  (`PreHandleKeyboardEvent()`), and Esc after it.
- Closing runs the opening backwards in 120 ms: the widget fades and the
  card shrinks to 92%, taking no input, and the page underneath has the
  focus again at once. `IsShowing()` is false from the start, so Cmd+W
  closes the tab again. Peeking again meanwhile ends the fade at once.
  When the window or the content area goes, Peek closes without it. Then
  it hides the widget and lets go of the page after the current event (the
  page or the card may be handling it).
- The title follows the page through `NavigationStateChanged()` (title and
  URL).

### Moving and resizing

The card opens centered, at a size that follows the content area's. The user
can move it by its title and resize it by its edges (the 8 DIP around it; near
a corner, both edges). It stays in the content area with room for its title
and buttons, and at 280 × 240 or more. A press on the title or an edge that
goes nowhere doesn't close Peek.

Settings › Tabs & Links › Peek › **Remember Peek size and position**
(`compass.peek.remember_bounds`, off) opens the next card where the user left
the last one: `compass.peek.bounds`, a dictionary of `x`, `y`, `width` and
`height` in DIPs in the content area, per profile and not synced. Off, each
card opens at the default size again, and nothing is saved.

What's saved (or chosen, while the card is open) can stop fitting, in a
smaller window or on another screen. Then the card moves, and gets smaller if
that isn't enough, only as much as it needs (`PeekView::GetCardBounds()`,
`gfx::Rect::AdjustToFit()`), and the saved bounds stay: in a larger window
it's as the user left it. A drag then changes only the sides it moves
(`ChooseBounds()`).

### Links from pinned tabs

`BrowserWebContentsDelegate::AddNewContents()` (patch) first offers the new
WebContents to `compass::MaybePeekNewContents()`: a foreground tab with a
user gesture, from a tab whose node is pinned or a favorite
(`TabStripBridge::IsPinned()`), in a normal window that isn't switching
spaces. Peek then adopts that WebContents (`Peek::Adopt()`, which gives it
the tab helpers if it has none yet): the page keeps its opener, and is the
same WebContents a tab would have had. Links the renderer sends as
`OpenURL` with a new-tab disposition (Cmd+Shift+click, links from the PDF
viewer) still open tabs.

### Links to other sites

Settings › Tabs & Links › Tabs › **Keep pinned tabs on their site**
(`compass.tabs.pinned_links_in_new_tab`, off; #39): a click on a link from a
pinned tab's or favorite's site to another one opens a new tab in front, and
the pinned tab stays. `PinnedLinkThrottle` cancels the navigation and opens
its URL. A site is a registrable domain, compared with the pinned URL's.
These still navigate the pinned tab: scripts, forms and redirects, and any
link once it's away from its site, so a sign-in elsewhere can come back.
Links that open a new tab anyway (`target=_blank`) peek as before. Desktop
only. The throttle is added by `MaybeAddSettingsWindowThrottle()`, the hook
upstream already calls.

## Not done

- Option+double-click no longer selects a link's text.
- Option+click outside a normal window's tab (extension popups, side
  panels, WebUI bubbles) now does nothing: those delegates ignore
  `SAVE_TO_DISK`.
- JavaScript dialogs in the page are suppressed (no
  `GetJavaScriptDialogManager()`). No setting to turn off peeking from pinned
  tabs.
- Hover cards, the pill and the command bar don't know about the page.

Tests: `PeekBrowserTest.*` (`browser/ui/views/peek/peek_browsertest.cc`).

iOS: ios.md, "Peek". Android: android.md, "Peek" (a long press's
**Peek**, a card over the window).
