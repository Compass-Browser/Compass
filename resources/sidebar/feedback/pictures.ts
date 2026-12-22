// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The pictures of a report (docs/design/analytics.md, "Feedback"): made
// small here, and sent as one, since the server keeps one a report.

// The longest side of each, as the window's own picture
// (feedback_dialog.cc).
const MAX_SIDE = 1600;
// The server's limit.
const MAX_BYTES = 4 * 1024 * 1024;
const GAP = 16;

async function load(url: string): Promise<HTMLImageElement> {
  const image = new Image();
  image.src = url;
  await image.decode();
  if (!image.naturalWidth || !image.naturalHeight) {
    throw new Error('Empty image');
  }
  return image;
}

function readAsUrl(file: File): Promise<string> {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(reader.result as string);
    reader.onerror = () => reject(reader.error);
    reader.readAsDataURL(file);
  });
}

// White where the images are transparent or narrower: JPEG has no alpha.
function makeCanvas(width: number, height: number):
    [HTMLCanvasElement, CanvasRenderingContext2D] {
  const canvas = document.createElement('canvas');
  canvas.width = width;
  canvas.height = height;
  const context = canvas.getContext('2d')!;
  context.fillStyle = '#fff';
  context.fillRect(0, 0, width, height);
  return [canvas, context];
}

// |file| as a data: URL of a JPEG at most MAX_SIDE a side, without the
// file's metadata (a photo's place). Rejects what isn't an image.
export async function readPicture(file: File): Promise<string> {
  const image = await load(await readAsUrl(file));
  const scale = Math.min(
      1, MAX_SIDE / Math.max(image.naturalWidth, image.naturalHeight));
  const width = Math.max(1, Math.round(image.naturalWidth * scale));
  const height = Math.max(1, Math.round(image.naturalHeight * scale));
  const [canvas, context] = makeCanvas(width, height);
  context.drawImage(image, 0, 0, width, height);
  return canvas.toDataURL('image/jpeg', 0.9);
}

// The pictures at |urls| one under the other, as a JPEG the server takes.
export async function joinPictures(urls: string[]): Promise<number[]> {
  const images = await Promise.all(urls.map(load));
  const [canvas, context] = makeCanvas(
      Math.max(...images.map(i => i.naturalWidth)),
      images.reduce((sum, i) => sum + i.naturalHeight, 0) +
          GAP * (images.length - 1));
  let top = 0;
  for (const image of images) {
    context.drawImage(image, 0, top);
    top += image.naturalHeight + GAP;
  }
  for (const quality of [0.8, 0.6, 0.4, 0.2]) {
    const blob = await new Promise<Blob|null>(
        resolve => canvas.toBlob(resolve, 'image/jpeg', quality));
    if (blob && blob.size <= MAX_BYTES) {
      return Array.from(new Uint8Array(await blob.arrayBuffer()));
    }
  }
  throw new Error('Too large');
}
