// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The icon of the page a message goes with: its favicon at 16 DIP
// (chrome://favicon2, which ClaudeChatUI serves), or the default page icon
// when it has none.
export function pageIconUrl(pageUrl: string): string {
  const params = new URLSearchParams({
    size: '16',
    scaleFactor: `${window.devicePixelRatio}x`,
    pageUrl,
    allowGoogleServerFallback: '0',
  });
  return `chrome://favicon2/?${params.toString()}`;
}
