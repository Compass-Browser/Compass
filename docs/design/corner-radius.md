# Corner radius

One scale for every corner of the desktop app's own UI, as the design file
(FigCraft, Compass Desktop, `Tokens/size.radius.*`) has it since
2026-12-16. It replaced about 15 radii (2 to 24 px).

| Token | px | For |
|---|---|---|
| xs | 4 | Keycaps, badges, checkboxes, small buttons (24 px or less) inside a control |
| sm | 8 | Buttons, fields, selects, rows, menu items, icon buttons, controls under about 40 px high |
| md | 12 | Cards, groups, popups, menus, settings tabs, favorites, toasts, tiles, segmented-control tracks, the AI composer, the command bar, the page's card |
| lg | 20 | Windows, large dialogs and cards |
| full | 999 px / 50% | Pills, switches, avatars, round buttons, and anything within about 8% of round |

- **Nesting:** an inner radius is the outer one less the gap between them
  (the downloads bubble's segment pill: the track's 12 less its 2 px
  padding; the AI chat bubble's tail corner stays xs).
- **Where:** the scale is Compass UI's (`third_party/compass_ui`, a
  submodule of github.com/Compass-Browser/compass-ui: `tokens/tokens.json`,
  written out for each platform). The pages read `--radius-xs` …
  `--radius-full` from its `/compass_tokens.css`, which every page of that
  bundle links (custom properties reach the shadow roots). `page_look/tokens.css` sets
  the same for upstream's pages, which don't load it. Views use
  `compass::radius::kXs` … `kLg` (`browser/ui/views/corner_radius.h`,
  from the tokens' `compass_ui::radius`).
  Menus (`patches/ui-views-controls-menu-menu_config.cc.patch`): items sm,
  the menu and auxiliary menus md. Bubbles keep upstream's dialog radius,
  12 (md).
- **Left alone:** What's New, Welcome, illustrations and the settings
  pictures, favicons, app icons, the system's window and caption-button
  corners, the page card's radius (concentric with the macOS window,
  `frame_width.cc`), Android and iOS.
