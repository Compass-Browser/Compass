# Solar icons

Compass's icons on every platform are from Solar, by 480 Design
(https://www.figma.com/community/file/1166831539721848736), in its Linear
and Bold styles, under the Creative Commons Attribution 4.0 International
license (`LICENSE`). Compass converts them to each platform's format and
recolors them; it doesn't change their shapes.

`icons.json` holds only the icons Compass uses: their SVG bodies (24x24,
`currentColor`) as `@iconify-json/solar` 1.2.18 ships them
(https://www.npmjs.com/package/@iconify-json/solar).

To update or add icons: edit the maps in `ui/solar_icons/` and run
`tools/solar_icons.py update`, which downloads the pinned package (checking
its integrity), rewrites `icons.json` for the maps, and writes every
platform's icons (docs/design/icons.md).
