// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing, repeat} from '//resources/lit/v3_0/lit.rollup.js';

import type {CompassSidebarNodeElement} from './node.js';
import {i18n} from './i18n.js';
import {speakerIcon} from './speaker_icon.js';
import type {Node} from './sidebar.mojom-webui.js';

export function getHtml(this: CompassSidebarNodeElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.isTab_() ? html`
  <div class="tab row" role="tab" draggable="true" tabindex="-1"
      data-node-id="${this.node!.id}" data-drag-id="${this.tree?.id ?? nothing}"
      aria-expanded="${this.getTreeExpanded_() ?? nothing}"
      aria-selected="${this.isActive_(this.node!)}"
      ?active="${this.isActive_(this.node!)}" ?unloaded="${!this.node!.live}"
      ?hibernated="${this.node!.hibernated}"
      ?selected="${this.isSelected_(this.node!)}"
      ?claude="${this.node!.claude}" ?unseen="${this.node!.unseen}"
      title="${this.getFullTitle_(this.node!)}" @click="${this.onTabClick_}"
      @dblclick="${this.onTabDblclick_}" @mousedown="${this.onTabMousedown_}"
      @auxclick="${this.onTabAuxclick_}"
      @pointerleave="${this.onTabPointerleave_}">
    ${this.hasTreeChildren_() ? html`
      <button class="tree-toggle" tabindex="-1" aria-hidden="true"
          ?collapsed="${this.tree!.collapsed}"
          @click="${this.onTreeToggleClick_}"
          @dblclick="${this.onTreeToggleDblclick_}">
        <svg viewBox="0 0 8 8"><path d="M2.5 1.5L5.5 4L2.5 6.5"></path></svg>
      </button>` : nothing}
    <img class="favicon" src="${this.getFaviconUrl_(this.node!)}" alt=""
        data-node-id="${this.node!.id}"
        ?away="${this.isAwayFromSavedUrl_(this.node!)}"
        title="${this.getFaviconTitle_(this.node!) ?? nothing}"
        @dblclick="${this.onFaviconDblclick_}">
    ${this.isEditing_(this.node!) ? html`
      <input class="title-input tab-title-input" spellcheck="false"
          autocomplete="off"
          .value="${this.getFullTitle_(this.node!)}" aria-label="${i18n('nodeTabName')}"
          @click="${this.onTitleInputClick_}"
          @dblclick="${this.onTitleInputDblclick_}"
          @keydown="${this.onTitleKeydown_}" @blur="${this.onTitleBlur_}">` : html`
      <span class="title">${this.getTitle_(this.node!)}</span>`}
    ${this.node!.badgeCount ? html`
      <span class="tab-badge" role="status" ?dot="${this.node!.badgeCount < 0}"
          aria-label="${this.getBadgeLabel_(this.node!)}"
          >${this.node!.badgeCount < 0 ? '' :
              this.node!.badgeCount > 99 ? '99+' :
              String(this.node!.badgeCount)}</span>` : nothing}
    ${this.node!.shared ? html`
      <span class="shared-badge" role="img"
          aria-label="${this.node!.sharedTooltip}"
          title="${this.node!.sharedTooltip}">
        <svg viewBox="0 0 16 16" aria-hidden="true">
          <circle cx="6" cy="5.5" r="2.25"></circle>
          <path d="M2 13c0-2.2 1.8-3.75 4-3.75S10 10.8 10 13"></path>
          <circle cx="11.25" cy="6.25" r="1.75"></circle>
          <path d="M11 9.4c1.8.1 3 1.4 3 3.1"></path>
        </svg>
      </span>` : nothing}
    ${this.hasAudio_(this.node!) ? html`
      <button class="audio" data-node-id="${this.node!.id}"
          ?muted="${this.isMuted_(this.node!)}"
          aria-label="${this.getAudioLabel_(this.node!)}"
          title="${this.getAudioLabel_(this.node!)}"
          @click="${this.onAudioClick_}" @dblclick="${this.onAudioDblclick_}">
        ${speakerIcon(this.isMuted_(this.node!))}
      </button>` : nothing}
    <button class="close" data-node-id="${this.node!.id}"
        ?armed="${this.isCloseArmed_(this.node!)}"
        aria-label="${this.getCloseLabel_(this.node!)}"
        title="${this.getCloseTitle_(this.node!)}"
        @click="${this.onCloseClick_}" @dblclick="${this.onCloseDblclick_}"
        @pointerleave="${this.onClosePointerleave_}">${this.getCloseGlyph_(this.node!)}</button>
  </div>` : nothing}
