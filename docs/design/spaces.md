# Spaces

Status: slices 1, 2 and 3 done. Builds on ARCHITECTURE.md §6 (D6) and the
sidebar slices in [sidebar.md](sidebar.md). Based on Chromium 157.0.8103.51.

## Goal

A profile has several spaces. Each space is its own sidebar tree (Pinned
and Today). A window shows one space at a time, and a switcher at the bottom
of the sidebar moves the window to another space. Tabs belong to their
space and stay alive while it isn't shown.

## Slices

1. **Spaces in one profile**: several spaces, persisted, a switcher,
   switching a window between them.
2. **Editing spaces**: rename, colors, deleting a space, moving an entry to
   another space, keyboard shortcuts. A theme for the whole window per space
   came later (see "Window theme").
3. **Spaces with other profiles**: the switcher lists the spaces of every
   profile, and switching to one of another profile swaps the window.

## How D6 is realized

D6 says one `Browser` per (native window, space), with a switch swapping
which `Browser` the window shows. Read literally, that's several `Browser`s
in one native window, which `//chrome` can't host: a `BrowserView` is its
widget's client view. Its practical forms are:

- **Window group:** one real window per (window, space), all at the same
  bounds, one shown. A switch shows the target and hides the rest. Needs
  bounds, size, sidebar width and fullscreen kept in step across the group,
  flickers on macOS when the key window changes, and session restore
  can't tell which space a restored window belonged to without patches in
  three places. (`restore_id` is Ozone-only, and window "extra data" isn't
  rebuilt generically.)
- **Rebinding:** the window keeps its one `Browser`, and switching rebinds
  it to the other space. The live tabs of the space it leaves move out, and
  those of the space it enters move in, the way tab dragging moves tabs
  between windows. Page state, media and forms survive.

**Slice 1 rebinds (D15).** It needs no upstream changes, nothing flickers,
and window state stays in one place. Spaces with a different profile can't
share a `Browser`, so slice 3 adds the window group for those switches only.

## Where tabs of hidden spaces live

A tab leaving the window goes to another window that shows the same space,
if there is one, at the end of its strip and in the background. Otherwise
it goes to the profile's **parking window**: a `Browser` that's never shown.

- It's `TYPE_POPUP`, so upstream's `FindTabbedBrowser()` never picks it for
  links from other apps or new tabs.
- `omit_from_session_restore` keeps it out of the session, so it never
  comes back as a visible window. The session then has to be told what a tab
  that moves there or back means, since it only hears of tabs in windows it
  tracks: a tab that left without a word stayed in the session of the window
  it left, and came back at the next start as a new tab of whatever space
  the window showed; one that came back was in the session without its
  history. `MoveTabToWindow()` (`browser/window_sync/move_tab.h`) moves a tab
  between windows and says so; every move of ours goes through it, or, for a
  tab dragged out into a little window, through `ForgetTabInSession()`.
- A window that its tabs left can stay open: the standby window of a profile
  the user switched away from, or one that shows the empty tab after its last
  tab closed. Chrome's session takes a profile with no tab left for one with
  no window left, and brings the session back with the next new window
  (Ctrl+N), as a second copy. `KeepWindowInSession()` tells it otherwise.
- The session keeps the tab a window shows by its place in the strip, and
  doesn't hear that the tab moved, as when it becomes a favorite: the window
  came back on the tab that took its place. `SaveShownTabInSession()` tells it.
- It has no `TabStripBridge`: the tabs keep their nodes in the
  `LiveTabRegistry`, and nothing mirrors them into a model.
- It's created on first use and closed when the profile's last normal window
  closes. Its tabs then close, and their entries stay, unloaded.
- A switch that takes its last tabs out leaves it open, empty
  (`KeepWindowWithNoTabs()`), for the next switch: building it again cost
  about 15 ms of every switch. `CloseParkingWindow()` closes it, empty or not.

This is the hidden parking `Browser` of D8, limited to spaces that aren't
shown. D13's concern (a hidden window coming back through session restore)
is handled by the flag above.

Tabs of the space a window leaves that aren't worth keeping (new tab and
blank pages in Today, `IsRestorableURL()`) close instead of moving, with
their entries.

## Switching, step by step

`WindowFeatures::SwitchToSpace(target)`:

1. Note the strip's tabs: they belong to the space being left.
2. Drop the bridge to the old space.
3. Move the target space's parked tabs into the strip, in the background.
4. Create the bridge to the target space. Every tab already has a node, so
   it adds none.
5. Activate the target space's last active entry, loading it if no window
   has it open: after a restart, the tabs of spaces no window showed come
   back unloaded, and the space should come back where it was left. The
   last active entry is the one a window of this session showed last
   (`SpaceService::GetLastActiveNode()`), else the tab entry with the latest
   saved last-used time. Without one, its first live tab. If it has neither,
   show the empty tab (command-bar.md, "No new tab page"), whose command bar
   asks what to open. A space assigned to another profile also loads the
   entry it showed (`MoveSpaceToProfile()`): its tabs had to close.
6. Move the old space's tabs out, as above. The bridge doesn't put up a
   placeholder for them. Blank pages and placeholders close.

Favorites' tabs are in every space, so they stay. With **Separate favorites for
each space**, those of a favorite only one space shows go and come like that
space's own, and it can be the space's last active entry (sidebar.md,
"Favorites per space"). `SpaceList::ShowsFavorite()` and `GetFavoriteSpace()`
say which.

The strip never empties, so the window never closes on its own during a
switch.

The pages fade from one space to the next rather than cut, as in Arc
(`SpaceFade`, `browser/ui/views/frame/space_fade.cc`, owned by the
`WindowFrame`). Before step 1 (`Observer::OnSpaceWillSwitch()`), it clones
each shown pane's layers onto the window's root layer, on top: a surface
layer's clone shows the same surface, so the copy is the page's last frame,
which viz keeps while the copy refers to it, without the page doing
anything. While a swipe (or a click's slide) pulls in another space, the
panes fade with it (`OnSpacePreviewChanged()`: opacity 1 − progress) into
the frame color, which blends toward the other space's (Window theme,
below), and come back if it lets go. Once the switch is done the copy fades
out from where the swipe left it over 220 ms, slowly at first, while the new
pages fade in, quickly at first, so the new pages draw their first frame
before much of them shows. A switch
during a fade drops the old copy and copies what shows now. Reduced motion
cuts (not tested: the test fixtures force motion on or off). Another profile's space swaps the window instead (below), without it.
Test: `CompassSidebarMotionBrowserTest.PagesFadeBetweenSpaces`.

## Model and persistence

- `SpaceModel` gains an ID and a name.
- `SpaceService` (per profile) holds the spaces in order, the registry
  (shared by all spaces, since node IDs are unique), a `RestoredTabMatcher`
  per space, each space's last active entry, and the **active space**: the
  space of the window used last. New windows open in it. The first space is
  "Home".
- The file becomes version 2:
  `{"version": 2, "active": "<id>", "spaces": [{"id", "name", "pinned", "today"}]}`.
  Version 1 files load as a single space.
- **Startup.** Windows open before the file has loaded, so they need a space
  right away. The service starts with one provisional space. When the file
  is in, the provisional space becomes the saved active space: it takes its
  ID and name, and its entries go in ahead. The other saved spaces are
  added.
