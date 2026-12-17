// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {renderLayout} from '/compass_ui/layout.js';
import type {CompassSettingsAboutPaneElement} from './about_pane.js';
import {SOCIALS} from './socials.js';
import {getRows} from './about_pane_rows.js';

export function getHtml(this: CompassSettingsAboutPaneElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<header class="about-header">
  <img class="about-logo" alt="" src="/settings_window/compass_logo.svg">
  <h2 class="about-name">Compass</h2>
  <span class="about-version" id="version">${this.getVersionText_()}</span>
  <span class="about-chromium">${this.getChromiumText_()}</span>
  <nav class="about-socials">
    ${SOCIALS.map(social => html`
      <button class="about-social" data-social="${social.name}"
          data-url="${social.url}" aria-label="${social.name}"
          title="${social.name}" @click="${this.onSocialClick_}">
        <svg viewBox="0 0 24 24" aria-hidden="true">
          <path d="${social.path}"></path>
        </svg>
      </button>`)}
  </nav>
</header>

${renderLayout(this.getLayout_(), getRows.bind(this)())}
<!--_html_template_end_-->`;
  // clang-format on
}