${this.isSplit_() ? html`
  <div class="split row" draggable="true" data-node-id="${this.node!.id}"
      ?selected="${this.isSelected_(this.node!)}"
      data-drag-id="${this.tree?.id ?? nothing}">
    ${this.hasTreeChildren_() ? html`
      <button class="tree-toggle" tabindex="-1" aria-hidden="true"
          ?collapsed="${this.tree!.collapsed}"
          @click="${this.onTreeToggleClick_}"
          @dblclick="${this.onTreeToggleDblclick_}">
        <svg viewBox="0 0 8 8"><path d="M2.5 1.5L5.5 4L2.5 6.5"></path></svg>
      </button>` : nothing}
    ${repeat(this.getChildren_(), (pane: Node) => pane.id, (pane: Node) => html`
      <div class="tab pane" role="tab" tabindex="-1"
          data-node-id="${pane.id}"
          aria-selected="${this.isActive_(pane)}"
          ?active="${this.isActive_(pane)}" ?unloaded="${!pane.live}"
          ?hibernated="${pane.hibernated}"
          ?claude="${pane.claude}"
          title="${this.getFullTitle_(pane)}" @click="${this.onTabClick_}"
          @dblclick="${this.onTabDblclick_}"
          @mousedown="${this.onTabMousedown_}"
          @auxclick="${this.onTabAuxclick_}"
          @pointerleave="${this.onTabPointerleave_}">
        <img class="favicon" src="${this.getFaviconUrl_(pane)}" alt=""
            data-node-id="${pane.id}" ?away="${this.isAwayFromSavedUrl_(pane)}"
            title="${this.getFaviconTitle_(pane) ?? nothing}"
            @dblclick="${this.onFaviconDblclick_}">
        ${this.isEditing_(pane) ? html`
          <input class="title-input tab-title-input" spellcheck="false"
          autocomplete="off"
              .value="${this.getFullTitle_(pane)}" aria-label="${i18n('nodeTabName')}"
              @click="${this.onTitleInputClick_}"
              @dblclick="${this.onTitleInputDblclick_}"
              @keydown="${this.onTitleKeydown_}" @blur="${this.onTitleBlur_}">` : html`
          <span class="title">${this.getTitle_(pane)}</span>`}
        ${this.hasAudio_(pane) ? html`
          <button class="audio" data-node-id="${pane.id}"
              ?muted="${this.isMuted_(pane)}"
              aria-label="${this.getAudioLabel_(pane)}"
              title="${this.getAudioLabel_(pane)}"
              @click="${this.onAudioClick_}"
              @dblclick="${this.onAudioDblclick_}">
            ${speakerIcon(this.isMuted_(pane))}
          </button>` : nothing}
        <button class="close" data-node-id="${pane.id}"
            ?armed="${this.isCloseArmed_(pane)}"
            aria-label="${this.getCloseLabel_(pane)}"
            title="${this.getCloseTitle_(pane)}"
            @click="${this.onCloseClick_}" @dblclick="${this.onCloseDblclick_}"
            @pointerleave="${this.onClosePointerleave_}">${this.getCloseGlyph_(pane)}</button>
      </div>`)}
  </div>` : nothing}
