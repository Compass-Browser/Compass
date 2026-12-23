# Window frame

Status: done. Based on Chromium 157.0.8103.51.

## Goal

As in Arc, the page sits in a rounded card inside a frame of the space's
color. With the sidebar expanded, the frame runs along the window's top,
trailing and bottom edges, and the sidebar is its leading part: one surface,
one color. Collapsed, the sidebar disappears: the frame goes all the way
round, the traffic lights hide, and hovering the frame's leading edge shows
the sidebar over the page, with the traffic lights.

## Measurements

`compass/browser/ui/views/frame/content_frame.h`, a header with no
dependencies, which upstream's layout and the region header include:

| Constant | Value | |
|---|---|---|
| `kDefaultContentFrameInset` | 8 DIP | The card's distance from the window's top, trailing and bottom edges, by default ("Frame width" below; `GetContentFrameInset()` gives a window's) |
| `kContentCornerRadius` | 12 DIP | The card's corners; with the default inset, concentric with macOS's 20 DIP window corners (`GetContentCornerRadius()` gives a window's) |
| `kCollapsedSidebarWidth` | 8 DIP | A collapsed region is the frame's leading edge, and its hover strip, at any frame width |

## Layout

Upstream's `BrowserViewTabbedLayoutImpl` does the work, with a few patches
(`browser_view_tabbed_layout_impl.cc`):

- After placing the vertical tab strip region, it insets the rest of the
  client area by `GetContentFrameInsets()` (top, trailing, bottom) and
  `GetContentFrameLeadingInset()` (below, "Frame width"), so the
  page, the top container, infobars and side panels sit inside the frame.
  The region itself provides the leading edge.
- The page's `MultiContentsView` gets `kContentCornerRadius` on every corner
  (`SetBackgroundRadii()`, which upstream only uses in glass mode), which
  rounds the active `ContentsContainerView` and clips the web contents as
  split view does. Not with horizontal tabs.
- No top separator over the card, and none of upstream's floating corner
  pieces (`vertical_tab_strip_top_corner`/`_bottom_corner`) that fake a
  rounded page corner beside the strip; the region's background draws no
  concave top trailing corner.
- The region has no outline along its trailing edge, except while it shows
  on hover over the page (with its shadow).
- The collapsed region starts at the top of the window, not under the
  caption buttons (`GetCollapsedVerticalTabStripRelativeTop()` is no longer
  used): the frame's edge runs the full height, and shown on hover the
  sidebar holds the traffic lights as when expanded.

## Collapsed

Upstream's collapsed width (`tabs::kVerticalTabStripCollapsedWidth`) is
`kCollapsedSidebarWidth` (`vertical_tab_strip_state.h` patch, asserted in
`sidebar_header.cc`), so upstream's collapse animation, minimum size and
expand on hover all work with it. At that width the region hides its
children (region `.cc` patch, `CalculateProposedLayout()`): the header and
the sidebar page don't show as a sliver. The region's background and tint
look like the rest of the frame.

Upstream's expand on hover (on by default) shows the sidebar when the
pointer rests on the frame's leading edge, in the active window. Bubbles
anchored to any button in the header (the pill, site info, back with its
history menu, extensions, pinned actions, app menu) hold a `kKeepExpanded`
lock while shown, so the sidebar shows for them and they follow their
anchor there. Bubbles that upstream anchors to the hidden toolbar go to the
pill, collapsed too (`SidebarHeader::GetBubbleAnchorView()`). Page info and
permission prompts take upstream's fallback when nothing of the header is
drawn: a corner of the page, as in fullscreen.

`compass::WindowFrame` (owned by the region as a class property, installed
by `InstallSidebar()`) watches the region's bounds and fades the caption
buttons (`-[NSWindow standardWindowButton:]`'s `alphaValue`,
`window_frame_mac.mm`) with its width, from opaque at the expanded width
to hidden at the collapsed width, so they go and come with the sidebar's
slide (Cmd+S, the collapse button, hover). Not in fullscreen.

## Frame width

General › Appearance › "Page frame" (`compass.window.frame_width`, profile
pref, 8; issue #18): None, Extra thin, Thin, Default or Thick, 0, 2, 4, 8 or
12 DIP
(`kContentFrameInsets`; another value reads as 8,
`SanitizeContentFrameInset()`, and the settings catalog refuses it). It's
the card's distance from the window's top, trailing and bottom edges, and
from its leading edge with the sidebar collapsed.

- **In full screen** (#40): "No page frame in full screen"
  (`compass.window.no_frame_in_full_screen`, off) makes it 0 while the
  window is in full screen, whatever the width chosen, so the page meets the
  screen's edges and is square. `FrameWidth` watches the browser view's
  bounds, which change on the way in and out, and lays out again when the
  width it gives changes; its event monitor then keeps the hover strip
  working over the page, as with no frame.
- **Reading it.** `GetContentFrameInset(view)` finds the view's
  `BrowserView` and reads its profile's pref, at each layout; outside a
  browser window, the default. Upstream's layout (patch), the load bar,
  the little window's insets, the title bar's auto-hide strip and the macOS
  drag band and caption buttons' shift ask it. The find bar stays 8 DIP
  inside the page: it isn't the frame.
- **Corners.** On macOS the card's radius follows, concentric with the
  window's 20 DIP corners (`GetContentCornerRadius()`: 18 down to 8);
  elsewhere it stays 12. With no frame it's square everywhere: the window's
  own corners round the page where it meets them, and it meets the sidebar
  with straight edges. A 20 DIP card there showed the frame's color in a
  thin crescent along macOS's window corners, which are continuous curves
  that no circular radius matches.
- **No frame.** The page goes to the window's edges (on Windows, below the
  caption buttons' strip, unless the title bar auto-hides). The load bar
  hides where there's no gap above the page, as in fullscreen; on macOS
  only the page's top band drags the window. Collapsed, the card covers the
  whole collapsed region, which is clear, and the hover strip still works
  (below).
- **The collapsed edge.** Upstream's collapsed width is a constant
  (`tabs::kVerticalTabStripCollapsedWidth`, used across its tab strip), so
  the collapsed region stays 8 DIP: the hover strip that shows the sidebar
  is as easy to reach at any width. `GetContentFrameLeadingInset()` moves
  the card so the leading edge matches the others: a Thick frame's card is
  4 DIP further in, a thinner one's overlaps the region's trailing part
  (with no frame, all of it). A Thick frame's card stays where it is until
  the sidebar opens past 12 DIP, then follows it. A thinner frame's overlap
  shrinks as the sidebar opens, in proportion, to none once it's open
  (upstream's uncollapsed width), so the card's edge moves at the sidebar's
  pace through the whole slide, with no jump at its start or end (a first
  version only moved the card over the region once the sidebar was
  collapsed: the slide ended with the card jumping 8 DIP and the region
  turning clear).
- **A thinner frame.** Where the card overlaps the collapsed region:
  - The region is clear (layout patch, as with a translucent frame: its
    background, and its tint with it, at the opacity it has shown on hover),
    so the card shows, and the frame's own tint shows beside it. Open too,
    so nothing changes as it opens or closes; opaque only as it shows on
    hover over the page.
  - The page under the pointer takes its mouse events there, so the region
    wouldn't hear of the pointer. `FrameWidth` (`frame_width.{h,cc}`, owned
    by the `WindowFrame`) watches the window's mouse moves with a
    `views::EventMonitor` while the frame is thinner than 8 and the region
    collapsed, and passes a move inside the region's bounds on to it
    (`OnMouseMoved()`), as its own would; upstream's expand on hover then
    reads the pointer's place itself (`IsMouseHovered()`, its velocity
    heuristic), so it shows the sidebar after its delay and gives up if the
    pointer moves on into the page. The page still gets those moves and
    clicks.
- **Windows' auto-hide.** The strip at the top that reveals the caption
  buttons is at least 8 DIP high, also over a thinner frame.
- **Changing it.** `FrameWidth` follows the pref: it lays the window out
  again and relays out the caption buttons (their shift on macOS follows
  the card's top).

## Width

The sidebar is upstream's resize area on the region's trailing edge:
dragged, it snaps to the default width (`kVerticalTabStripDefaultUncollapsedWidth`,
280 rather than upstream's 240, so the header's top row, the traffic
lights, collapse, back, forward and reload, stays one row) when close to it, stops at 400, and collapses when dragged below half
the minimum. The minimum is 150 rather than upstream's 126
(`vertical_tab_strip_state.h` patch; 180 until #35 asked for narrower):
narrower, the header's controls and the rows' titles don't fit. At 150 the
top row's buttons shrink, without reload, and the pill drops its copy-link
button under a 170 DIP header (`kMinWidthForCopyLink`), so the address
keeps room (`SidebarHeaderBrowserTest.FitsAtTheMinimumWidth`). A double click on the handle puts the default
width back (`CreateSidebarResizeArea()` in `compass_sidebar_view.cc`, which
calls the region's `ResetCompassSidebarWidth()`; region patches); it starts
no drag, so its release reports nothing. Collapsed, it does nothing.

The handle overlaps the sidebar page's trailing 5 px. With Aura (Windows,
Linux) the page is its own window and takes mouse events before the views
under it, so only the header's part of the handle worked. The page's window
gets a `WindowTargeter` that leaves those pixels out of its hit test
(`LeaveTrailingEdgeToResizeArea()` in `compass_sidebar_view.cc`, set on
every attach, since the host clears it on detaching).

Hovered for 150 ms, or while dragged, the handle shows a 3 px rounded line
down its middle (8 px from the top and bottom), white at 40% on a dark frame
and black at 25% on a light one, as the address pill's wash. It fades in
over 120 ms and out over 200 ms. The handle paints to its own layer: the
widget stacks that above the page's native window, which comes before it.

## Opening and closing

Upstream animates the region's width between expanded and collapsed (and
for expand on hover). Laying the sidebar out again at every width reflowed
its rows and squeezed the header. Instead, as in Arc, the sidebar slides:
while the width animates, the region gives its header and its contents
(the sidebar page) their expanded width, shifted left by what the region
lacks (`compass::GetSidebarSlideOffset()`, region `.cc` patch in
`CalculateProposedLayout()`), so they move out of the window's leading
edge, or in, at one size. The header is also measured at that width:
measured at the shrinking one, it took its taller collapsed layout (upstream
switches below `kCollapseSnapWidth`) halfway through and the page jumped
down. Closing, they also fade with the width
(`compass::FadeSidebarContents()`, from the region's `Layout()`); they get
a layer only while fading. The page card grows and shrinks with the region
as before.

## Traffic lights

The traffic lights and the sidebar header's top row (collapse, back,
forward, reload) are centered on one line, `kCaptionButtonsCenterY` (20 DIP
from the window's top). Upstream puts the lights 13 DIP from the leading
edge on macOS 26 and later, concentric with the window's corner; macOS
centers them in the title bar height the window reports, which upstream
takes from the toolbar Compass doesn't show (45 DIP, so 16 DIP down, 7 DIP
below the row). `compass::GetWindowTitlebarHeight()` reports 40 DIP instead
(patch in `BrowserNativeWidgetMac::GetWindowFrameTitlebarHeight()`, not in
fullscreen), which puts them 13 DIP down too, and `SidebarHeader` moves
upstream's row onto the same line.

## Color

The frame is the same color as the sidebar: a second `SidebarTint`, under
all of the browser view's children, paints the region's frame color
(`ThemedBackground`, kFrameTheme, which differs from what the frame view
paints) and the space tint over it. The region's own tint is scaled by its
background's opacity: with upstream's glass frame, the region's background
is transparent until it shows on hover, and the frame's tint shows through
it, so a full second tint would double it. Both tints fade and follow
swipes together; the window theme seed still comes from the space color
(spaces.md, "Window theme"). A translucent space paints the frame color
only partly, over the system's blurred backdrop (spaces.md,
"Translucency").

## Load bar

The active tab's load shows as a thin line (2 DIP, the sidebar's text
color at 70%) centered in the frame's gap above the card, as wide as the
card between its corners (`LoadBar`, a layered child of the browser view
kept over its siblings). While the tab waits for the server's first answer
(`WebContents::IsWaitingForResponse()`: connecting, or a slow server), a
segment a third as wide sweeps back and forth, 1.2 s a pass. Once the
server answers it becomes a line that eases toward the load's progress
(`GetLoadProgress()`), never back. When the load ends it fills, then fades
in 0.25 s. Switching tabs starts over with the new tab's state. There's
none in fullscreen or with no frame ("Frame width"), where the card has no
gap above it. On Windows the
gap is under the caption buttons, and the line sits just above the card.
With the toolbar shown ("Show the toolbar", command-bar.md "Toolbar on
top") it runs along the toolbar's bottom edge instead, over its hairline,
the card's full width.

## Dragging

The frame drags the window like a title bar: `BrowserView::NonClientHitTest()`
(patch) returns `HTNOWHERE`, which the macOS frame view turns into
`HTCAPTION`, for points where `compass::IsOnWindowFrame()` finds no child of
the browser view but the tint. The collapsed region's strip stays client
area, for hovering.

On macOS, which has no title bar, the frame's 8 DIP top is hard to grab, so
the drag reaches into the page: a band of `kPageDragBandHeight` (16 DIP) at
the top of a page whose top is the card's (a `ContentsWebView` under the
point, within 24 DIP of the window's top; not under the toolbar or a bar,
nor in fullscreen) drags the window too, and double-clicks zoom it. The page
gets no clicks there, and AppKit sends wheel events over a draggable area to
the views, not the page, so the page doesn't scroll from the band either.

## Windows

On Windows the caption buttons (minimize, maximize, close) belong to the
frame view (`BrowserCaptionButtonContainer`), under the browser view, at the
window's top trailing corner. Two things keep them in front of the frame
and the page:

- The frame's `SidebarTint` fills the whole browser view, so the container
  always paints to a transparent layer (patch), as upstream does only for
  web apps with Window Controls Overlay, and draws on top of the browser
  view.
- With no toolbar, the card would start 8 DIP from the top, under the
  buttons. Upstream passes the buttons' area to the layout as the trailing
  exclusion; `GetContentFrameInsets()` takes its height, so the card starts
  below the buttons and the frame runs across the top there like a title
  bar. On macOS the traffic lights are a leading exclusion (in the
  sidebar), so nothing changes there.

The buttons are smaller than upstream's 45x29 DIP, which is a title bar's
height: 36x24 DIP (`kCompactCaptionButtonSize`, through
`GetCompactCaptionButtonSize()`, which `WindowsCaptionButton::
CalculatePreferredSize()` asks first, patch), and their container is no
taller than they are (`BrowserFrameViewWin::LayoutCaptionButtons()` gives it
the title bar's height, and its layout stretches them to it; patch), so the
strip above the card is thin: the card's trailing exclusion is the
container's bounds. The glyphs stay upstream's 10 DIP. A frame installed after the frame
view sized its buttons makes them ask again (`UpdateCaptionButtons()`, once
per widget).

Points on that strip hit-test as on the rest of the frame (`HTNOWHERE` from
the browser view), so the Windows frame view checks its buttons first and
drags the window elsewhere. Linux's frame view has the same problem and
isn't fixed yet.

## Auto-hiding the title bar

Windows, Linux (issue #68), and macOS with the sidebar on the right (see
below): General ›
Appearance › "Auto-hide the title bar"
(`compass.window.auto_hide_title_bar`, profile pref, off). With it on, the
card goes up to the frame's top edge (8 DIP), with no strip under the
caption buttons, and the buttons hide. Pointing at the window's top edge
beside the sidebar (the frame above the card, 100 ms) fades them in (150 ms)
over the card's top trailing corner, on a panel of the frame color
(`kColorFrameActive`/`Inactive`) whose corner toward the page is rounded and
whose edge along the page has the sidebar-on-hover's outline color
(`kColorVerticalTabStripShadow`): the page doesn't move or resize. They fade
out once the pointer has been away from them and the edge for about 450 ms
(polled every 150 ms, since the pointer can leave the window without an
event). Not in fullscreen, where upstream hides them anyway.

- `compass::TitleBarAutoHide` (`title_bar_auto_hide.{h,cc}`), owned by
  the `WindowFrame`: follows the pref, watches the window's mouse moves with
  a `views::EventMonitor` (non-client moves included), finds upstream's
  `BrowserCaptionButtonContainer` as the close button's parent, gives it the
  panel as its background and fades its layer.
- Upstream's `BrowserFrameViewWin` asks `IsTitleBarAutoHidden()` and
  `AreCaptionButtonsShown()` (patch): it leaves the buttons out of the
  layout's trailing exclusion (so `GetContentFrameInsets()` gets 0), lays the
  container out hidden while they're hidden, doesn't hit-test it then, and
  hit-tests it before the browser view while it shows over the page (the
  page's `HTCLIENT` would take the clicks otherwise).
- **Linux.** Upstream draws the buttons as separate children of its frame
  view, under the browser view, and the desktop's settings say which side
  each is on. `TitleBarAutoHide` gives the ones on the page's side
  (`views::WindowButtonOrderProvider`) layers of their own over the page,
  and puts the panel behind them in the browser view, as on macOS.
  `BrowserFrameViewLinux` leaves that side's exclusion out, and
  `OpaqueBrowserFrameView` hit-tests the shown buttons before the page and
  not the hidden ones (patches). Buttons on the sidebar's side of the window
  stay, over the sidebar; with the sidebar collapsed they still keep their
  strip. With the system's title bar there are no buttons of Compass's to
  hide, and the setting does nothing.

## Toasts

Upstream's toasts ("Link copied", "Tab group saved", the Undo after
closing a group...) are a pill centered on the top of the page, half over
the toolbar. With no toolbar, Compass puts them in the card's top trailing
corner instead, 12 DIP in from its top and trailing edges
(`compass::toasts::kToastCardPadding`), in split view too (the card is the
whole `MultiContentsView`), in fullscreen too (the card fills the screen
then). With the find bar open in that corner, the toast goes under it.
A wide toast shrinks to fit the card, as upstream's fits the window.

- **Look.** The bubbles' pill (`BubbleLook`): translucent white over the
  space's tint on the dialog background, the window's near-black text
  (near-white in dark mode, on a dark pill), the action button in the
  space's color (the system blue in a grey space). 10 DIP corners
  (`kToastCornerRadius`), as the sidebar's cards (the update notice, now
  playing), not upstream's fully round ends; upstream's shadow stays. The colors are `kColorToast*` in
  `compass::AddCompassColorMixers()`, so each window's toast takes its own
  space's tint.
- **Motion.** It drops 12 DIP into place (`kToastSlideOffset`, upstream's
  is 50) while growing from 92% toward its top trailing corner and fading
  in; it leaves the same way, upward. Upstream's timing stays.
- **Compass's own.** `ToastId`s from 200 up (patched into upstream's
  enum), registered for each window by
  `compass::toasts::RegisterCompassToasts()` (`compass_toasts.cc`, called
  at the end of `ToastService::RegisterToasts()`): for now the WebKit
  player's (docs/design/webkit-player.md, "Which videos").
- **Where.** `ToastView::GetBubbleBounds()` asks
  `compass::toasts::GetToastBounds()` first (patch); outside a browser
  window it gets an empty rect and places the toast as before. The
  controller and its anchors are upstream's.

## Sidebar on the right

General › Appearance › "Sidebar position: Left / Right"
(`compass.sidebar.on_right`, `prefs::kSidebarOnRight`, off; #25). On the
right, the sidebar, its collapse and expand animation, its resize handle and
its hover edge are at the window's right edge, the card is on its left, and
the side panel (the AI chat, extensions' panels) moves to the window's left,
so the two never share a side. It changes at once, in every window.

- **How.** `SidebarSide` (`browser/ui/views/frame/sidebar_side.{h,cc}`,
  owned by the `WindowFrame`) mirrors the browser view as a right-to-left
  UI would (`View::SetMirrored()`), but only where its children go: their
  own contents aren't mirrored, so the sidebar's page, the toolbar, the
  pages and every label read as always. Upstream's layout works in leading
  and trailing terms, so it then puts the region at the right, insets the
  card from its left, and runs the animations, clips, corners and outlines
  on the mirrored side with no changes. The region and the side panel are
  mirrored too (their resize handles go to the side facing the page), and
  so are their `ResizeArea`s, which turn a drag into a width by their own
  `GetMirrored()` instead of the UI's direction (patch to
  `ui/views/controls/resize_area.cc`; the region's and the side panel's
  keyboard resizing likewise, patches). Mirroring changes no child's
  bounds, so `SidebarSide` nudges each child once to have views place their
  layers and native views (the pages) again.
- The pref means "the other side from the UI's leading edge": the browser
  view is mirrored when it differs from the UI's direction
  (`IsSidebarOnOtherSide()`, `content_frame.h`), so right-to-left languages
  keep their default.
- **Header.** The region mirrored and the header not, the header's
  outsets swap sides in the region's terms (patch to
  `vertical_tab_strip_region_view.cc`), so it still lines up with the
  page's rows.
- **Caption buttons, macOS.** The traffic lights stay at the window's top
  left, now over the card, as Windows' buttons are with the sidebar on the
  left: the layout's params swap the leading and trailing exclusions (patch
  to `browser_view_layout_delegate_impl.cc`), so the card starts below them
  and the frame runs across its top like a title bar, and the header leaves
  them no room. They don't fade as the sidebar collapses. Not in fullscreen
  (no buttons there), nor with the toolbar as the card's top, which holds
  them at its start.
