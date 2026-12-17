# Compass's look for chrome://downloads and chrome://extensions

Status: desktop (Mac, Windows, Linux), phase 1, 28 November 2026. Based on
Chromium 157.0.8103.51.

## Goal

Upstream's downloads and extensions pages stay what they are (tabs, with
upstream's behavior, handlers and tests), but look like Compass rather than
Chrome: the settings window's colors, groups, rows and controls
(settings-window.md, "Visual design"), and for downloads the downloads
bubble's rows (downloads-bubble.md, "Look"). No Material cards, Google-blue
toolbar or controls.

Not goals: rebuilding the pages (as the settings window rebuilt settings),
or Android's chrome://extensions, which keeps upstream's look (below).

## How it's done

A Compass module adds its own sheets to upstream's elements at runtime, so
upstream's CSS files aren't patched and a rebase can at worst shift the look,
never conflict.

- **The module** (`resources/sidebar/page_look/page_look.ts`, in the
  sidebar's pak, served from each page's own data source under
  `page_look/` by `compass::AddPageLook()`). Each page's HTML loads it
  before its own module (patches to `downloads.html` and
  `extensions.html`), so it runs first. It wraps
  `customElements.define()`: each element named in its `SHEETS` table gets
  Compass's sheet for it after upstream's styles in its shadow root
  (`createRenderRoot()`, where Lit adopts its styles), and wins where they
  disagree. Shared cr-elements (`cr-toolbar`, its search field,
  `cr-button`, `cr-icon-button`, `cr-toggle`) get theirs on these pages
  only.
- **Tokens**: the settings window's colors and Compass UI's corner radii,
  the same sheets (`/compass_ui/window_colors.css`, `/compass_tokens.css`,
  which `AddPageLook()` serves and `page_look.ts` links, holding the first
  paint), then `tokens.css`: a document sheet on `html[compass-look]` with
  what only these pages need (`--floating`, `--warning`) and upstream's
  variables (`--cr-*`, `--color-*`, `--google-blue-600`, …) set from them,
  so what no Compass sheet reaches (dialogs, menus, links, checkboxes)
  follows. Custom properties reach every shadow root from there.
- **The space's color** (`compass.mojom.PageLookHandler`,
  `browser/ui/webui/page_look/page_look.mojom`). The module binds it and
  calls `SetPage()`; `PageLookHost` (a `DocumentUserData`) answers with the
  color of the space the tab's window shows (`SetSpaceColor()`, null for a
  grey space), and again when the window switches space, the space's color
  changes or the tab moves to another window, as `CompassEmptyUI` follows
  its window. The page sets `--space`, which tints the background and is
  the accent, as in the settings window. Mojo rather than `chrome.send()`,
  which WebUI's lint refuses in new code. It's a WebUI frame binder
  (`compass::PopulateWebUIFrameBinders()`, as upstream binds downloads' own
  handler), not a per-controller one, so upstream's controllers need no
  `BindInterface()`; `BindPageLookHandler()` binds it only for the main
  frame of a chrome://downloads or chrome://extensions WebUI.
- **Patches:** `downloads_ui.cc` and `extensions_ui.cc` call
  `compass::AddPageLook(source)` once they've made their data source; their
  `BUILD.gn` depend on `//compass/browser/ui:page_look_hooks` (the header
  only; defined in `:ui`, as the other hooks); the two HTML files load the
  module; `chrome_browser_interface_binders_webui_parts_desktop.cc` adds
  Compass's frame binders.

## Downloads

- The page is the window's tint (the space's color over the window
  background, as the settings window), with the title row (the page's name,
  no product logo) and the settings window's search field.
- Each day is a captioned group (the day is the caption) of translucent
  white rows, 12-pixel corners, hairlines from where the names start. Rows
  are separate elements in upstream's lazy list, so the module marks a
  day's first row (`first-of-day`, from upstream's `hideDate`), and the
  manager's sheet finds a day's last (the row before the next
  `first-of-day`, or the last) and sets `--group-end-radius` on it.
- A row: the file's icon, its name (not a blue link), where it came from
  and its state in the dimmed color, the progress as a thin accent bar,
  the actions (Show in Finder, the menu, Remove) as quiet icon buttons at
  its end; a download that's gone is dimmed.
- "Clear all" and the rows' buttons are pills; dangerous downloads' text
  is the danger color.

## Extensions

- The same background and title row; Developer mode's switch at its end,
  and its buttons (Load unpacked, Pack, Update) as pills under it.
- The sections' list (My extensions, Site permissions, Keyboard shortcuts,
  the Web Store) stays at the left, as the sidebar's tabs: rounded rows on
  the tint, the selected one a white pill with its icon in the accent.
- The extensions are rows of one group (apps in a second), not a grid of
  cards: the icon, the name and (developer mode) version, the description
  on at most two lines, warnings, then Details, Remove and the switch at the
  row's end. In developer mode a row also shows the ID and the views to
  inspect.
- The other views (details, errors, site permissions, activity log) are a
  group in the column instead of upstream's full-height card; their
  sections are divided by hairlines.

## Phase 2

- File previews in the downloads rows, as the bubble's (a picture's or a
  video's frame, a PDF's first page), from a small `chrome://` source over
  the bubble's `FileThumbnails`, in place of upstream's file icons.

## Android

chrome://extensions on Android loads the same HTML, so it asks for
`page_look/page_look.js`, which isn't served there (the sidebar's pak and
the space code are desktop only, so `AddPageLook()` isn't called): the
module fails to load and the page keeps upstream's look.

## Tests

`PageLookBrowserTest` (`browser/ui/webui/page_look/page_look_browsertest.cc`):
both pages load the module (`html[compass-look]`, a Compass sheet in a row's
shadow root) and get the window's space's color, and follow it when the
space's color changes.
