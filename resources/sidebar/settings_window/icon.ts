// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The settings window's icons: Solar's (../compass_icon.ts), by the names of
// ui/solar_icons/webui.json: a pane's id ("general", "privacy", ...) or a
// row's glyph ("chevron", "lock", ...). The toolbar draws the selected
// pane's with the filled attribute (its Bold twin).

import {CompassIconElement, iconDataUrl} from '../compass_icon.js';

// <compass-settings-icon name="general">: a <compass-icon> 20px by default,
// sized by the page's --icon-size and stroked at its --icon-stroke.
export class CompassSettingsIconElement extends CompassIconElement {
  protected static override defaultSize = '20px';
}

customElements.define('compass-settings-icon', CompassSettingsIconElement);

// The popup buttons' up and down chevrons (Compass UI's controls.css,
// --chevrons), grey in
// both appearances.
document.documentElement.style.setProperty(
    '--chevrons',
    `url("${iconDataUrl('popup-chevrons', '#888', '#888', 3.2, 12)}")`);