- **Restored windows.** The session doesn't say which space a window showed,
  so every restored window opens on the active space. Once the file and the
  session are both in, `PlaceRestoredTabs()` sorts them out:
  1. With several windows, each goes to the space that has an entry for the
     tab it shows, else the one with entries for most of its tabs (its own
     wins a tie). With one, it showed the active space.
  2. The restored tabs take over the entries of their window's space
     (sidebar.md, "Today persistence").
  3. A tab left without one, whose page has an unloaded entry in another
     space, is that space's: it goes there, and its extra entry goes. The one
     the window shows stays, and so does a single restored tab: that's one of
     another device's, opened from the history page.
- Closing a window hands its tabs only to a window of the same space.

## Moving entries

`MoveEntryToSpace()` (window_features.h), from dragging an entry onto
another space's button. `SpaceModel::MoveToSpace()` hands the node and its
subtree to the other model as they are: same objects, same IDs, so the
`LiveTabRegistry` keeps pairing them with their tabs. The source model's
observers see `OnNodeWillMoveToSpace()` (the page drops the entry, bridges
close placeholders for it, nothing closes tabs); the target's see
`OnNodeAdded()`. A pinned entry goes to the end of the other space's Pinned,
a Today entry to the end of its Today.

The live tabs then leave windows showing the old space, the same way a switch
moves them (step 6): to a window showing the new space, else to the parking
window. Parked tabs stay parked. A window whose active tab leaves first
activates the nearest tab that stays, or opens a new tab, so it never puts up
a placeholder for it.

## Deleting a space

`DeleteSpace()` (window_features.h). The last space can't be deleted. Every
window showing it (closing or not, so no bridge outlives its model) switches
to the space after it, or before it if it's last. Its live tabs are then all
in the parking window, where they close. Then `SpaceList::RemoveSpace()`
destroys it: the store, the service (matchers, last active entries) and the
pages hear `OnSpaceWillBeRemoved()` first. Its own favorites stay
(`SpaceList::ReleaseFavoritesOf()`; sidebar.md, "Favorites per space").

## Export

Settings → Spaces saves spaces as a bookmarks file in the Netscape format
(`compass::SpacesToBookmarksHtml()`, `browser/sidebar/space_export.{h,cc}`),
which every browser imports, so a user's spaces aren't stuck in Compass:

- **Export…** on the Spaces pane's last row: every listed space, of every
  profile, in the switcher's order, after a "Favorites" folder per profile
  that has any;
- **Export…** in a space's details: that space alone.

