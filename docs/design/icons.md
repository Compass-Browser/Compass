# Icons

Goal: one icon family across Compass, on every platform: Solar, by 480
Design (third_party/solar, CC BY 4.0), in its **Linear** style, with
**Bold** where an icon shows an active, selected or filled state (a pinned
tab's pin, a starred page's star, a colored folder). Chromium's own UI (the
app menu, page info, the page's menus, downloads) draws them too, so menus
and dialogs match the sidebar.

## One source, every format

- `third_party/solar/icons.json`: the SVG bodies (24x24, `currentColor`) of
  the icons Compass uses, from `@iconify-json/solar` 1.2.18, nothing else.
  `third_party/solar/README.md` says where it's from and how to update it.
- `ui/solar_icons/*.json`: one map per platform, which Solar icon draws
  which of Compass's icons: `{"format", "out", "icons": {name: solar}}`
  (an icon may carry the format's options instead of a bare name).
- `tools/solar_icons.py` converts them:
  - `update` downloads the pinned package (checking its integrity), rewrites
    the subset for the maps and writes every map's icons (`--only map.json`
    for one map's);
  - `generate` writes the icons from the subset, `check` fails if they're
    stale, `search WORD...` lists Linear and Bold names, `validate map.json`
    checks a map without writing.
- Converting: paths (every SVG path command, arcs included, made absolute),
  circles, ellipses and rects, filled or stroked, with their fill rule,
  caps and joins. Masks, clip paths, `<use>` and transforms are refused: 16
  of the 3,454 Linear and Bold icons use them, and a map picks another (the
  QR code is Bold for that reason).
- `tools/tests/test_solar_icons.py` checks the converter and that the
  generated icons, maps and subset agree (the tooling CI runs it).

## Desktop: Chromium's icons, replaced by name

`ui/solar_icons/chromium.json` maps upstream `.icon` names (`arrow_back`,
`more_vert`, `content_copy`, `location_on`...) to Solar. Its generated
`.icon` files in `ui/solar_icons/chromium/` replace upstream's of the same
name in every `aggregate_vector_icons()` target:
`aggregate_vector_icons.py` reads `overrides.txt` (the names, with a hash of
the icons so the build reruns when one changes) and draws a listed icon
from its replacement (`vector_icons.gni` and `aggregate_vector_icons.py`
patches). Code keeps using `vector_icons::kLinkIcon` and the like; an icon
name that's in several targets is replaced in all of them.

- **Sizes.** A Linear icon gets three representations, 24, 20 and 16 DIP,
  with a 1.5, 1.5 and 1.35 DIP stroke: scaled down from 24, a 16 DIP icon's
  line would be 1 DIP, thinner than the text next to it. Bold icons have one
  representation; Chromium scales it.
- **Joins.** Chromium's vector icons had miter joins; Solar's are round, so
  `paint_vector_icon.cc` (patch) draws every stroked path with round joins.
- **Which icons.** Every upstream icon Compass's desktop code can draw, in
  all the names it goes by: upstream's `...Old` ones are what the UI draws
  (`features::IsRoundedIconsEnabled()` is off), the newer names where code
  uses them directly. The sidebar button is one icon (`menu_open_old`,
  `menu_close_custom`), open or collapsed. Not replaced: brand marks
  (Google, Drive, Apple, Windows Hello, Compass's own), the illustrations at
  the top of dialogs (passkeys, secure payment), the star rating, the
  colored badge on blocked content, a tab group's dot, and what's part of a
  control (check marks and radio buttons, text selection handles, the title
  bar's buttons on Windows and Linux).
- **Off icons.** A blocked or turned off icon must not look like the allowed
  one. Where Solar has no "off" version, `"slash"` draws Solar's diagonal
  line over the icon (`usb_off_chrome_refresh_old`).
- **Sizes the code leaves out.** Code that gives an icon no size gets its
  smallest representation's, so an entry's `"size"` says what upstream's was
  when it isn't 16. `"flips"` mirrors an icon in right-to-left languages, as
  upstream's `FLIPS_IN_RTL`.
- **Optical size.** An entry's `"scale"` shrinks the drawing about the
  grid's center, lines as thick: Solar's vertical dots fill the whole grid
  and looked bigger than back and forward beside them, so the app menu's
  (`browser_tools_chrome_refresh_old`, `more_vert`) are at 0.75. So are
  picture in picture's Bold icons, which fill the grid as well.
- Compass's own vector icons that aren't upstream's (dark mode's moon and
  sun, its tile in site info, `dark_mode_page_info.cc`) are the converter's
  output pasted in.

## WebUI, Android, iOS

- **WebUI** (`ui/solar_icons/webui.json`): `resources/sidebar/solar_icons.ts`
  exports each icon's SVG body; the sidebar, settings and the other
  chrome://compass-* pages draw them (see the map's users).
- **Android** (`ui/solar_icons/android.json`): the 119 `compass_sym_*`
  vector drawables in `res_symbols/drawable`, generated over the old ones,
  keeping each one's size, white fill (tinted where used) and mirroring
  (android.md). The space symbols users pick for their spaces
  (`compass_space_*`, next to them) are data, synced across platforms, and
  stay; so do the brand logos (`compass_social_*`) and the launcher icons.
- **iOS** (`ui/solar_icons/ios.json`): template image sets in the app's
  asset catalog, in place of SF Symbols (ios.md). The space glyphs too
  (`space.<name>`, from `ui/space_glyphs/space_glyphs.json`; ios.md, "Space
  icons"); the widgets and the Share extension build the catalog in.

## Space glyphs

The icons a space can have are a catalog, `ui/space_glyphs/
space_glyphs.json`: 304 glyphs (name, Solar icon, category, and a label in
each of Compass's languages) in 14 categories, the first 28 the symbols spaces had
before it, under their old names. Names are saved and synced
(`"symbol:<name>"`), so they never change; a client that doesn't know a
name shows no icon. `tools/solar_icons.py` writes each platform's table
from it: `resources/sidebar/space_glyphs.ts` (the pages' glyph picker,
`<compass-glyph-picker>`, and every page that shows a space's icon),
`browser/ui/views/sidebar/space_glyphs_table.h` (native menus, Linear on a
20 DIP canvas with a 1.5 DIP stroke), Android's `SpaceSymbols.kt` and
drawables, iOS's image sets (spaces.md, "Space icons").

## License

CC BY 4.0 asks for credit: the licenses pages name Solar and show its
license (desktop: About › Open-source licenses; Android: Settings ›
Third-party licenses; iOS: Settings › Licenses).
