// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './icon.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {getHtml} from './you_rows.html.js';
import {copyLink, exportSpaces, IMPORT_PAGE, navigate, SYNC_PAGE} from './you_shared.js';

// Settings › You's rows after the default browser: Sync and joining
// another device's, Import and Export, and Share Compass. Sync and Import
// open their pages, whose statuses the rows show.
export class CompassSettingsYouRowsElement extends CrLitElement {
  static get is() {
    return 'compass-settings-you-rows';
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      subpageDetails: {type: Object},
      copied_: {type: Boolean},
    };
  }

  // The window's statuses of its sections, by tag (app.ts).
  accessor subpageDetails: Record<string, string> = {};
  protected accessor copied_: boolean = false;

  override createRenderRoot() {
    return this;
  }

  protected getSyncDetail_(): string {
    return this.subpageDetails[SYNC_PAGE] || '';
  }

  protected getImportDetail_(): string {
    return this.subpageDetails[IMPORT_PAGE] || '';
  }

  // "I have another device" is the first step of sync, so it shows only
  // while sync is off.
  protected isSyncOff_(): boolean {
    return !!document.querySelector(SYNC_PAGE)?.hasAttribute('sync-off');
  }

  protected onSyncClick_() {
    navigate(this, 'you/sync');
  }

  protected async onJoinClick_() {
    navigate(this, 'you/sync');
    await this.updateComplete;
    const sync = document.querySelector(SYNC_PAGE) as HTMLElement &
        {openJoin?: () => void};
    sync?.openJoin?.();
  }

  protected onImportClick_() {
    navigate(this, 'you/import');
  }

  protected onExportClick_() {
    exportSpaces();
  }

  protected async onCopyLinkClick_() {
    await copyLink();
    this.copied_ = true;
  }

}

declare global {
  interface HTMLElementTagNameMap {
    'compass-settings-you-rows': CompassSettingsYouRowsElement;
  }
}

customElements.define(
    CompassSettingsYouRowsElement.is, CompassSettingsYouRowsElement);