Each space is a folder holding its Pinned entries with their folders, then
a "Today" folder of its open tabs. A pinned tab or favorite is its own page
(`saved_url()`, with its custom or saved title), not wherever it has since
navigated; a split is its panes, one after another; only http(s), file and
ftp links go (another browser can't open `chrome://` pages). Live folders
are exported as the plain folders they look like.

`SettingsWindowHandler::ExportSpaces()` takes the file's contents when the
button is clicked, then asks where with a Save dialog (the download folder,
named after the space or "Compass Spaces"), and writes it off the UI thread.
The archive isn't exported. iOS exports open tabs as text (ios.md); Android
doesn't export yet.

## Shortcuts

Ctrl+1 to Ctrl+9 switch the window to the first nine spaces (Ctrl+Shift
outside macOS, where Ctrl+number picks tabs). `CompassSidebarView` registers
them with the window's focus manager, so they work while the sidebar is
collapsed. Pages get the keys first, as with upstream's own shortcuts.

### Spaces menu

On macOS the menu bar has a Spaces menu, between Tab and Window
(`browser/ui/cocoa/spaces_menu_mac.mm`, listed by `main_menu_builder.mm`,
patch). It lists the spaces the active window can switch to, in the
switcher's order (`GetSwitchableSpaces()`), with a check on the window's and
each one's shortcut (`GetSpaceAccelerators()`, the user's if changed), then
New Space, which adds "Space N" and shows it
(`WindowFeatures::AddSpaceAndSwitch()`, as the sidebar's + and the command
bar's "New space"), and New Space on This Device, which makes one that
doesn't sync (`AddSpaceAndSwitch(/*synced=*/false)`, as the command bar's
"New space on this device"; docs/design/sync.md, "Spaces that don't
sync"). It's filled each time it opens (`menuNeedsUpdate:`), so
it needs no observers. The menu shows the shortcuts but doesn't run them
(`menuHasKeyEquivalent:` says no): `SpaceShortcuts` does, after the page.
Without a window, New Space is greyed out and the list is empty. Test:
`CompassMainMenuBrowserTest.SpacesMenu`.

## UI

The sidebar shows the space's name at the top, and at the bottom a row of
space buttons (the name's first letter) with a **+** that adds "Space N" and
switches to it. Mojo: `Page.SetSpaces(spaces, active_id)`, sent with the
tree and when the list changes; `PageHandler.SwitchSpace(id)` and
`AddSpace()`. When the window switches, the handler moves to the new space's
model and sends a fresh tree.

Right-clicking a space button, or double-clicking the space name, opens the
space's editor in a bubble beside the sidebar, pointing at what was clicked
(upwards from the switcher, downwards from the name):
`chrome://compass-space-editor/?id=<space>` (`ShowSpaceEditorBubble()`,
`browser/ui/views/space_editor_bubble/`, `browser/ui/webui/space_editor/`,
`resources/sidebar/space_editor/`; `PageHandler.EditSpace(id, rect)`). It
has the downloads bubble's look, as the share bubble does (sync.md, "UI
(desktop)"; `ShowCompassBubble()`, `compass::BubbleLook`): the window's
space's tint, captioned cards, 320 wide. From the top: the name (the
bubble's title; Enter renames and closes), Theme (with a chip of the
space's colors; the theme editor, below), Icon, then a Space card with
"Archive Today tabs after", Profile (slice 3) and "Sync to your other
devices" (sync.md), then Share… and Delete space. Delete and turning sync
off ask inline (a bubble has no dialogs); the last space can't be deleted.
Esc goes back from the theme editor or the emoji picker, else closes the
bubble. Its handler (`SpaceEditorPageHandler`) edits through the same
helpers as the sidebar's and the settings window's (`space_mojo.h`), and
follows the space through the same observers as the switcher
(2026-11-26; before that, a menu in the sidebar page, over the bottom of
the sidebar). The color (`SpaceColor`, saved as
`"color"` in the file, see below) tints the sidebar's background and the
space's button. Grey, the default, doesn't
tint. `SpaceList` relays name and color changes of any space
(`OnSpaceUpdated()`), so every window's switcher follows. Mojo:
`RenameSpace()`, `SetSpaceColor()`, `DeleteSpace()`, `MoveNodeToSpace()`.

### The row of spaces

With the toolbar hidden the row has the menu button at its leading edge and
"+" at its trailing one, and the spaces are centered between them, with the
same 38px kept on both sides. With the toolbar, which has the menu button,
nothing is kept: "+" comes right after the last space, as big as one (24px),
and the group is centered over the whole width (#100: the menu button's place
stayed empty and the row wrapped early). Either way the gaps shrink from 6px
to 2px before the row wraps (`column-gap` in `resources/sidebar/app.css`,
from `--count`): at a 280px sidebar, ten buttons instead of six spaces with
the toolbar, and seven spaces without it. Test:
`CompassSidebarBrowserTest.SpacesRowFillsBeforeWrapping`.

### Space colors

The tint is native, not the page's: `SidebarTint` (sidebar_tint.cc), the
first child of the vertical tab strip region, ignored by its layout, paints
the window's space color at 14% over the region's frame-colored background,
clipped to that background's shape, and follows the region's bounds. So the
header, the page (whose background is transparent) and the margins around
it are one color. A tint drawn by the page stopped at the page's edges: the
header above it and the region's margin below it stayed frame-colored.
`InstallSidebar()` adds it. It repaints when the window switches spaces
(`WindowFeatures::Observer`) or its space's color changes
(`SpaceList::Observer`).

A space can have any color, not only the palette's (for Arc's themes). `SpaceColor` is a value: grey (no tint) or an opaque `SkColor`.
The palette is its constants (`SpaceColor::kBlue`, ...) and
`kSpaceColorPalette`, mirrored by the page's `SPACE_COLORS`
(resources/sidebar/colors.ts) for the theme editor's palette. Mojo carries `SpaceColor? color` as
`{red, green, blue}`, null for grey. The file saves a palette color by name
(`"blue"`, so older builds still read it) and any other as `"#rrggbb"`;
a color it can't read stays grey. Any color is picked in the theme editor
(below): on its pad, or with its color well (an `<input type="color">`,
Chromium's color picker). While a color is dragged, the page passes one on
every 50 ms (`CUSTOM_COLOR_MS`), since each one reseeds the window's theme. Arc's
spaces come in with their theme's exact mid tone (arc-import.md).

The tint fades over 280 ms (`gfx::LinearAnimation`, eased out, blending
premultiplied with `gfx::Tween::ColorValueBetween()`, so a grey space fades
the tint out rather than through black) whenever the window's space or its
color changes. While a swipe pulls in another space, the tint is the blend
of the two colors at the swipe's progress (next section), with no fade.

### Gradients

A space with a color can go on to one or two more (as Arc's gradient
themes): `SpaceModel::gradient()`, the colors after `color()`, at
most `kMaxSpaceGradientColors` (3) in all. Grey has none, and turning a
space grey drops it. The color stays the window's theme seed. Saved as
`"gradient": ["pink", "#010203"]` after `"color"`, left out when empty;
mojo `Space.gradient`, `SetSpaceGradient(id, colors)`. Moving a space to
another profile keeps it.

`SidebarTint` paints three stops evenly spaced (a plain color three times,
two colors with their blend in the middle), each at the tint's 14%, as one
linear gradient from the window's top left corner to its bottom right, in
widget coordinates: the region's tint and the frame's are two views but one
gradient, and both repaint when the window resizes. Fades and swipes blend
stop by stop, so a gradient fades into a plain color or another gradient. The
gradient is dithered: at 14% it spans only a few levels of each channel
across the window, and without dithering each level showed as a band 50-100
DIP wide.
The little window's frame keeps the space's color only. The space editor's
theme chip shows the same three stops, diagonally (`--space-color`,
`--space-color-2`, `--space-color-3`). The switcher's buttons show no color:
just the icon, emoji or letter, dimmed, the window's space at full opacity on
a soft rounded square of the text color. (Until December 2026 it had no
background, and was hard to tell apart among similar icons: Discord #ideas.)
Symbols are 18px, letters 14px and emoji 11px (nudged up half a pixel),
which look about as big; even sizes sit on whole pixels in the 24px
buttons. The + is drawn (a "+" character sat 1.25px below the others).
Other spaces' emoji are a silhouette in the text color, as their symbols
and letters are (the glyph's fill transparent over a text shadow in
`currentColor`; `color: transparent` would make `currentColor` transparent
too), and fade into their colors in 240 ms when their space becomes the
window's.

Arc: a `blendedGradient` theme with two or more `baseColors` gives the
space its first base color as color and the next ones as gradient; other
themes the mid tone (arc-import.md). Intensity and grain: next section.

**Tests:** `SpaceModelTest.GradientsNeedAColor`,
`SidebarSerializerTest.RoundTripsGradients`, `PlainColorsSaveNoGradient`,
`SidebarPageHandlerTest.SetsSpaceGradients`,
`ArcSidebarTest.GradientsComeFromTheirBaseColors`, browser tests
`TintPaintsAGradient` and `ThemeEditorEditsTheSpace`.

### Intensity and grain

Two per-space settings from Arc's theme modifiers, 0 to 1,
for plain colors and gradients alike (not grey): `SpaceModel::intensity()`
and `grain()`, clamped, NaN ignored. Saved as `"intensity"` and `"grain"`
only when not the defaults; mojo `Space.intensity`/`grain`,
`SetSpaceIntensity()`, `SetSpaceGrain()`; kept when the space moves to
another profile.

- Intensity: the tint's opacity is `kMaxSpaceTintOpacity` (110%) times
  it, capped at 100% (`SpaceTintOpacity()`), the iOS app's curve, so a
  synced intensity looks the same on both. The default,
  `kDefaultSpaceIntensity` 0.31, gives about 34%. Arc's usual 0.8 is about
  88%; Arc's maximum is 1, as here. Flat over the window like Arc's. The
  window's theme seed doesn't change with it.
- Color: like Arc, the tint doesn't paint the space's color as it is but
  at 72% of its saturation and 4% darker (`ToTintColor()`, the iOS app's
  `RGB.tint`). Measured at full intensity, Arc shows a stored #6cbad9 as
  #75aec4 in the sidebar, which this gives within a level. Only one intensity was measured, so the curve below 1 is
  ours. The theme seed stays the stored color.
- Text: in automatic mode, a tint strong enough to decide how light the
  frame is in both modes picks the window's mode (`GetTintColorMode()`, the
  iOS app's `SpaceTheme.colorScheme`), as Arc's `contentOverBackgroundAppearance`:
  the tint's average luma over a light (0.94) and a dark (0.13) frame, both
  above 0.5 → light, both below → dark, else the system's. The default
  intensity leaves the system's; a light color at full intensity is light.
  That mode (or the space's Mode, or the system's) only sets the frame
  under the tint. The text checks contrast instead (`GetTintTextMode()`,
  the iOS app's `SpaceTheme.textScheme(over:)`): the tint's colors
  averaged and laid over that frame color, dark text where the blend
  contrasts more with black than with white (WCAG ratios), light text
  otherwise. The window takes the text's mode, so menus and the page's
  colors follow it; where it isn't the frame's, the tint paints the frame
  color of the frame's mode under itself. A dark tint in light mode gets
  light text. Not off the record or under an extension theme.
- Grain: a 128 px tile of grey noise (fixed sequence, built once) over the
  tint, in the tint's shape, blended as an overlay (grey 128 leaves the
  color, so hue stays), at up to 11.5% (`kMaxGrainOpacity`: about 5 levels
  of luma, as measured in Arc at full grain and intensity; the iOS app's
  `SpaceTint.maxGrain` is the same). One grain per
  physical pixel, tiled in widget coordinates so the region's tint and the
  frame's line up. That maximum was measured on a 2x display; below 2x a
  grain is a bigger pixel and shows more (a 27" 2560x1440 monitor at 100%
  next to a MacBook's), so the opacity is multiplied by
  `GrainScaleMultiplier()`: 1 from 2x up, the scale over 2 below, never
  under `kMinGrainScaleMultiplier` (0.5, at 1x). The empty page does the
  same with `devicePixelRatio` (`empty.ts`).

Both blend in fades and swipes with the colors (`SidebarTint::Look`). The
theme editor sets them (below). Arc:
`modifiers.intensityFactor` as is, `noiseFactor` as grain when
`overlay` is `"grain"`, from `blendedGradient` or `blendedSingleColor`.

**Tests:** `SpaceModelTest.IntensityAndGrainStayInRange`,
`SidebarSerializerTest.RoundTripsIntensityAndGrain`,
`PlainColorsSaveNoGradient`, `SidebarPageHandlerTest.SetsSpaceIntensityAndGrain`,
`ArcSidebarTest.GradientsComeFromTheirBaseColors`,
`PlainColorsKeepTheirIntensity`, browser test `TintPaintsAGradient`.

### Translucency

Like Arc's translucent sidebars, a space can let what's behind the window
show through the sidebar and the frame around the page, blurred:
`SpaceModel::translucency()`, 0 (opaque, the default) to 1, clamped, NaN
ignored, for any space, grey too. Saved as `"translucency"` only when above
0; mojo `Space.translucency`, `SetSpaceTranslucency()`; synced
(sync.md, "Space themes"); kept when the space moves to another profile.

- The backdrop is the system's: macOS's sidebar material
  (`NSVisualEffectView`, `NSVisualEffectMaterialSidebar`, blended behind the
  window, gray while the window is inactive, as Finder's), and Windows 11's
  Acrylic (`DWMSBT_TRANSIENTWINDOW`; upstream already gives windows without
  a redirection bitmap Mica, `DWMSBT_MAINWINDOW`, which only shows the
  wallpaper's color). Both in the window's mode, which the space can set
  apart from the system's (`NSAppearance`, `DWMWA_USE_IMMERSIVE_DARK_MODE`).
  `SetWindowBackdrop()` (window_frame_mac.mm, window_frame_win.cc) adds it
  and makes the window and its compositor non-opaque.
- The frame's tint (the browser view's `SidebarTint`) paints the frame
  color at 1 − translucency, and the space's colors and grain over it as
  strong as before: at 1, only the tint lies over the material.
- The rest stops painting the frame color while the frame is translucent
  (`IsFrameTranslucent()`, a property on the browser view): upstream's
  layout clears the region's background and the card's corners as its own
  glass frame does (`frame_color.opacity` 0, layout patch), so the region's
  tint, scaled by its background's opacity, paints nothing and the frame's
  shows through. The macOS frame view skips its
  fill, and the Windows one its title bar's; on Windows the browser's
  window tree host asks the compositor to clear to transparent
  (`ShouldWindowContentsBeTransparent()`).
- The sidebar shown on hover (collapsed, over the page) lies on the page,
  not on the window's backdrop, so it can't show the system's material: the
  page shows through it instead, blurred as Acrylic does
  (`UpdateHoverMaterial()`, window_frame.cc, from the layout patch: the
  region's layer gets a 30 DIP background blur, clipped to its rounded
  corners, and its frame color goes down to 60 % at full translucency, so
  text reads over any page). The space's colors stay as strong
  (`GetHoverTintOpacity()`). On macOS too (issue #74).
- The amount is part of the tint's look, so it fades with the colors on a
  space switch and follows a swipe. The window turns translucent as soon
  as it paints or fades toward any, and opaque once it's at 0: the frame is
  painted opaque first, and the backdrop goes once that frame is on screen
  (`RequestSuccessfulPresentationTimeForNextFrame()`), or the window would
  show what's behind it for a frame.
- Not in fullscreen, off the record, or under an extension theme
  (`CanBeTranslucent()`), and not on Linux, or on Windows before 11 22H2 or
  without DirectComposition (`IsWindowBackdropSupported()`): the space's
  value is kept and shows on the devices that can.
- Text keeps its mode from the frame color under the tint
  (`GetTintTextMode()`), as if opaque; the material is about as light.

The theme editor sets it (below). Arc stores `isVibrant` and
`translucencyStyle` in a theme, but every theme in the file we have says
`true`/`"light"` whatever the window looked like, so imports leave
translucency at 0. The phones keep the value as received.

**Tests:** `SpaceModelTest.TranslucencyStaysInRange`,
`SidebarSerializerTest.RoundTripsTranslucency`,
`CompassSpacesSyncBridgeTest.SpaceThemesRoundTrip`,
`SidebarPageHandlerTest.SetsSpaceIntensityAndGrain`, browser test
`TranslucentSpaceShowsTheBackdrop`.

### Empty pane

As in Arc, the empty pane (chrome://compass-empty, what a window with
nothing else to show shows) paints the space's tint rather than a plain
page: the gradient's stops corner to corner over the frame
color (`--color-frame-active`), as opaque as the intensity says, and the
same grain tile at the same opacity, one grain per physical pixel. Its color
is Arc's pane shade, 66% saturation and 1.5% lighter (`TintSurface::kPane`;
Arc showed #6cbad9 as #82b6ca there, against #75aec4 in the sidebar). The
handler sends the page `EmptyPage.SetTint()` when the page binds, on a
space switch and on every change to the window's space, so the theme
editor shows live. No blend during swipes. A grey space keeps the page's
own background. Test: `CommandBarBrowserTest.EmptyPaneTakesTheSpaceTint`.

### URL pill

The sidebar header's URL pill is a faint wash over the tint, as Arc's, so
the space's color shows through it: 4.7% black when the
frame is light, 7.8% white when it's dark (`GetPillWash()` in
sidebar_header.cc). Arc's is about 4.5% black over the sidebar's tint. Icons in it blend against the wash over the frame color.
The little window's pills keep the location bar's color.

### Theme editor

The space editor's Theme row (with a chip of the space's colors)
opens the theme editor in the bubble's place (laid out after Arc's):
`<compass-theme-editor>` (`resources/sidebar/theme_editor.{ts,html.ts,css}`),
which sends its edits to the editor's handler. "‹" or Esc goes back to the
editor. From the top:

- Mode: automatic (sparkles), light (sun), dark (moon), hand-drawn
  glyphs. `SpaceModel::appearance()` (`SpaceAppearance`), saved as
  `"appearance": "light"|"dark"` (auto left out), mojo
  `SetSpaceAppearance()`. `SidebarTint::UpdateWindowTheme()` sets
  `Widget::SetColorModeOverride()`, so the browser's UI (frame, sidebar,
  menus, WebUI) takes that mode. Web pages keep the system's, whatever
  the space's mode: `GetPreferredColorScheme()` (patched in
  chrome_content_browser_client.cc) gives every non-WebUI page the
  system's `prefers-color-scheme` and a root scrollbar to match, as
  upstream does only off the record. Off the record stays dark. Arc's equivalent wasn't found in its file, so imports
  stay automatic.
- The pad: the space's colors as dots, hue as the angle round the center
  (red at the top, clockwise) and saturation as the distance (to 42% of
  the pad's half size). The big dot is the color, the small ones the
  gradient. Dragging a dot keeps its lightness; dragging the big one turns
  and pushes the others by as much, so the gradient keeps its shape (Arc's
  "analogous" wheel). A press on the pad moves the big dot there; on a grey
  space it makes the first color, at 55% lightness. Arrow keys on a dot:
  hue ±5°, saturation ±5%. − and + under the dots: one color less or more
  (the new one 40° on from the last), 1 to 3.
- Palette: ‹ › between the colors (grey and the eight) and eight gradients
  (`GRADIENT_PRESETS` in colors.ts) plus a color well for any main color.
  A palette color replaces the gradient.
- The wave (intensity): a wave up to the thumb, growing with the value,
  flat after it; and the dial (grain): ticks lit up to the value, dragged
  up or right. Under them, translucency: a pane over another and a bar
  that fades as it fills. All three are `role=slider` with arrow, Page and
  Home/End keys.

What's dragged shows at once (the editor's own copy until the browser's
space matches, or 600 ms after letting go) and goes to the browser every
50 ms. Color helpers are in `resources/sidebar/colors.ts`.

**Tests:** `ThemeEditorEditsTheSpace` (palette, + and −, a dot's keys and
the big dot taking the gradient along, the gradients' page and any color,
the wave, the dial and dark mode, Esc),
`SidebarSerializerTest.RoundTripsAppearance`,
`SidebarPageHandlerTest.SetsSpaceIntensityAndGrain`.

### Space icons

A space can have an icon (as in Arc), which its switcher button
shows instead of the name's first letter: an emoji or a symbol (a glyph
of the catalog). The space editor lists them under Theme: "no icon" (the
letter), the first 28 glyphs (the symbols spaces had before the catalog),
a "More symbols" button (the space's glyph when the row doesn't have it,
else a plus) that opens the glyph picker, and an emoji button (the
space's emoji, or a smiley) that opens the emoji picker, both in the
bubble's place, as Theme does; the settings window's Spaces pane and the
welcome page open them below the icons. The two buttons are filled circles,
so they don't read as icons to choose, until they show the one chosen.

The glyph picker (`<compass-glyph-picker>`, `resources/sidebar/
glyph_picker.ts`) has a search field and every glyph in its category's
section ("Places", "Work & study", ...). Every word typed must start a
word of the glyph's label (the page's language and English), its name or
its category's label; accents don't matter. Sections without results are
left out; "No symbols found" when none is left. The glyphs are one radio
group with one tab stop (the chosen glyph, or the first): Down from the
search goes into it, Left and Right move through it, Up and Down to the
nearest glyph of the row above or below (Up from the first row back to
the search), Home and End, Enter or Space picks. Enter in the search picks
the first result; Esc clears the search, then goes back. The chosen glyph
is Bold and scrolled into view. It fires `glyph-pick` with `{name}`; the
hosts set the icon. Labels are the catalog's, in the UI's language
(`uiLocale` in `loadTimeData`), English for one Compass isn't translated into. The search
also takes English words, and a Chinese one anywhere in a label.