- **Auto-hide, macOS.** "Auto-hide the title bar" applies here too (the
  row shows only with the sidebar on the right): the layout delegate drops
  the traffic lights' exclusion (patch), so the card goes up to the top,
  and `TitleBarAutoHide` hides them, revealing them as on Windows on its
  own panel (a view in the browser view, under them; AppKit draws them over
  the window's views) and fading them with `FadeCaptionButtons()`. While it
  has them hidden, the `WindowFrame` leaves their opacity alone, and sets it
  again after (`ResetCaptionButtonsOpacity()`).
- **Collapse icon.** Upstream's controller picks the button's open or close
  icon by the locale's direction; it follows the sidebar's side instead
  (patch to `vertical_tab_strip_state_controller_impl.cc`).
- **Caption buttons, Windows and Linux.** They stay at the window's top
  right, now over the sidebar. The layout's params swap the leading and
  trailing exclusions (patch to `browser_view_layout_delegate_impl.cc`), so
  the card no longer starts below them, and the layout gives their width to
  the region as `SetSidebarTrailingCaptionWidth()` instead of upstream's
  leading caption width (patch); the header ends its top row (back,
  forward, reload) before them, or wraps it under them.
- **Popups.** Bubbles that open from the sidebar toward the page open
  leftward (`GetArrowTowardPage()`): hover cards, the site information and
  site actions popups, the sidebar's bubbles (`ShowCompassBubble()`), and
  toolbar bubbles anchored in the header. The find bar stays over the
  card's top right. On Windows and Linux the sidebar page leaves its left
  edge to the resize handle (`CompassSidebarView::UpdateResizeEdge()`).
- **Settings.** `generalPaneSidebarPosition` in the General pane, a popup
  with Left and Right (`onSidebarPositionChange_()`), and the settings
  catalog entry for the AI's `set_setting`.

## Tests

Browser tests: `FrameWidth` (each width, none included: the card's insets and
corners, the collapsed leading edge as wide as the others, the region clear
with a thinner frame and opaque otherwise; a value that isn't a choice is
the default), `CompassSidebarMotionBrowserTest.ThinFrameSlidesWithoutJump`
(0 and 4 DIP: closing and opening, the card's edge moves at the sidebar's
pace, never on its own, and ends at the frame's width), `WindowFrame` (card insets and corners; the frame tint
matches the region's; the frame drags and the page doesn't, but for the
top band on macOS; collapsed, the
region is the frame's edge, the card has the frame all round, and the
caption buttons hide until expanded),
`LoadBarSweepsWhileConnecting` (sweeps until the server answers, sits
above the card, gone after the load),
`CompassSidebarMotionBrowserTest.SlidesOutWithoutMovingDown` (steps the
close: the page keeps its y and size), `CollapsesAndResizes` (collapsed
width, the sidebar hidden and shown again), `ResizeStopsAtTheMinimum`,
`DoubleClickResetsTheWidth`, `SidebarOnTheRight` (the sidebar at the
right edge and the card on its left, expanded and collapsed; the handle at
the sidebar's left edge, a drag left widening it; the side panel mirrored;
the traffic lights over the card on macOS, the header's caption room
elsewhere; all back on the left), `AutoHidesTrafficLights` (macOS: only
with the sidebar on the right; the card at the top, the lights hidden and
shown). Header tests:
`RowLinesUpWithTrafficLights` (the row's center and the reported title bar
height); collapsed, no
controls or content setting icons are drawn; a bubble anchored to an
extension button or to the pill expands the collapsed sidebar; page info
falls back to upstream's corner while collapsed.
`ToastLookBrowserTest` (the pill 12 DIP in from the card's top trailing
corner; under the find bar while it's open); `CompassColorMixersTest.
ToastIsALightPillWithTheWindowsText`.

## Known gaps

- Expand on hover keeps upstream's delay (350 ms, or its velocity
  heuristic); Arc shows the sidebar at once at the edge.
- Collapsed, focusing the toolbar or the app menu from the keyboard
  (`IDC_FOCUS_TOOLBAR`, `IDC_FOCUS_MENU_BAR`) does nothing: the header
  isn't drawn, so its buttons can't take focus. F6 still reaches the page.
- The card has no shadow. Infobars, the bookmarks bar and side panels sit
  inside the frame but outside the card, with square corners.
- Auto-hidden caption buttons: the panel is the frame's flat color, not the
  space's gradient or grain, nor translucent with a translucent frame; the
  buttons can't be reached from the keyboard while hidden (Alt+Space still
  opens the system menu).
- A little window already open keeps its frame width until it's laid out
  again (resized); only windows with the sidebar follow the setting at once.
  The hover strip over a thinner frame isn't checked by a test (it needs
  real pointer moves).
- Right to left layouts aren't mirrored (the inset is on the right; toasts
  stay on the right too).
- Sidebar on the right: not checked by hand on Windows or Linux yet, nor in
  split view or with the toolbar shown; menus the sidebar's page draws
  itself open where the page puts them.
- A toast already showing doesn't move when the find bar opens or closes
  under it, only on the next toast or window resize.
- Toasts now sit wholly over the page, not across its top edge as
  upstream's do (upstream's "line of death" cue that they're the browser's).
- The page card still lays out at every width of the animation (upstream's
  `MultiContentsView`), as in Arc.
