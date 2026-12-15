// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {SidebarBrowserProxy} from './browser_proxy.js';
import {WhatsNewNoticeAction} from './sidebar.mojom-webui.js';
import {getCss} from './update_notice.css.js';
import {getHtml} from './whats_new_notice.html.js';
import './compass_icon.js';

// The "Compass updated" card, where the "update ready" one goes and drawn
// like it (docs/design/whats-new.md): after an update, the newest release's
// lead and What's new, which opens compass://whats-new. The browser decides
// when it shows; |lead| is null otherwise.
export class CompassWhatsNewNoticeElement extends CrLitElement {
  static get is() {
    return 'compass-whats-new-notice';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      lead: {type: String},
    };
  }

  accessor lead: string|null = null;

  protected onOpenClick_(e: Event) {
    e.stopPropagation();
    SidebarBrowserProxy.getInstance().handler.actOnWhatsNewNotice(
        WhatsNewNoticeAction.kOpen);
  }

  protected onCloseClick_(e: Event) {
    e.stopPropagation();
    SidebarBrowserProxy.getInstance().handler.actOnWhatsNewNotice(
        WhatsNewNoticeAction.kDismiss);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-whats-new-notice': CompassWhatsNewNoticeElement;
  }
}

customElements.define(
    CompassWhatsNewNoticeElement.is, CompassWhatsNewNoticeElement);