The emoji picker (`<compass-emoji-picker>`, Compass UI's
`web/emoji_picker.ts`, served as `/compass_ui/emoji_picker.js`) has a
search field, the groups as tabs (smileys, people,
nature, food, travel, activities, objects, symbols, flags) and the group's
emoji, or the search's results across all of them: every word typed must
start a word of the emoji's name or CLDR keywords, names that start with
it first, at most 120. Enter picks the first result, Down goes into the
grid, the arrows move in it and Up from its first row goes back. An emoji
typed or pasted in the field (macOS's Fn E / Ctrl Cmd Space picker types
there) is the only result, its first grapheme (so ZWJ sequences and flags
stay one). Esc clears the search, then goes back to the menu. Picking sets
the icon and goes back. It fires `emoji-pick` with `{emoji}`; the hosts set
the icon. Its words come from the host (`.labels`, which
`resources/sidebar/emoji_picker_labels.ts` makes from Compass's strings),
English in the kit until then.

Its emoji are Compass UI's `web/emoji_data.ts`, which its
`tools/update_emoji_data.py` generates from Unicode's emoji-test.txt (order
and groups) and CLDR's English annotations (names and keywords): the
fully-qualified emoji up to Emoji 15.0, without skin tone variants (1870).
Pages draw emoji with the system's font, and later ones are missing from
macOS 13's and Windows 11's. The file (95 KB) is imported when a picker
first opens. Windows has no flag emoji, so the picker leaves the flags out
there. Licensing: Compass UI's `emoji/` (Unicode License V3), listed on
the licenses page.

