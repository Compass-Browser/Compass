// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The symbols of the command bar's commands (docs/design/command-bar.md,
// "Results"), by the name the browser sends (Result.command_symbol): the
// Solar icon (ui/solar_icons/webui.json, ../compass_icon.ts) each one draws.
// The names are Material Symbols' that the browser has always sent.

import type {IconName} from '../compass_icon.js';

const COMMAND_ICONS: {[name: string]: IconName} = {
  add: 'add',
  cloud_off: 'cloud-off',
  keep: 'pin',
  keep_off: 'pin-off',
  star: 'star',
  // do_not_disturb_on
  remove: 'remove-circle',
  // "Route this site to space…" (docs/design/link-routing.md)
  alt_route: 'route',
  link: 'link',
  refresh: 'refresh',
  history: 'history',
  download: 'download',
  extension: 'extension',
  settings: 'general',
  // move_to_inbox
  import: 'inbox-in',
  keyboard: 'keyboard',
  // cleaning_services
  tidy: 'tidy',
  translate: 'translate',
  // Reader mode
  reader: 'reader',
  // Development mode (docs/design/dev-mode.md)
  code: 'code',
  // Dark Mode for This Site (docs/design/dark-mode.md)
  dark_mode: 'moon',
  chat: 'chat',
  // New Easel (docs/design/easels.md), as the sidebar's button.
  easel: 'easel',
  // A region's corners: Capture to Easel.
  capture: 'capture',
  // Zap elements on this site.
  zap: 'bolt',
  // Capture Screenshot.
  screenshot: 'camera',
  // auto_awesome
  sparkle: 'sparkle',
};

// The icon of the command symbol |name|, or null for none (or one from a
// later version): the row shows its glyph then.
export function findCommandIcon(name: string): IconName|null {
  return Object.hasOwn(COMMAND_ICONS, name) ? COMMAND_ICONS[name]! : null;
}
