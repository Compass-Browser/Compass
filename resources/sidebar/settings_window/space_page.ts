// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import '/compass_ui/emoji_picker.js';
import '../glyph_picker.js';
import '../compass_icon.js';
import '../theme_editor.js';

import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import type {Space} from '../sidebar.mojom-webui.js';

import {getHtml} from './space_page.html.js';
import {CompassSettingsSpacesPaneElement} from './spaces_pane.js';

// A space's page in Profiles' list (docs/design/settings-window.md,
// "Profiles"): its look, its behavior, Export and Delete, with the details
// open. The list of them all (spaces_pane.ts) does the work.
export class CompassSettingsSpacePageElement extends
    CompassSettingsSpacesPaneElement {
  static override get is() {
    return 'compass-settings-space-page';
  }

  override render() {
    return getHtml.bind(this)();
  }

  // Only the new ones: Lit takes the list's from the class it extends, and
  // declaring those again would make new storage for them, empty.
  static override get properties() {
    return {
      spaceId: {type: String},
      space_: {type: Object},
    };
  }

  // The space shown, by id, and once the spaces are known.
  accessor spaceId: string = '';
  protected accessor space_: Space|null = null;

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    if (changed.has('spaceId' as keyof CompassSettingsSpacePageElement)) {
      this.expandedId_ = this.spaceId || null;
      this.themeOpen_ = false;
      this.emojiOpen_ = false;
      this.glyphOpen_ = false;
      this.confirmingDeleteId_ = null;
      this.confirmingUnsyncId_ = null;
    }
    this.space_ = this.spaces_.find(space => space.id === this.spaceId) || null;
  }

}

declare global {
  interface HTMLElementTagNameMap {
    'compass-settings-space-page': CompassSettingsSpacePageElement;
  }
}

customElements.define(
    CompassSettingsSpacePageElement.is, CompassSettingsSpacePageElement);
