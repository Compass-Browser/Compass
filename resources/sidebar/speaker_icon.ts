// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import './compass_icon.js';

// A speaker, with sound waves, or crossed out when |muted| (Solar's
// volume icons, compass_icon.ts). Tab rows, favorites' tiles and the player
// show it on tabs that play sound; its size is the page's (.speaker-icon).
export function speakerIcon(muted: boolean) {
  return html`<compass-icon class="speaker-icon"
      name="${muted ? 'muted' : 'volume'}"></compass-icon>`;
}