`SpaceIcon` (space_model.h) is none, an emoji (non-empty UTF-8 of at most
64 bytes, no whitespace or controls) or a symbol name (`[a-z0-9_-]`, at
most 32; any such name is accepted, known or not). The handler drops invalid ones, as does the file reader. Saved as
`"icon": {"emoji": "🚀"}` or `{"symbol": "travel"}`, left out for none.
Mojo: `union SpaceIcon { string emoji; string symbol; }`, `Space.icon`,
`SetSpaceIcon(id, icon?)`. Moving a space to another profile keeps it.

The symbols are Compass's glyph catalog, `ui/space_glyphs/
space_glyphs.json` (name, Solar icon, category, and a label in each of
Compass's languages), from which `tools/solar_icons.py` generates each platform's table
([icons.md](icons.md)): `SPACE_GLYPHS` and `SPACE_GLYPH_CATEGORIES` in
`resources/sidebar/space_glyphs.ts` for the pages (looked up through
`space_icons.ts`: `findSpaceGlyph()`, `QUICK_SPACE_GLYPHS`,
`glyphLabel()`), and `compass::space_glyphs::kGlyphs` in
`browser/ui/views/sidebar/space_glyphs_table.h` for native menus
(`space_icon_image.cc` wraps each path in a `gfx::VectorIcon` once). The
pages draw each with its Solar icon (`space-<name>`): Linear, and Bold for
the active space in the switcher and for the chosen glyph in the pickers;
native menus draw the Linear one. Arc's own symbol artwork isn't copied: an Arc
symbol becomes the Compass one closest in meaning (`ArcSymbolToCompass()`:
planet → globe, github → code, colorPallete → palette, ...), or none.
Saved names must not change; a name the page doesn't know (a later
version's) shows the letter.

The command bar's space results show it (`Result.space_emoji` and
`space_symbol`, drawn as the switcher does), and so does the little
window's "Open in space" picker ([little-window.md](little-window.md)).

Android has the same icons, from the same files (android.md, "Space
icons"): `tools/solar_icons.py` writes its glyphs from
`ui/space_glyphs/space_glyphs.json`, and Compass UI's
`tools/update_emoji_data.py` its emoji with the desktop's. iOS draws the glyphs with the same Solar icons (image sets from
`space_glyphs.json`, ios.md, "Space icons"), and its onboarding picks
one from the quick row or a searchable glyph picker; it has no emoji
picker yet.

Not done: the space name at the top; skin tones and recently used emoji
in the picker; names and keywords in other languages than English.

"Move to Space" has each space's icon beside its name
(`FillSpacesMenu()`); a space without one has its name only.

**Tests:** `SpaceIconTest.*`, `SpaceModelTest.NotifiesIconChanges`,
`SidebarSerializerTest.RoundTripsIcons`, `UnreadableIconsAreLeftOut`,
`SidebarPageHandlerTest.SetsSpaceIcons`, `ArcSidebarTest.SpaceIcons`,
`CommandBarPageHandlerTest.SpacesCarryTheirIcons`;
`SpaceEditorRenamesSetsIconsDeletes` picks a symbol and an emoji (searched
for, and typed in the search), `SpacesPaneEditsAnyProfile` one in the
settings window; Compass UI's `tools/tests/test_update_emoji_data.py`.

### Window theme

The space color also themes the window, as Arc does. `SidebarTint` sets it
as the window's theme seed with upstream's
`Widget::SetUserColorOverride()`, which `BrowserWidget::GetColorProviderKey()`
applies after the profile's theme (as an accent color). Chrome then derives
the window's colors from it as it does for a profile's "Customize Chrome"
color: the frame and the region's background, the header's pill, menus,
bubbles and the WebUI pages in the window. No patch is needed. Grey clears
the override, so the window has the profile's theme. Off-the-record
windows and profiles with an extension theme keep their own colors.

It's set when the tint is added to the window, when the window switches
spaces and when its space's color changes. Not during a swipe: a new seed
rebuilds every color in the window, too slow for each wheel event, so the
swipe doesn't change the theme, which changes when the switch lands. The
swipe blends the frame color instead: the tint's look carries a base color
while it blends (`SidebarTint::Look::base`), the frame color each space's
theme would give (`GetFrameColor()`, from the color provider the manager
caches for that key), painted under the tint; after the switch it blends on
to the new theme's color with the tint's fade, then the theme paints it
again. Before, only the tint blended and the frame color jumped as the
switch landed.
The tint stays on top, 14% of the color over the themed region.

The sidebar, command bar and placeholder pages read the theme through
`chrome://theme/colors.css`, built from their WebContents' color provider,
which is the window's. They start upstream's `ColorChangeUpdater`, which
reloads that style sheet when the window's colors change; without it the
page kept the colors it loaded with (a grey active row on a blue sidebar).

