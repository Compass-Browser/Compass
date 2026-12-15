// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from './i18n.js';
import type {CompassWhatsNewNoticeElement} from './whats_new_notice.js';

export function getHtml(this: CompassWhatsNewNoticeElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.lead ? html`
<div class="card fresh" role="group"
    aria-label="${i18n('whatsNewNoticeTitle')}">
  <div class="title-row">
    <span class="badge" aria-hidden="true">
      <compass-icon name="whats-new"></compass-icon>
    </span>
    <span class="text">
      <span class="title">${i18n('whatsNewNoticeTitle')}</span>
      <span class="detail">${this.lead}</span>
    </span>
    <button class="close" title="${i18n('close')}"
        aria-label="${i18n('close')}" @click="${this.onCloseClick_}">
      <compass-icon name="close"></compass-icon>
    </button>
  </div>
  <button class="relaunch" @click="${this.onOpenClick_}">
    ${i18n('whatsNewNoticeOpen')}
  </button>
</div>` : nothing}
<!--_html_template_end_-->`;
  // clang-format on
}
