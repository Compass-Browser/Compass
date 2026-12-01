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
      <svg viewBox="0 0 16 16">
        <path class="solid"
            d="M7 1.5l1.4 3.6 3.6 1.4-3.6 1.4L7 11.5 5.6 7.9 2 6.5l3.6-1.4z">
        </path>
        <path class="solid" opacity="0.8"
            d="M12 10l.6 1.4 1.4.6-1.4.6L12 14l-.6-1.4-1.4-.6 1.4-.6z">
        </path>
      </svg>
    </span>
    <span class="text">
      <span class="title">${i18n('whatsNewNoticeTitle')}</span>
      <span class="detail">${this.lead}</span>
    </span>
    <button class="close" title="${i18n('close')}"
        aria-label="${i18n('close')}" @click="${this.onCloseClick_}">
      <svg viewBox="0 0 16 16" aria-hidden="true">
        <path class="outline" d="M4 4l8 8M12 4l-8 8"></path>
      </svg>
    </button>
  </div>
  <button class="relaunch" @click="${this.onOpenClick_}">
    ${i18n('whatsNewNoticeOpen')}
  </button>
</div>` : nothing}
<!--_html_template_end_-->`;
  // clang-format on
}