${this.isTabTree_() ? html`
  <compass-sidebar-node .node="${this.getTreeHead_()}" .tree="${this.node}"
      .activeId="${this.activeId}" .selectedIds="${this.selectedIds}" .profileId="${this.profileId}"
      .pinned="${this.pinned}">
  </compass-sidebar-node>
  ${!this.isCollapsed_() ? html`
    <div class="folder-children tree-children" role="group">
      ${repeat(this.getChildren_().slice(1), (child: Node) => child.id,
               (child: Node) => html`
        <compass-sidebar-node .node="${child}" .activeId="${this.activeId}" .selectedIds="${this.selectedIds}"
            .profileId="${this.profileId}" .pinned="${this.pinned}">
        </compass-sidebar-node>`)}
    </div>` : nothing}` : nothing}
${this.isFolder_() ? html`
  <div class="folder-row row" draggable="true" data-node-id="${this.node!.id}"
      role="treeitem" tabindex="-1" aria-expanded="${!this.isCollapsed_()}"
      @click="${this.onFolderClick_}">
    ${this.node!.liveFolder ? html`
      <span class="live-icon" aria-hidden="true"
          ?refreshing="${this.liveState_().refreshing}"
          style="${this.liveIconStyle_()}"></span>` : html`
      <svg class="folder-icon" viewBox="0 0 16 16" aria-hidden="true"
          ?open="${!this.isCollapsed_()}" ?colored="${!!this.node!.color}"
          style="${this.folderIconStyle_()}">
        <path class="back"
            d="M1.5 12.5V4a1 1 0 0 1 1-1h3.4l1.5 1.5h5.6a1 1 0 0 1 1 1v7a1 1 0 0 1-1 1h-10.5a1 1 0 0 1-1-1z">
        </path>
        <path class="front"></path>
      </svg>`}
    ${this.isEditing_(this.node!) ? html`
      <input class="title-input folder-title-input" spellcheck="false"
          autocomplete="off" .value="${this.node!.title}"
          aria-label="${i18n('nodeFolderName')}" @click="${this.onTitleInputClick_}"
          @keydown="${this.onTitleKeydown_}" @blur="${this.onTitleBlur_}">` : html`
      <span class="title" @dblclick="${this.onFolderTitleDblclick_}">
        ${this.node!.title}
      </span>`}
    ${this.node!.shared ? html`
      <span class="shared-badge" role="img"
          aria-label="${this.node!.sharedTooltip}"
          title="${this.node!.sharedTooltip}">
        <svg viewBox="0 0 16 16" aria-hidden="true">
          <circle cx="6" cy="5.5" r="2.25"></circle>
          <path d="M2 13c0-2.2 1.8-3.75 4-3.75S10 10.8 10 13"></path>
          <circle cx="11.25" cy="6.25" r="1.75"></circle>
          <path d="M11 9.4c1.8.1 3 1.4 3 3.1"></path>
        </svg>
      </span>` : nothing}
    ${this.liveState_().error ? html`
      <span class="live-error" role="img" aria-label="${this.liveState_().error}"
          title="${this.liveState_().error}"></span>` : nothing}
    ${this.isCollapsed_() && this.unseenCount_() ? html`
      <span class="live-unseen-count"
          aria-label="${this.getUnseenLabel_(this.unseenCount_())}">${this.unseenCount_()}</span>`
      : nothing}
    <button class="close" aria-label="${i18n('nodeDeleteFolder')}"
        @click="${this.onDeleteFolderClick_}">&times;</button>
  </div>
  ${!this.isCollapsed_() ? html`
    <div class="folder-children" role="group">
      ${repeat(this.getChildren_(), (child: Node) => child.id,
               (child: Node) => html`
        <compass-sidebar-node .node="${child}" .activeId="${this.activeId}" .selectedIds="${this.selectedIds}"
            .profileId="${this.profileId}" .pinned="${this.pinned}">
        </compass-sidebar-node>`)}
    </div>` : nothing}` : nothing}
<!--_html_template_end_-->`;
  // clang-format on
}
