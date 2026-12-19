// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './icon.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {i18nPlural} from '../i18n.js';
import type {ProfileDetails, Space} from '../sidebar.mojom-webui.js';

import {SettingsWindowBrowserProxy} from './browser_proxy.js';
import {getHtml} from './you_card.html.js';
import {copyLink, exportSpaces, navigate, rgb} from './you_shared.js';

// Settings › You's card (docs/design/settings-window.md, "You"): the
// window's profile, how many profiles and spaces there are, a dot per
// space of this profile, and quick actions under it.
export class CompassSettingsYouCardElement extends CrLitElement {
  static get is() {
    return 'compass-settings-you-card';
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      profiles_: {type: Array},
      spaces_: {type: Array},
      copied_: {type: Boolean},
    };
  }

  protected accessor profiles_: ProfileDetails[] = [];
  protected accessor spaces_: Space[] = [];
  protected accessor copied_: boolean = false;

  private listeners_: number[] = [];

  override createRenderRoot() {
    return this;
  }

  override connectedCallback() {
    super.connectedCallback();
    const proxy = SettingsWindowBrowserProxy.getInstance();
    proxy.handler.getProfiles().then(
        ({profiles}: {profiles: ProfileDetails[]}) => this.profiles_ =
            profiles);
    proxy.handler.getSpaces().then(
        ({spaces}: {spaces: Space[]}) => this.spaces_ = spaces);
    this.listeners_ = [
      proxy.callbackRouter.profilesChanged.addListener(
          (profiles: ProfileDetails[]) => this.profiles_ = profiles),
      proxy.callbackRouter.spacesChanged.addListener(
          (spaces: Space[]) => this.spaces_ = spaces),
    ];
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    const router = SettingsWindowBrowserProxy.getInstance().callbackRouter;
    for (const id of this.listeners_) {
      router.removeListener(id);
    }
    this.listeners_ = [];
  }

  protected getProfile_(): ProfileDetails|undefined {
    return this.profiles_.find(profile => profile.current);
  }

  protected getOwnSpaces_(): Space[] {
    return this.spaces_.filter(space => space.ownProfile);
  }

  protected getSpaceStyle_(space: Space): string {
    return `--space: ${rgb(space.color)}`;
  }

  protected getInitial_(): string {
    const name = this.getProfile_()?.name || '';
    return Array.from(name.trim())[0]?.toLocaleUpperCase() || '';
  }

  protected getAbout_(): string {
    const profiles = this.profiles_.filter(profile => !profile.elsewhere);
    return [
      i18nPlural('settingsWindowYouProfileCount', profiles.length),
      i18nPlural('settingsWindowYouSpaceCount', this.getOwnSpaces_().length),
    ].join(' · ');
  }

  protected async onShareClick_() {
    await copyLink();
    this.copied_ = true;
  }

  protected onExportClick_() {
    exportSpaces();
  }

  protected onImportClick_() {
    navigate(this, 'you/import');
  }

}

declare global {
  interface HTMLElementTagNameMap {
    'compass-settings-you-card': CompassSettingsYouCardElement;
  }
}

customElements.define(
    CompassSettingsYouCardElement.is, CompassSettingsYouCardElement);
