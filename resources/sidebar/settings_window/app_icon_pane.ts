// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {CrLitElement, html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';
import type {AppIconChoice} from '../sidebar.mojom-webui.js';

import {SettingsWindowBrowserProxy} from './browser_proxy.js';

// The bundled icons' names (assets/mac/dock-icons/), by their files' names.
const ICON_NAMES: Record<string, string> = {
  'aquarium': 'settingsWindowAppIconAquarium',
  'brackets': 'settingsWindowAppIconBrackets',
  'candy': 'settingsWindowAppIconCandy',
  'colorful': 'settingsWindowAppIconColorful',
  'fluted-glass': 'settingsWindowAppIconFlutedGlass',
  'neon': 'settingsWindowAppIconNeon',
  'pixel-cat': 'settingsWindowAppIconPixelCat',
  'schoolbook': 'settingsWindowAppIconSchoolbook',
};

function iconLabel(id: string): string {
  if (!id) {
    return i18n('settingsWindowAppIconDefault');
  }
  const name = ICON_NAMES[id];
  if (name) {
    return i18n(name);
  }
  // An icon without a string of its own: its file's name, in words.
  return id.split('-').map(word => word.charAt(0).toUpperCase() + word.slice(1))
      .join(' ');
}

class CompassAppIconPane extends CrLitElement {
  static get is() {
    return 'compass-app-icon-pane';
  }

  static override get properties() {
    return {
      choices_: {type: Array},
      selected_: {type: String},
      busy_: {type: Boolean},
      loadError_: {type: Boolean},
      failedId_: {type: String},
    };
  }

  private accessor choices_: AppIconChoice[] = [];
  private accessor selected_: string = '';
  private accessor busy_: boolean = false;
  private accessor loadError_: boolean = false;
  private accessor failedId_: string|null = null;
  private proxy_ = SettingsWindowBrowserProxy.getInstance();
  private listener_: number|null = null;

  override createRenderRoot() {
    return this;
  }

  override connectedCallback() {
    super.connectedCallback();
    this.listener_ = this.proxy_.callbackRouter.appIconChanged.addListener(
        (id: string) => this.selected_ = id);
    void this.load_();
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.listener_ !== null) {
      this.proxy_.callbackRouter.removeListener(this.listener_);
    }
  }

  private async load_() {
    this.failedId_ = null;
    try {
      const {choices, selected} = await this.proxy_.handler.getAppIcons();
      this.choices_ = choices;
      this.selected_ = selected;
      this.loadError_ = !choices.length;
    } catch {
      this.loadError_ = true;
    }
  }

  private async select_(id: string) {
    if (this.busy_) {
      return;
    }
    this.busy_ = true;
    this.failedId_ = null;
    try {
      const {ok} = await this.proxy_.handler.setAppIcon(id);
      if (ok) {
        this.selected_ = id;
      } else {
        this.failedId_ = id;
      }
    } catch {
      this.failedId_ = id;
    } finally {
      this.busy_ = false;
    }
  }

  override render() {
    if (this.loadError_) {
      return html`<p class="group-note" role="alert">
        ${i18n('settingsWindowAppIconLoadError')}
      </p>`;
    }
    return html`
      <div class="group" role="radiogroup"
          aria-label="${i18n('settingsWindowAppIcon')}">
        ${this.choices_.map(choice => html`
          <button class="row" role="radio"
              aria-checked="${this.selected_ === choice.id}"
              ?disabled="${this.busy_}" @click="${() => this.select_(choice.id)}">
            <img class="app-icon" alt="" src="${choice.previewUrl}">
            <span class="row-text">
              <span class="row-label">${iconLabel(choice.id)}</span>
              ${this.failedId_ === choice.id ? html`
                <span class="row-detail" role="alert">
                  ${i18n('settingsWindowAppIconError')}
                </span>` : nothing}
            </span>
            ${this.selected_ === choice.id ?
                html`<compass-settings-icon class="row-icon" name="check">
                </compass-settings-icon>` : nothing}
          </button>`)}
      </div>`;
  }
}

customElements.define(CompassAppIconPane.is, CompassAppIconPane);
