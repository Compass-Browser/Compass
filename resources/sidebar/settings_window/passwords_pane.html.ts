// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import {renderLayout} from '/compass_ui/layout.js';
import type {CompassSettingsPasswordsPaneElement} from './passwords_pane.js';
import {getRows, getViews} from './passwords_pane_rows.js';

export function getHtml(this: CompassSettingsPasswordsPaneElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.isView_('main') ? html`
${renderLayout(this.getLayout_(), getRows.bind(this)())}` : nothing}
${this.isView_('passwords') ? html`
<button class="back" @click="${this.onBackClick_}">
  <compass-settings-icon name="back"></compass-settings-icon>
  ${i18n('settingsWindowPanePasswords')}
</button>
<h2 class="subpage-title">${i18n('passwordsPaneSavedPasswords')}</h2>
${getViews.bind(this)().passwords()}` : nothing}
${this.isView_('cards') ? html`
<button class="back" @click="${this.onBackClick_}">
  <compass-settings-icon name="back"></compass-settings-icon>
  ${i18n('settingsWindowPanePasswords')}
</button>
<h2 class="subpage-title">${i18n('passwordsPaneCards')}</h2>
${getViews.bind(this)().cards()}` : nothing}
${this.isView_('addresses') ? html`
<button class="back" @click="${this.onBackClick_}">
  <compass-settings-icon name="back"></compass-settings-icon>
  ${i18n('settingsWindowPanePasswords')}
</button>
<h2 class="subpage-title">${i18n('passwordsPaneAddresses')}</h2>
${getViews.bind(this)().addresses()}` : nothing}
<!--_html_template_end_-->`;
  // clang-format on
}
