// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {renderLayout} from '/compass_ui/layout.js';
import type {CompassSettingsAdvancedPaneElement} from './advanced_pane.js';
import {getRows} from './advanced_pane_rows.js';

export function getHtml(this: CompassSettingsAdvancedPaneElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${renderLayout(this.getLayout_(), getRows.bind(this)())}
<!--_html_template_end_-->`;
  // clang-format on
}
