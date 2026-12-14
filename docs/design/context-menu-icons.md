# Context menu icons

Status: done on the desktop. Based on Chromium 159.

## Goal

An icon beside each item of a page's right-click menu, as Arc, Edge and
Safari show them, so items are told apart without reading every label. A
user with dyslexia-like reading difficulty asked for it (Discord #ideas,
"Visual aid").

## How

- `compass::AddContextMenuIcons()` (`browser/ui/context_menu/`) runs at the
  end of `RenderViewContextMenu::InitMenu()`
  (`chrome-browser-renderer_context_menu-render_view_context_menu.cc.patch`,
  through the header-only `//compass/browser/ui:context_menu_icons_hooks`).
  It gives every top-level item without an icon the one its command maps
  to: Chromium's own icons, as the app menu uses (back, forward, reload,
  save, print, view source and inspect, open in new tab or window,
  Incognito, save as, copy link, copy, cut, paste, undo, search, emoji,
  picture-in-picture, send to devices, QR code, cast, reading mode,
  translate), and Compass's items (Capture to Easel, Copy Text from Image).
  Items with an icon of their own (Lens, split view, extensions) keep it;
  items with none mapped (submenus, spelling suggestions, Select All, Redo)
  stay without.
- Windows and Linux draw a menu model's icons. macOS draws vector icons in
  context menus only with upstream's menu-simplification icon scheme, which
  also changes the items; `ui-menus-cocoa-menu_controller.mm.patch` lets
  them show regardless (`SetMenuItemIcon()`). This also shows the few icons
  upstream already sets in its other context menus.
- Android and iOS: not yet (their menus are the system's).

## Tests

`ContextMenuIconsBrowserTest.PageAndLinkItems`: a page's and a link's
items have their icons, separators none. On macOS, by hand: right-click a
page, a link, an image and selected text.
