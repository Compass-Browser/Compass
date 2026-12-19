// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Render the Compass Icon Composer layers for the NSImage-based icon picker.
// This is an offline approximation of glass, independent of Apple's renderer.
// Usage and supported layer settings: assets/mac/dock-icons/liquid-glass/README.md.
const assert = require('node:assert/strict');
const fs = require('node:fs/promises');
const path = require('node:path');
const sharp = require('sharp');

const root = path.join(__dirname, '../assets/mac/dock-icons');
const size = 1024;
const inset = 100;
const side = size - 2 * inset;
const raw = {width: size, height: size, channels: 4};
const clamp = x => Math.max(0, Math.min(1, x));
const mix = (a, b, weight) => a + weight * (b - a);
const bell = x => Math.exp(-x * x);

async function blurAlpha(pixels, sigma) {
  return sharp(pixels, {raw}).blur(sigma).extractChannel(3).raw().toBuffer();
}

// Use the slope of a softened silhouette as a surface normal. The narrow
// profile catches highlights while the wide one bends the layers underneath.
async function composite(canvas, pixels, glass, group, neon) {
  const under = Buffer.from(canvas);
  const [edge, lens, shadow] = glass ? await Promise.all(
      [4, 15, 26].map(radius => blurAlpha(pixels, radius))) : [];
  const transmission = group.translucency.enabled ? group.translucency.value : 0;
  for (let p = 0; p < size * size; ++p) {
    const i = p * 4;
    const alpha = pixels[i + 3] / 255;
    if (glass) {
      const shade = group.shadow.opacity * (shadow[p - 24 * size] || 0) / 370;
      const glow = neon ? (lens[p] + shadow[p] * 0.62) / 255 : 0;
      for (let c = 0; c < 3; ++c) {
        canvas[i + c] = under[i + c] * (1 - shade) + glow * [240, 26, 196][c];
      }
    }
    if (!alpha) continue;

    let sample = i;
    let shine = 0;
    let shade = 0;
    let refraction = 0;
    if (glass) {
      const dx = (lens[p - 4] - lens[p + 4]) / 54;
      const dy = (lens[p - 4 * size] - lens[p + 4 * size]) / 54;
      const normal = Math.hypot(dx, dy) || 1;
      const light = (-0.56 * dx - 0.83 * dy) / normal;
      const rim = clamp((255 - edge[p]) / 124);
      const curve = clamp((255 - lens[p]) / 124);
      const y = Math.floor(p / size) / size;
      const x = (p % size) / size;
      sample += 4 * (Math.round(dx * 22) + size * Math.round(dy * 22));
      refraction = transmission * (0.3 + 0.95 * curve);
      // Opposite edges pick up a softer reflected light.
      const specular = Math.pow(Math.abs(light), 5);
      shine = clamp(rim * (0.4 + 0.85 * specular) +
          curve * (0.21 + 0.16 * light) +
          0.46 * bell((curve - 0.29) / 0.095) * specular +
          0.17 * bell((y + 0.31 * x - 0.48) / 0.082));
      shade = 0.16 * curve * (1 - light) + 0.04 * y;
    }
    for (let c = 0; c < 3; ++c) {
      const tint = mix(pixels[i + c], under[sample + c], refraction);
      const face = mix(tint * (1 - shade), 255, shine);
      canvas[i + c] = mix(canvas[i + c], face, alpha);
    }
  }
}

function refractFlutes(canvas) {
  const source = Buffer.from(canvas);
  for (let x = inset; x < size - inset; ++x) {
    const shift = Math.round(8 * Math.sin(2 * Math.PI * x / 23));
    for (let y = inset; y < size - inset; ++y) {
      const offset = (y * size + x) * 4;
      for (let c = 0; c < 3; ++c) {
        canvas[offset + c] = source[offset + shift * 4 + c];
      }
    }
  }
}

