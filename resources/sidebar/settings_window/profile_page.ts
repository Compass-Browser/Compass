// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './icon.js';

import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import type {ProfileDetails} from '../sidebar.mojom-webui.js';

import {getHtml} from './profile_page.html.js';
import {CompassSettingsProfileSectionElement} from './profile_section.js';

// A profile's page in Profiles' list (docs/design/settings-window.md,
// "Profiles"): its name, its sync and data (the window's own profile), and
// Delete. The list of them all (profile_section.ts) does the work.
export class CompassSettingsProfilePageElement extends
    CompassSettingsProfileSectionElement {
  static override get is() {
    return 'compass-settings-profile-page';
  }

  override render() {
    return getHtml.bind(this)();
  }

  // Only the new ones: Lit takes the list's from the class it extends, and
  // declaring those again would make new storage for them, empty.
  static override get properties() {
    return {
      profileId: {type: String},
      subpageDetails: {type: Object},
      profile_: {type: Object},
    };
  }

  // The profile shown, by directory.
  accessor profileId: string = '';
  // The window's statuses of its sections, by tag (app.ts): Sync's.
  accessor subpageDetails: Record<string, string> = {};

  // The profile shown, once the profiles are known.
  protected accessor profile_: ProfileDetails|null = null;

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    this.profile_ =
        this.profiles_.find(profile => profile.id === this.profileId) || null;
  }

  protected getSyncDetail_(): string {
    return this.subpageDetails['compass-sync-page'] || '';
  }

  // The rows to other sections (Sync, Passwords, ...).
  protected onOpenClick_(e: Event) {
    this.fire(
        'settings-navigate', (e.currentTarget as HTMLElement).dataset['page']);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-settings-profile-page': CompassSettingsProfilePageElement;
  }
}

customElements.define(
    CompassSettingsProfilePageElement.is, CompassSettingsProfilePageElement);
