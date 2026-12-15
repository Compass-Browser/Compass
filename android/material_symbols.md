# Material Symbols

Compass for Android no longer draws any Material Symbols. Its icons are Solar
(docs/design/icons.md), written by `tools/solar_icons.py`: the UI's
(`res_symbols/drawable/compass_sym_*`, from `ui/solar_icons/android.json`,
docs/design/android.md, "Look") and the space glyphs
(`res_symbols/drawable/compass_space_*` and `SpaceSymbols.kt`, from
`ui/space_glyphs/space_glyphs.json`, docs/design/android.md, "Space icons").
The space glyphs replaced the 28 Material space symbols under the same names,
so existing spaces keep their icon. The only other drawables there are the
social links' logos (`compass_social_*`, Simple Icons, CC0).

What follows is how the Material ones used to be made, for the history:
Rounded, weight 500 (filled: `_fill`), as vector drawables from
[google/material-design-icons](https://github.com/google/material-design-icons)
(`symbols/android/<name>/materialsymbolsrounded/<name>_wght500_24px.xml`),
under the Apache License 2.0, each renamed `compass_sym_<name>` (or, for the
space symbols, written by the retired `tools/update_android_space_symbols.py`
from the desktop's `space_icons.ts`) with its `android:tint` removed. They
stood in for the SF Symbols the iOS app uses.

A new UI icon goes in `ui/solar_icons/android.json`, a new space glyph in
`ui/space_glyphs/space_glyphs.json`; then run `tools/solar_icons.py`.
