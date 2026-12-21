// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// What You's card and rows share (you_card.ts, you_rows.ts).

import type {SpaceColor} from '../sidebar.mojom-webui.js';

import {SettingsWindowBrowserProxy} from './browser_proxy.js';

// Where "Share Compass with a friend" sends them.
export const COMPASS_WEBSITE = 'https://compassbrowser.org/';

// The sync and import pages, whose statuses You's rows show
// (`subpage-detail`, app.ts).
export const SYNC_PAGE = 'compass-sync-page';
export const IMPORT_PAGE = 'compass-arc-import-page';

export function navigate(element: HTMLElement, path: string) {
  element.dispatchEvent(new CustomEvent(
      'settings-navigate', {bubbles: true, composed: true, detail: path}));
}

export function copyLink(): Promise<void> {
  return navigator.clipboard.writeText(COMPASS_WEBSITE);
}

export function exportSpaces() {
  SettingsWindowBrowserProxy.getInstance().handler.exportSpaces(null);
}

export function rgb(color: SpaceColor|null): string {
  return color ? `rgb(${color.red}, ${color.green}, ${color.blue})` :
                 'rgb(142, 142, 147)';
}
