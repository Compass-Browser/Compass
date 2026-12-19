# Liquid Glass icons for macOS

Each alternate icon has an editable `.icon` package and a matching `.icns`
snapshot. Use the same basename as the original in the parent directory.
The browser bundles only the snapshots. The settings preview, Finder custom
icon and running Dock tile all use static images. The default Compass icon
has its own asset catalog and build script.

The offline renderer approximates glass highlights, shadows and refraction
from the SVG layers. It reads layers from back to front, uses the sRGB fill
as a base color, and supports normal blending with identity positioning.
Keep placement in the SVGs. Glass layers use the group's shadow opacity
and translucency. Neon adds a glow and the fluted lens displaces the
underlying artwork. Review the rendered result after editing in Icon Composer
because the two renderers can differ.

## Regenerate snapshots

From the repository root, install Sharp in a temporary directory. Node and
Sharp are only needed when regenerating these assets.

```sh
deps=$(mktemp -d)
npm install --prefix "$deps" sharp@0.35.6
export NODE_PATH="$deps/node_modules"
node tools/build_mac_glass_icons.cjs candy neon
node tools/build_mac_glass_icons.cjs --check
```

Omit the icon names to render the entire set. The check compares all ten
ICNS representations byte for byte with the generated file. Use the same
Sharp version and platform for reproducible comparisons. To inspect the
sizes with macOS tools, run the following command.

```sh
iconutil -c iconset assets/mac/dock-icons/liquid-glass/candy.icns -o "$deps/candy.iconset"
```
