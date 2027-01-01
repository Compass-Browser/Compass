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
        <compass-icon name="chevron"></compass-icon>
      </button>` : nothing}
    <img class="favicon" src="${this.getFaviconUrl_(this.node!)}" alt=""
        data-node-id="${this.node!.id}"
        ?away="${this.isAwayFromSavedUrl_(this.node!)}"
        title="${this.getFaviconTitle_(this.node!) ?? nothing}"
        @click="${this.onFaviconClick_}"
        @dblclick="${this.onFaviconDblclick_}">
    ${this.isAwayFromSavedUrl_(this.node!) ? html`
      <compass-icon class="favicon-back" name="undo"></compass-icon>` :
      nothing}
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
        <compass-icon name="shared"></compass-icon>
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
        @pointerleave="${this.onClosePointerleave_}">
      <compass-icon name="${this.getCloseIcon_(this.node!)}"></compass-icon>
    </button>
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
        <compass-icon name="chevron"></compass-icon>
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
            @click="${this.onFaviconClick_}"
            @dblclick="${this.onFaviconDblclick_}">
        ${this.isAwayFromSavedUrl_(pane) ? html`
          <compass-icon class="favicon-back" name="undo"></compass-icon>` :
          nothing}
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
            @pointerleave="${this.onClosePointerleave_}">
          <compass-icon name="${this.getCloseIcon_(pane)}"></compass-icon>
        </button>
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
${this.isDivider_() ? html`
  <div class="item-divider row" draggable="true" role="treeitem" tabindex="-1"
      data-node-id="${this.node!.id}"
      aria-label="${this.node!.title || i18n('sidebarDivider')}"
      title="${this.node!.title || nothing}"
      @dblclick="${this.onDividerDblclick_}">
    ${this.getOwnGlyph_() ? html`
      <compass-icon class="own-icon" name="${this.getOwnGlyph_()!}"
          ?colored="${!!this.node!.color}" style="${this.folderIconStyle_()}">
      </compass-icon>` : nothing}
    ${this.getOwnEmoji_() ? html`
      <span class="own-emoji" aria-hidden="true">${this.getOwnEmoji_()}</span>` :
      nothing}
    ${this.isEditing_(this.node!) ? html`
      <input class="title-input divider-title-input" spellcheck="false"
          autocomplete="off" .value="${this.node!.title}"
          placeholder="${i18n('sidebarDividerTitle')}"
          aria-label="${i18n('sidebarDividerTitle')}"
          @click="${this.onTitleInputClick_}"
          @dblclick="${this.onTitleInputDblclick_}"
          @keydown="${this.onTitleKeydown_}" @blur="${this.onTitleBlur_}">` :
      nothing}
    ${this.node!.title && !this.isEditing_(this.node!) ? html`
      <span class="divider-title">${this.node!.title}</span>` : nothing}
    <span class="divider-line"></span>
  </div>` : nothing}
${this.isFolder_() ? html`
  <div class="folder-row row" draggable="true" data-node-id="${this.node!.id}"
      role="treeitem" tabindex="-1" aria-expanded="${!this.isCollapsed_()}"
      @click="${this.onFolderClick_}">
    ${this.node!.liveFolder ? html`
      <span class="live-icon" aria-hidden="true"
          ?refreshing="${this.liveState_().refreshing}"
          style="${this.liveIconStyle_()}"></span>` : nothing}
    ${this.getOwnGlyph_() ? html`
      <compass-icon class="own-icon" name="${this.getOwnGlyph_()!}"
          ?colored="${!!this.node!.color}" style="${this.folderIconStyle_()}">
      </compass-icon>` : nothing}
    ${this.getOwnEmoji_() ? html`
      <span class="own-emoji" aria-hidden="true">${this.getOwnEmoji_()}</span>` :
      nothing}
    ${!this.node!.liveFolder && !this.hasOwnIcon_() ? html`
      <svg class="folder-icon" viewBox="0 0 24 24" aria-hidden="true"
          ?open="${!this.isCollapsed_()}" ?colored="${!!this.node!.color}"
          style="${this.folderIconStyle_()}">
        <path class="back"></path>
        <path class="front"></path>
        <path class="detail"></path>
      </svg>` : nothing}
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
        <compass-icon name="shared"></compass-icon>
      </span>` : nothing}
    ${this.liveState_().error ? html`
      <span class="live-error" role="img" aria-label="${this.liveState_().error}"
          title="${this.liveState_().error}"></span>` : nothing}
    ${this.isCollapsed_() && this.unseenCount_() ? html`
      <span class="live-unseen-count"
          aria-label="${this.getUnseenLabel_(this.unseenCount_())}">${this.unseenCount_()}</span>`
      : nothing}
    <button class="close" ?armed="${this.isCloseArmed_(this.node!)}"
        aria-label="${i18n('nodeDeleteFolder')}"
        title="${this.getDeleteFolderTitle_()}"
        @click="${this.onDeleteFolderClick_}"
        @dblclick="${this.onCloseDblclick_}"
        @pointerleave="${this.onClosePointerleave_}">
      <compass-icon name="close"></compass-icon>
    </button>
    ${this.hasOwnIcon_() ? html`
      <compass-icon class="folder-chevron" name="chevron"
          ?collapsed="${this.isCollapsed_()}"></compass-icon>` : nothing}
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