// Match the footprint of the original macOS icons. Light the rounded tile
// separately so background illustrations stay behind its polished edge.
async function tile(canvas) {
  const radius = 185;
  for (let p = 0; p < size * size; ++p) {
    const x = (p % size) + 0.5 - size / 2;
    const y = Math.floor(p / size) + 0.5 - size / 2;
    const dx = Math.abs(x) - side / 2 + radius;
    const dy = Math.abs(y) - side / 2 + radius;
    const depth = radius - Math.min(0, Math.max(dx, dy)) -
        Math.hypot(Math.max(0, dx), Math.max(0, dy));
    const i = p * 4;
    canvas[i + 3] = 255 * clamp(depth + 0.5);
    if (!canvas[i + 3]) continue;
    const light = 0.5 - (x + y) / 1470;
    const shine = clamp(0.125 * light * light +
        (0.23 + 0.66 * light) * bell((depth - 2) / 3) +
        0.23 * bell((depth - 10) / 13) * light +
        0.11 * bell((depth - 27) / 24) * (1 - light) +
        0.075 * bell((y + 0.32 * x - 0.00055 * x * x + 347) / 112));
    const shade = 0.13 * bell((depth - 13) / 18) + 0.055 * (1 - light);
    for (let c = 0; c < 3; ++c) {
      canvas[i + c] = mix(canvas[i + c] * (1 - shade), 255, shine);
    }
  }
  const shadow = await blurAlpha(canvas, 14);
  for (let p = 16 * size; p < size * size; ++p) {
    const i = p * 4;
    const alpha = canvas[i + 3];
    if (alpha === 255) continue;
    const total = alpha + (1 - alpha / 255) * shadow[p - 16 * size] * 0.27;
    for (let c = 0; c < 3; ++c) {
      canvas[i + c] = total ? canvas[i + c] * alpha / total : 0;
    }
    canvas[i + 3] = total;
  }
}

async function render(folder) {
  const spec = JSON.parse(await fs.readFile(path.join(folder, 'icon.json')));
  const neon = path.basename(folder) === 'neon.icon';
  assert.match(spec.fill['automatic-gradient'], /^srgb:/);
  const rgb = spec.fill['automatic-gradient'].slice(5).split(',')
      .map(value => Math.round(255 * value));
  const canvas = new Uint8ClampedArray(size * size * 4);
  for (let i = 0; i < canvas.length; i += 4) canvas.set(rgb, i);
  for (const group of spec.groups) {
    for (const layer of group.layers) {
      const name = layer['image-name'];
      assert.equal(layer['blend-mode'], 'normal', name);
      assert.deepEqual(layer.position, {scale: 1, 'translation-in-points': [0, 0]}, name);
      const svg = path.join(folder, 'Assets', name);
      const pixels = await sharp(svg, {density: 144}).resize(side)
          .ensureAlpha().extend({top: inset, left: inset, bottom: inset,
                                right: inset, background: '#0000'})
          .raw().toBuffer();
      if (name === 'flutes.svg') refractFlutes(canvas);
      await composite(canvas, pixels, layer.glass, group, neon);
    }
  }
  await tile(canvas);
  return canvas;
}

function chunk(type, data) {
  const header = Buffer.alloc(8);
  header.write(type, 0, 'ascii');
  header.writeUInt32BE(8 + data.length, 4);
  return Buffer.concat([header, data]);
}

// The small 1x slots use planar premultiplied ARGB. Encode literal runs of
// up to 128 bytes per channel, as in the original Compass ICNS files.
function argb(rgba) {
  const parts = [Buffer.from('ARGB')];
  for (const channel of [3, 0, 1, 2]) {
    const plane = Buffer.alloc(rgba.length / 4);
    for (let i = 0; i < plane.length; ++i) {
      const value = rgba[i * 4 + channel];
      plane[i] = channel === 3 ? value : Math.round(value * rgba[i * 4 + 3] / 255);
    }
    for (let i = 0; i < plane.length; i += 128) {
      const run = plane.subarray(i, i + 128);
      parts.push(Buffer.from([run.length - 1]), run);
    }
  }
  return Buffer.concat(parts);
}

async function encode(canvas) {
  const slots = {ic04: 16, ic11: 32, ic05: 32, ic12: 64, ic07: 128,
                 ic13: 256, ic08: 256, ic14: 512, ic09: 512, ic10: 1024};
  const parts = [];
  for (const [type, width] of Object.entries(slots)) {
    const image = sharp(canvas, {raw}).resize(width);
    const small = type === 'ic04' || type === 'ic05';
    const data = small ? argb(await image.raw().toBuffer()) :
                         await image.png({compressionLevel: 9}).toBuffer();
    parts.push(chunk(type, data));
  }
  return chunk('icns', Buffer.concat(parts));
}

async function main(args) {
  const check = args.includes('--check');
  const ids = args.filter(arg => arg !== '--check');
  const variants = (await fs.readdir(path.join(root, 'classic'), {withFileTypes: true}))
      .filter(entry => entry.isDirectory())
      .map(entry => entry.name).sort();
  for (const id of ids) {
    assert(variants.includes(id), 'Unknown icon: ' + id);
  }
  for (const id of ids.length ? ids : variants) {
    const folder = path.join(root, 'liquid-glass', id);
    const canvas = await render(path.join(folder, id + '.icon'));
    const output = path.join(folder, id + '.icns');
    const data = await encode(canvas);
    if (check) {
      assert(data.equals(await fs.readFile(output)), 'Stale icon: ' + id);
    } else {
      await fs.writeFile(output, data);
    }
    console.log(id);
  }
}

main(process.argv.slice(2)).catch(error => {
  console.error(error);
  process.exitCode = 1;
});
