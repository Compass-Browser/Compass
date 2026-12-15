// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {iconDataUrl} from './compass_icon.js';

// A board's tab (docs/design/easels.md, "In the sidebar"): an easel (the
// New Easel button's Solar icon), in the sidebar's text color for light and
// dark.
const EASEL_URL = /^(compass|chrome):\/\/easel\/[0-9a-f-]{36}([?#/]|$)/i;
const EASEL_ICON = iconDataUrl('easel', '#3c4043', '#e8eaed', 2);

export function isEaselUrl(url: string): boolean {
  return EASEL_URL.test(url);
}

// How many times each page's live tab got a new favicon. An <img> keeps the
// image its URL first loaded, the default icon if the page's own wasn't
// saved yet, so the URL carries this to ask again (docs/design/sidebar.md,
// "Favicons"). chrome://favicon2 ignores the parameter.
const faviconVersions = new Map<string, number>();

// |pageUrl|'s tab got its favicon, or a new one: the next render asks for it.
export function faviconChanged(pageUrl: string) {
  faviconVersions.set(pageUrl, (faviconVersions.get(pageUrl) ?? 0) + 1);
}

// The icon of |pageUrl| in profile |profileId| (a ProfileOption ID), or in
// the page's own profile without one. The page can show another profile's
// entries: a preview of its space, or the window's own after a switch to its
// space, which keeps the page (docs/design/profiles-in-place.md).
export function getFaviconUrl(
    pageUrl: string, size: number, profileId: string|null): string {
  if (isEaselUrl(pageUrl)) {
    return EASEL_ICON;
  }
  const params = new URLSearchParams({
    size: `${size}`,
    scaleFactor: `${window.devicePixelRatio}x`,
    pageUrl,
    allowGoogleServerFallback: '0',
  });
  if (profileId) {
    params.set('profile', profileId);
  }
  const version = faviconVersions.get(pageUrl);
  if (version) {
    params.set('v', `${version}`);
  }
  return `chrome://compass-favicon/?${params.toString()}`;
}