Upstream's tab group "focus mode" sets the same override from the tab strip
controllers. Compass doesn't mirror tab groups, so it doesn't clash.

**Tests:** `SidebarSerializerTest.SavesCustomColorsAsHex`,
`UnreadableColorsStayGrey`; `ThemeEditorEditsTheSpace` (palette swatch,
then the color well). `WindowThemeFollowsTheSpace`: the override and the frame color
follow the space's color and a switch, not a swipe; grey goes back to the
profile's frame color; the sidebar page's colors change with it; an
off-the-record window isn't themed.

### Swiping

A two-finger horizontal swipe on the sidebar pulls in the next space
(fingers to the left) or the previous one, as in Arc. The browser decides,
not the page (`CompassSidebarView::PreHandleGestureEvent()`), so vertical
scrolls never wait for the page's script:

- A trackpad scroll whose begin goes sideways is a swipe: the page gets it
  as `Page.Swipe()` (begin, updates, end) and its updates never scroll.
  The scroll's begin and end still go on to the page: the input router
  counts a scroll as started only once its begin reaches the page, and
  sends an end only for one it counts. Taking them too made it send a
  begin before every update, which restarted the swipe, and never an end,
  which left the page mid-swipe and its entries unable to scroll
  (`SwipesEndThroughTheWheelQueue`). The momentum after the fingers lift
  is swallowed the same way. On macOS the momentum goes on in the same
  scroll (Chromium's `MouseWheelEventQueue` marks its updates
  `kMomentum`), and the scroll's end comes only once it dies down, up to a
  second or more later: the first momentum update is the fingers lifting,
  and ends the swipe there. Ending it at the scroll's end left the entries
  waiting at the sidebar's edge for that second before the switch, and the
  swipes made meanwhile were lost to the slide still pending (a third of a
  user's quick swipes, 2026-11-21). A swipe that starts while a slide only
  finishes its animation (the browser has switched and the new tree is
  there) ends that slide at once and goes on from there. A swipe the page hears nothing more about for
  3 s goes back (`SWIPE_IDLE_MS`).
- Each space's entries keep their scroll position: the page remembers it
  when the window leaves a space, the space's preview shows its entries
  scrolled there, and the switch puts them there (the top, the first time).
- The window's name and entries (`#spacePane`, inside `#stage`, which clips
  them at the sidebar's edges) move with the fingers. The space being
  pulled in comes in next to them: a `<compass-sidebar-preview>`, which
  renders a tree from `PageHandler.GetSpaceTree()` in its own shadow root,
  inert. The previous and the next space's previews are always built,
  waiting just past the stage's edges (`side`), so a swipe never shows one
  empty or loading favicons. The page refetches every other space's tree
  when the spaces, the window's tree or its entries' set change, and when a
  swipe starts; the space just left keeps the tree it showed. The previews
  change only between slides. They show what the switch will: the entry it
  will show is highlighted (`PredictShownEntry()`, step 5 above, sent as
  the tree's `active_id`); a space with nothing open highlights nothing,
  as the empty tab has no entry. Past the first or the last space the entries
  only give a little (rubber band, at most 32 px).
- Each frame, `PageHandler.PreviewSpace(id, progress)` tells
  `WindowFeatures::SetSpacePreview()`, and `SidebarTint` paints the blend.
- The entries follow the fingers all the way, up to the sidebar's width,
  and the switch is decided as they lift: past half the width it switches;
  past a quarter it switches unless the fingers were bringing it back;
  short of that it goes back (and the tint fades back). Switching at half
  the width while the fingers still moved took the swipe out of their
  control. Switching animates the rest of the way and calls
  `SwitchSpace()`. Once the new tree has arrived and the
  preview is in place, the live pane, now showing it, takes the preview's
  place. A switch the browser hasn't confirmed in 2 s is undone.

A click on a space button slides the same way at once, from zero: a space
further away than a neighbor first takes that side's preview, from its
cached tree. In both cases the page drives the tint through
`PreviewSpace()` frame by frame along the slide, and calls `SwitchSpace()`
once the slide's first frame is out, since switching keeps the browser busy
for a moment; once the browser has switched, it fades the tint itself.

Kept cheap for low-power Macs:

- Other spaces' trees are fetched in one round per moment
  (`refreshPreviews_()`: a switch sends `SetSpaces()` and `SetTree()`), only
  the neighbors' as a swipe starts, and a tree that comes back unchanged
  (compared serialized) renders nothing; the previews re-render only when
  one of them changed.
- While the stage slides, the live pane and the previews are on layers of
  their own (`will-change`), so the transforms and opacities a swipe writes
  every frame composite instead of repainting every entry.
- The tint skips repaints that wouldn't change it: it covers the window,
  so each one rasters the whole window.

Switches from elsewhere (Ctrl+1–9, a new or deleted space) slide too: when `SetSpaces()` names another active space, the page waits for
its tree; then a copy of the old pane (in a shadow root of its own, like the
FLIP copies in sidebar.md, "Motion") slides out while the live pane slides
in, from the right for a later space and from the left for an earlier one.
The favorites stay put: they're the profile's. `prefers-reduced-motion`
turns the slides off, and `gfx::Animation::ShouldRenderRichAnimation()` the
tint's fade.


## Blank windows

New Blank Window (#102) opens a window apart from the others: no favorites,
no Pinned, no spaces, on an empty tab and with the sidebar hidden. It uses the
profile, so its logins; it isn't incognito, and its pages are in the history.
Its tabs aren't saved, synced, archived or restored, and close with it. It's
in the File menu and the app menu after New Incognito Window, in the command
bar, and in Settings › Shortcuts, with no keys by default
(`kNewBlankWindowCommand`, `OpenBlankWindow()`).

The window has a `SpaceModel` of its own, beside the profile's list rather
than in it: `SpaceList::AddWindowSpace()`. `FindSpace()` and `FindSpaceOf()`
find it, so what acts on an entry works as anywhere; `spaces()` doesn't have
it and observers don't hear of it, so the store, sync, the archive, the
switchers, link rules and the AI tools don't know it. It has the active
space's colors, as they were when the window opened. It goes once the window
is gone (`WindowFeatures::RemoveOwnSpaces()`).

`WindowFeatures::is_blank_window()`:

- The window never shows another space, and no window shows its
  (`SwitchWindowToSpace()` returns null, `GetSwitchableSpaces()` is empty).
  New Space, Add to Favorites, Tidy and other spaces' entries in the command
  bar aren't offered. Move to Space is: it's how a tab is kept.
- It doesn't become the profile's active space, and links from other apps
  and entries opened from elsewhere skip it (`FindLastActiveWindow()`).
- Cmd+Z and Cmd+Shift+T bring back what was closed in it, and only that
  (`WindowFeatures::closed_entries()`). Closed, it isn't in Chromium's list of
  closed windows (`UnloadController`, patch).
- Its sidebar has Today without the archive button, and the bottom row has
  only the menu button, or isn't there when the toolbar has that
  (`Space.blank_window` in `sidebar.mojom`).

Tests: `SpaceListTest.WindowSpacesAreBesideTheList`,
`CompassSidebarBrowserTest.BlankWindowIsApart` and `.BlankWindowUndoesItsOwn`,
`CompassMainMenuBrowserTest.NewBlankWindow`.

## Slice 3: spaces with other profiles

As in Arc, the switcher is one list of spaces in the user's order, and each
space is assigned to a profile: its tabs, cookies, history and favorites are
that profile's. A window can switch to any space. Switching to a space of the
window's own profile rebinds, as before. Switching to one of another profile
swaps the window.

### The list

- `SpaceDirectory` (`browser/window_sync/space_directory.h`), browser-wide,
  keeps the order of the spaces and which profiles have spaces (listed
  profiles), in `Compass Spaces.json` in the user data directory:
  `{"version": 1, "profiles": [<profile directory name>], "order": [<id>]}`.
  A space's entries stay in its profile's `SpaceList` and sidebar file.
- It loads the listed profiles when first used and holds a
  `ScopedProfileKeepAlive` for each (a new `kCompassSpaces` origin, patch): a
  profile whose last window swapped away would otherwise be destroyed
  (`kDestroyProfileOnBrowserClose`), with its parked tabs.
- A profile is listed once a normal window of it opens (from upstream's
  profile menu, say) or a space is assigned to it, and stops being listed when
  its last space goes. New spaces join at the end of the list; a space moved
  to another profile keeps its place. Spaces a profile's file brings in join
  once the file has loaded.
- Off-the-record, guest and system profiles are never listed. Off-the-record
  windows list their own spaces only.

### Assigning a profile

The space editor has a Profile picker: every profile upstream's profile menu
lists, and "New profile…", which creates one
(`ProfileManager::CreateMultiProfileAsync()`). `AssignSpaceToProfile()`
waits for the profile and its sidebar file to load, then
`MoveSpaceToProfile()`:

1. A space of the new profile with the same name, color, archive delay and
   archive goes right after the old one in the list.
2. The old space's live tabs can't change profile. They're unregistered and
   close, and their entries stay, unloaded.
3. Its entries move to the new space: the same nodes, as between spaces of a
   profile (`SpaceModel::MoveToSpace()`), with its last active entry.
4. Windows showing it swap to the new space (below). The new window loads
   the entry the space showed, so the page the user was on reloads in the
   new profile.
5. The old space goes. If it was its profile's last, the profile leaves the
   list, and gets a fresh "Home" for when a window of it opens again.

A profile new to the list (a new profile's) comes with the assigned space
only: the empty spaces it starts with are dropped. The link rules that name the
space go along ([link-routing.md](link-routing.md), "Several profiles").

### Moving entries to another profile

An entry can move to a space of another listed profile (#71):
`MoveEntryToProfile()` (`browser/window_sync/move_entry_to_profile.h`), from
"Move to Space" and by dragging it onto the space's button. It's one entry's
version of assigning a space: the same node goes over
(`SpaceModel::MoveToSpace()`), so its name, pinned URL, icon and ID stay, and
its page loads again in the other profile, with that profile's sign-ins. A
pinned entry goes to the end of Pinned there, a Today entry to the end of
Today, as within a profile. The window stays on its space.

1. Pages that ask before they close ask first (`LeavePage()`): with "Leave
   site?" refused, nothing moves. A split asks for one pane after another; if
   the user stays on one, the panes that had closed open again and the split
   stays.
2. Windows that show one of its tabs show another (`ShowTabsOtherThan()`, as
   for a move within the profile).
3. Its tabs let go of the entry (`TabStripBridge::DisownClosingTab()`), which
   takes the page they show, and it moves.
4. The page opens there in the background: in a window showing the space, else
   in that profile's parking window, so it's loaded when the user gets there.
5. The tabs here close.

What each kind does:

| Entry | |
|---|---|
| Tab, pinned tab | As above. The page is the one it showed; a pinned tab's pinned URL stays its pinned URL. |
| Unloaded entry | Moves, and stays unloaded. |
| Split | Its panes stay a split; the ones that were open open again. |
| Folder, tab tree | Moves whole; its entries arrive unloaded, as when a space is assigned, rather than load a folder's worth of pages. A live folder only goes to Pinned, as within a profile. |
| Several selected | Each in turn, in order. One that can't go stays. |
| Favorite | Not offered: Favorites are the profile's, and have no "Move to Space". |
| Shared with others ([sync.md](sync.md), "Rooms: clients") | Not offered: the room is in this profile's account. |

A page that would not be the same page there isn't offered that profile
(`CanReopenInProfile()`): an extension's page when the extension isn't on in the
other profile, a board (it's its profile's), and `blob:` and `filesystem:` pages,
which exist only in their tab. `chrome://`, `file://` and `data:` pages open again.
Dropped on the space's button, such an entry stays where it is.

What was typed in the page, its scroll position and its back history don't come along.
A space that doesn't sync needs nothing special: what moves out of it syncs from
where it goes, and what moves into it leaves the other devices, as within a
profile. Never to or from an incognito, guest or system profile.

### Swapping the window

A `Browser` belongs to one profile for life, and a tab can't move to
another profile's window, so a `Browser` can't change profile. A swap
builds the other profile's `Browser` and gives it the native window (D18).

`SwitchWindowToSpace(browser, profile, space)` (window_features.h) rebinds
when `space` is the window's profile's. Otherwise:

1. The old window begins swapping (`BeginSwap()`): its page stops taking
   requests and observing (`OnSwappedAway()`), frozen where its slide ended,
   and it can't swap again. The other profile's active space becomes `space`,
   so its next window opens there.
2. A normal window of that profile opens at the old window's bounds, in its
   state (maximized or fullscreen), without session restore, with the old
   window's sidebar width and collapsed state. Its `WindowFeatures` binds to
   `space`.
3. `WindowFeatures::EnterSpace()`, steps 3 to 5 of a switch: `space`'s
   parked tabs come in, and the entry it showed last is shown. A quick swap
   back, before the previous swap's old window has left (step 5), finds
   `space`'s tabs still in that window, not parked, so the new window opens
   on the empty tab. When the old window hands them over, the new one shows
   the space's last tab in its place (`OnSpaceTabsArrived()`), unless the
   person has already opened something from the command bar.
4. The swap presenter (`sidebar_swap.cc`, set by the views layer) never
   shows the new window. Once its sidebar page has the tree, the two
   windows' `BrowserView`s exchange native windows
   (`compass::BrowserViewExchange`): the shown NSWindow now holds the new
   profile's view, and the old view goes to the hidden one. The shown window
   keeps its last frame (a compositor lock) until the sidebar and the active
   page have painted, at most 750 ms. Same NSWindow, macOS Space and
   fullscreen. See [profiles-in-place.md](profiles-in-place.md).
5. `LeaveForSwap()`: the old window's tabs leave as in step 6 of a switch,
   all of them, favorites' tabs included: to another window showing its
   space, else to its profile's parking window. Blank pages close. The
   emptied window closes on its own. If its space goes before then (it was
   moved to another profile), its bridge goes, and it takes the space its
   profile falls back to.

In the page, a click on another profile's space slides like any other and
asks for the switch as the slide starts. The window keeps the page
(profiles-in-place.md, "One sidebar page"): the new window's handler sends it
the space's tree mid-slide, as within a profile, so the slide runs on in one
page. A swipe works the same way. The tint blends toward the new space's
color along the slide; the new window's tints go on from where the old
window's were.

### Deleting

`DeleteSpace()` works across profiles: windows showing the space go to its
neighbor in the list, swapping if that's another profile's. Only the list's
last space can't be deleted. A profile whose last space goes leaves the list.

### Reordering

Dragging a space button along the switcher moves the space: it drops before
the button it's over (the button's leading half) or after it, and a bar in
the gap shows where. The slots next to the space itself show nothing and
don't move it. The page calls `MoveSpace(id, index)`, the slot counted with
the space still in place, as `MoveNode()` does for entries. In a listed
profile's window it moves in `SpaceDirectory`'s order (any profile's space,
saved in `Compass Spaces.json`); the profile's own `SpaceList` keeps its
order. Off the record, it moves in the profile's `SpaceList`
(`SpaceList::MoveSpace()`, saved in the sidebar file). Every window's
switcher follows, the buttons glide to their places (FLIP, as entries do),
and Ctrl+1–9, swipes and slide directions follow the new order. Spaces of
listed profiles that aren't loaded keep their places in the saved order.

### Parking across profiles

A profile's parked tabs stay as long as any window can switch to them:
parking windows close when the last normal window of every listed profile
closes, not their own profile's last. Closing a window still hands its tabs
only to a window of the same space, and closes them if there's none.

### UI

`Space` (mojom) has `profile_id`, `profile_name` and `own_profile`, and
`SetSpaces()` also sends the profiles a space can be assigned to (none off
the record), refreshed when profiles are added, renamed or removed. A
button's tooltip names the profile once the list has more than one. "+" adds
a space of the window's profile. "Move to Space" lists the other profiles'
spaces after the profile's own, under "Reopen in <profile>", and an entry can be
dragged onto their buttons ("Moving entries to another profile"). Swipe previews and the
tint work for any space. Ctrl+1–9 follow the list. The command bar offers
every listed space, but only the window's profile's entries.

### Startup with several profiles

There's no profile picker at startup (`BrowserProfilePickerAvailabilityOnStartup`
defaults to disabled, `compass/browser/prefs/pref_defaults.cc`; policy can
still turn it on). The first window opens in the last used profile, as
upstream does without the picker. When the switcher lists spaces of more than
one profile, that window then shows the switcher's **first** space, in its
profile (`compass::MaybeShowFirstSpaceAtStartup()`, `startup_space.cc`):

- Only the process's first normal window, and only when the session isn't
  restored ("Continue where you left off" brings back the spaces the windows
  showed).
- It waits until the directory file and every listed profile's spaces are
  in (`SpaceDirectory::IsLoaded()`), at most 10 seconds, then calls
  `SwitchWindowToSpace()`: a rebind for a space of the window's profile, a
  swap for another profile's.
- With one profile the window keeps the space used last.
- Not once a link from another app has opened in a space (`KeepSpaceAtStartup()`,
  [link-routing.md](link-routing.md)): the window stays there.

### Restarting

A restart opens a window for each profile in local state's
`profile.last_active_profiles`, which `ProfileManager` writes with every
profile that has a window, hidden ones included. Other profiles' parking and
standby windows put every listed profile there, so a restart came back with
a window per profile. `compass::WatchLastActiveProfiles()`
(`last_active_profiles.cc`) takes out of the list each profile whose windows
are all hidden (parking windows, and windows swapped away: standby windows
and ones leaving for a swap), as `ProfileManager` writes it, and puts it back
when one of its windows shows again. It also updates the list after a window
opens or closes, is swapped away or comes back from standby, which
`ProfileManager` doesn't write for unless a profile's first window opens or
its last closes. As `ProfileManager` does, it stops once every window starts
closing: the list written then, with every window still open, is the one the
next start reads.

### Known gaps (slice 3)

- To extensions and the session, the window is another window after a
  switch to another profile (a new `windowId`): it is that profile's.
- Assigning a profile reloads only the page the space showed; its other tabs
  come back unloaded, and their page state is lost.
- Entries can't be dragged to a place among another profile's entries, only
  to its space.

## Known gaps (slice 1)

- A space with no name (only from files written before spaces were named)
  shows "•" in the switcher.
- Extensions see the parking window in `chrome.windows.getAll()`, as a
  popup.
- A parked page that calls `window.focus()` could show the parking window.
- After a restart, which space a window showed is told from its tabs (see
  "Restored windows"): one with only favorites or new tabs opens on the
  active space.
- The theme changes at once when the window switches spaces; only the
  tint fades. A change of the profile's theme to or from an extension theme
  applies at the next switch or color change.
- Deleting a space closes parked tabs without asking, even ones with
  beforeunload handlers.

## Tests

Serializer and store tests for version 2, version 1 files and the
provisional space; `WindowFeatures` tests for switching there and back (tabs
live in parking, the same tabs come back, blank tabs close), a switch to an
empty space, and hand-off between windows of different spaces; page handler
tests for the space list and the fresh tree after a switch; a browser test
that clicks a space button.

`SessionSpacesBrowserTest` restarts the browser: with tabs parked, with a tab
that was parked and came back, with two windows on different spaces, with one
that shows a favorite, and after dragging a tab out. It and
`CompassProfileSwitchBrowserTest.NewWindowAfterSwitchingBack` check that a new
window doesn't restore the session again.

Slice 2: model tests for moving between spaces and colors, `SpaceList`
removal and relayed changes, store round trips of colors, removals and moves,
handler tests for rename, color, moving an entry with its tab and deleting
(the window's own space, another one, not the last), and browser tests for
the menu, dragging onto a space and the shortcuts.

Slice 3: `SpaceSwapTest` (one list in order, profiles listed by windows,
moving a space to a profile reloading it there and keeping its place
(`LinkRoutingTest.RulesGoWithASpaceThatChangesProfile` for its link rules),
deleting a profile's last space, deleting the shown space swapping to its
neighbor, off-the-record windows, swapping and back, parked tabs outliving
their profile's last window), page handler tests (listing, previews, entries
kept from other profiles, swapping, assigning a profile), and the
`AnotherProfilesSpaceSwapsTheWindow` and `SpaceEditorAssignsAProfile` browser
tests.

Entries to another profile: `MoveEntryToProfileTest` (a tab, the shown one, the
only one, pinned with its URL and name, unloaded, a folder, a split, a window
that shows the space, never off the record, which pages can reopen),
`MoveEntryToProfileBrowserTest` (the page loads there; a page that asks, refused
and accepted, one pane of a split refusing), and the menu and drag in
`SidebarPageHandlerTest` and `CompassSidebarBrowserTest`.

Export: `SpaceExportTest` (folders, splits, saved URLs, escaping, the
browser's own pages left out, favorites first) and the `SpacesPaneExports`
browser test (the file written where the dialog says).

Reordering: `SpaceListTest.MovesSpacesBySlot`,
`SpaceSwapTest.ReordersSpacesAcrossProfiles` (and the saved order),
`SidebarPageHandlerTest.ReordersSpacesAcrossProfiles`, and the
`DraggingASpaceReordersThem` browser test (drop marker, a no-op slot,
Ctrl+1 following the order).
