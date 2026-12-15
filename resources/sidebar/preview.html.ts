// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing, repeat} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from './i18n.js';
import type {CompassSidebarPreviewElement} from './preview.js';
import type {Node} from './sidebar.mojom-webui.js';

// The live pane's markup (app.html.ts), without its handlers.
export function getHtml(this: CompassSidebarPreviewElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<div id="spaceName">${this.getName_()}</div>
${this.tree ? html`
  <div id="sections">
    ${this.hasPinned_() ? html`
      <div class="section-header">
        <span>${i18n('sidebarPinned')}</span>
        <span id="newLiveFolder" class="new-folder">
          <compass-icon name="live-folder-add"></compass-icon>
        </span>
        <span id="newEasel" class="new-folder">
          <compass-icon name="easel"></compass-icon>
        </span>
        <span id="newFolder" class="new-folder">
          <compass-icon name="add"></compass-icon>
        </span>
      </div>
      <div class="section">
        ${this.isPinnedEmpty_() ? html`
          <div class="hint">${i18n('sidebarPinnedHint')}</div>` : nothing}
        ${repeat(this.getPinned_(), (node: Node) => node.id, (node: Node) => html`
          <compass-sidebar-node .node="${node}" .activeId="${this.getActiveId_()}"
              .profileId="${this.space?.profileId ?? null}">
          </compass-sidebar-node>`)}
      </div>
      <div class="divider"></div>
    ` : nothing}
    <div class="section-header">
      <span>${i18n('sidebarToday')}</span>
      <span id="newTodayFolder" class="new-folder">
        <compass-icon name="add"></compass-icon>
      </span>
      <span id="archiveButton">
        <compass-icon name="archive"></compass-icon>
      </span>
    </div>
    <div id="today" class="section" ?empty="${this.getToday_().length === 0}">
      ${repeat(this.getToday_(), (node: Node) => node.id, (node: Node) => html`
        <compass-sidebar-node .node="${node}" .activeId="${this.getActiveId_()}"
            .profileId="${this.space?.profileId ?? null}">
        </compass-sidebar-node>`)}
    </div>
  </div>
  <div id="newTab"><span class="plus"><compass-icon name="add"></compass-icon></span>${i18n('sidebarNewTab')}</div>` : nothing}
<!--_html_template_end_-->`;
  // clang-format on
}
