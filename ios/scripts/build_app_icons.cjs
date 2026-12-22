// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Rebuild the checked-in iOS assets after changing the Dock SVGs.
// Requires sharp (see docs/design/ios.md), only at export time.
const fs = require('node:fs/promises');
const path = require('node:path');
const sharp = require('sharp');

const assets = path.resolve(__dirname, '../../assets');
const classic = path.join(assets, 'mac/dock-icons/classic');
const catalog = path.resolve(__dirname, '../App/Assets.xcassets/AppIcons');
const info = {author: 'xcode', version: 1};

async function writeSet(name, png, attributes) {
  const directory = path.join(catalog, name);
  await fs.mkdir(directory, {recursive: true});
  const images = [{idiom: 'universal', filename: 'icon.png', ...attributes}];
  await fs.writeFile(path.join(directory, 'Contents.json'),
                     JSON.stringify({images, info}, null, 2) + '\n');
  await fs.writeFile(path.join(directory, 'icon.png'), png);
}

async function exportIcon(id, source) {
  // The Mac artwork has a rounded 824 pt tile on a 1024 pt canvas.
  // iOS supplies its own mask, rim and shadow. Keep the inner effects.
  const svg = (await fs.readFile(source, 'utf8'))
      .replace('viewBox="0 0 1024 1024"', 'viewBox="100 100 824 824"')
      .replace(' rx="185"', '')
      .replace(/ filter="url\(#(?:card|tile-shadow|shadow)\)"/, '')
      .replace(/<rect x="10[0-3](?:\.5)?" [^>]*fill="none"[^>]*\/>/, '');
  const image = sharp(Buffer.from(svg));
  if (!(await image.stats()).isOpaque) {
    throw new Error('Expected an opaque square in ' + source);
  }
  const png = await image.removeAlpha().png({compressionLevel: 9}).toBuffer();
  if (id !== 'default') {
    await writeSet('Compass-' + id + '.appiconset', png,
                   {platform: 'ios', size: '1024x1024'});
  }
  // App icon sets aren't regular images that SwiftUI can load by name.
  const preview = await sharp(png).resize(240).png().toBuffer();
  await writeSet('preview-' + id + '.imageset', preview, {});
}

async function main() {
  const ids = (await fs.readdir(classic, {withFileTypes: true}))
      .filter(entry => entry.isDirectory())
      .map(entry => entry.name).sort();
  if (!ids.length) {
    throw new Error('No Dock icons found in ' + classic);
  }
  await fs.mkdir(catalog, {recursive: true});
  await fs.writeFile(path.join(catalog, 'Contents.json'),
                     JSON.stringify({info}, null, 2) + '\n');
  await exportIcon('default', path.join(assets, 'compass.svg'));
  for (const id of ids) {
    await exportIcon(id, path.join(classic, id, id + '.svg'));
  }
}

main().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
