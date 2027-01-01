// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing, repeat} from '//resources/lit/v3_0/lit.rollup.js';

import type {CompassSidebarAppElement, Preview} from './app.js';
import {i18n} from './i18n.js';
import {speakerIcon} from './speaker_icon.js';
import type {Node, RoomNotice, Space} from './sidebar.mojom-webui.js';

export function getHtml(this: CompassSidebarAppElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.miniPlayersOnTop_ && this.nowPlaying_.length ? html`
  <compass-now-playing .items="${this.nowPlaying_}" on-top
      ?compact="${this.compactMiniPlayers_}"></compass-now-playing>` : nothing}
<div id="favorites" ?hidden="${this.isBlankWindow_()}" role="list" aria-label="${i18n('sidebarFavorites')}"
    ?empty="${this.isFavoritesEmpty_()}" ?dragging="${this.dragActive_}"
    ?compact="${this.compactFavorites_}"
    per-row="${this.favoritesPerRow_ || nothing}"
    style="${this.favoritesPerRow_ ?
        `--per-row: ${this.favoritesPerRow_}` : nothing}"
    @pointerover="${this.onSectionsPointerover_}"
    @pointerleave="${this.onSectionsPointerleave_}"
    @pointerdown="${this.onSectionsPointerdown_}"
    @focusin="${this.onFavoritesFocusin_}"
    @focusout="${this.onSectionsFocusout_}"
    @keydown="${this.onFavoritesKeydown_}"
    @contextmenu="${this.onEntriesContextmenu_}"
    @dragstart="${this.onDragstart_}"
    @dragover="${this.onDragover_}" @dragleave="${this.onDragleave_}"
    @drop="${this.onDrop_}" @dragend="${this.onDragend_}">
  ${this.isFavoritesEmpty_() ? html`
    <div class="hint" data-flip="favorites-hint">
      ${i18n('sidebarFavoritesHint')}
    </div>` : nothing}
  ${repeat(this.getFavorites_(), (node: Node) => node.id, (node: Node) => html`
    <div class="tile" role="listitem" draggable="true" tabindex="-1"
        data-node-id="${node.id}" title="${this.getTileTitle_(node)}"
        ?active="${this.isActive_(node)}" ?unloaded="${!node.live}"
        ?hibernated="${node.hibernated}"
        ?claude="${node.claude}" ?away="${this.isTileAway_(node)}"
        @click="${this.onTileClick_}" @dblclick="${this.onTileDblclick_}">
      <img class="favicon" alt=""
          src="${this.getFaviconUrl_(node.savedUrl || node.url, 32)}">
      ${this.isTileAway_(node) ? html`
        <compass-icon class="favicon-back" name="undo"></compass-icon>` :
        nothing}
      ${node.offSavedSite ? html`
        <img class="tile-site" alt=""
            src="${this.getFaviconUrl_(node.url, 16)}">` : nothing}
      ${node.badgeCount ? html`
        <span class="tile-badge" role="status"
            aria-label="${this.getBadgeLabel_(node)}"></span>` :
        nothing}
      ${this.hasAudio_(node) ? html`
        <button class="audio" data-node-id="${node.id}"
            ?muted="${this.isMuted_(node)}"
            aria-label="${this.getAudioLabel_(node)}"
            title="${this.getAudioLabel_(node)}"
            @click="${this.onTileAudioClick_}"
            @dblclick="${this.onTileAudioDblclick_}">
          ${speakerIcon(this.isMuted_(node))}
        </button>` : nothing}
    </div>`)}
</div>
<div id="stage">
  <div id="spacePane">
    <div id="spaceName" ?hidden="${this.isBlankWindow_()}" title="${this.getSpaceNameTitle_()}"
        role="${this.canFoldPinned_() ? 'button' : nothing}"
        tabindex="${this.canFoldPinned_() ? 0 : nothing}"
        aria-expanded="${this.canFoldPinned_() ?
            String(!this.pinnedCollapsed_) : nothing}"
        ?foldable="${this.canFoldPinned_()}"
        @click="${this.onSpaceNameClick_}"
        @keydown="${this.onSpaceNameKeydown_}"
        @dblclick="${this.onSpaceNameDblclick_}">
      <span class="space-name-text">${this.getActiveSpaceName_()}</span>
      ${this.canFoldPinned_() ? html`
        <compass-icon class="pinned-fold" name="chevron" aria-hidden="true"
            ?collapsed="${this.pinnedCollapsed_}"></compass-icon>` : nothing}
    </div>
    <div id="sections" tabindex="0" aria-label="${i18n('sidebarTabs')}"
        @focusin="${this.onSectionsFocusin_}"
        @focusout="${this.onSectionsFocusout_}"
        @keydown="${this.onSectionsKeydown_}"
        @contextmenu="${this.onEntriesContextmenu_}"
        @pointerover="${this.onSectionsPointerover_}"
        @pointerleave="${this.onSectionsPointerleave_}"
        @pointerdown="${this.onSectionsPointerdown_}"
        @scroll="${this.onSectionsScroll_}"
        @dragstart="${this.onDragstart_}"
        @dragover="${this.onDragover_}" @dragleave="${this.onDragleave_}"
        @drop="${this.onDrop_}" @dragend="${this.onDragend_}"
        @folder-toggle="${this.onFolderToggle_}"
        @tab-click="${this.onTabClick_}">
      ${this.roomNotices_.map((notice: RoomNotice) => html`
        <div class="room-notice" role="status">
          <span>${notice.text}</span>
          <button aria-label="${i18n('sidebarDismiss')}" data-room-id="${notice.roomId}"
              @click="${this.onDismissRoomNoticeClick_}"><compass-icon name="close"></compass-icon></button>
        </div>`)}
      ${this.hasPinned_ ? html`
        <div id="pinned" class="section" role="tree"
            aria-label="${i18n('sidebarPinned')}"
            ?bare="${this.getShownPinned_().length === 0}"
            ?dragging="${this.dragActive_ || this.linkDragging_}">
          ${repeat(this.getShownPinned_(), (node: Node) => node.id,
                   (node: Node) => html`
            <compass-sidebar-node .node="${node}" .activeId="${this.activeId_}" .selectedIds="${this.selectedIds_}"
                .profileId="${this.getProfileId_()}" pinned>
            </compass-sidebar-node>`)}
        </div>
        <div class="divider" data-flip="divider"></div>
      ` : nothing}
      <div class="section-header" data-flip="today-header">
        <span>${i18n('sidebarToday')}</span>
        ${this.tidyAvailable_ ? html`
          <button id="tidyToday" ?busy="${this.tidyBusy_}"
              ?disabled="${!this.canTidy_()}"
              title="${this.tidyBusy_ ? i18n('sidebarTidyingTooltip') :
                  i18n('sidebarTidyTooltip')}"
              @click="${this.onTidyClick_}">${
              this.tidyBusy_ ? i18n('sidebarTidying') :
                  i18n('sidebarTidy')}</button>` : nothing}
        ${this.getToday_().length ? html`
          <button id="clearToday" title="${i18n('sidebarClearTodayTooltip')}"
              @click="${this.onClearTodayClick_}">${i18n('sidebarClear')}</button>` :
          nothing}
        <button id="newTodayFolder" class="new-folder"
            aria-label="${i18n('sidebarNewTodayFolder')}"
            title="${i18n('sidebarNewFolder')}"
            @click="${this.onNewTodayFolderClick_}">
          <compass-icon name="add"></compass-icon>
        </button>
        ${!this.isBlankWindow_() ? html`
          <button id="archiveButton"
              aria-label="${i18n('sidebarArchivedTabs')}"
              title="${i18n('sidebarArchivedTabs')}" aria-haspopup="dialog"
              @click="${this.onArchiveButtonClick_}">
            <compass-icon name="archive"></compass-icon>
          </button>` : nothing}
      </div>
      <div id="today" class="section" role="tablist"
          ?empty="${this.isTodayEmpty_()}"
          ?dragging="${this.dragActive_ || this.linkDragging_}">
        ${repeat(this.getToday_(), (node: Node) => node.id,
                 (node: Node) => html`
          <compass-sidebar-node .node="${node}" .activeId="${this.activeId_}" .selectedIds="${this.selectedIds_}"
              .profileId="${this.getProfileId_()}">
          </compass-sidebar-node>`)}
      </div>
    </div>
    <button id="newTab" data-flip="new-tab" @click="${this.onNewTabClick_}">
      <span class="plus"><compass-icon name="add"></compass-icon></span>${i18n('sidebarNewTab')}
    </button>
  </div>
  ${repeat(this.previews_, (preview: Preview) => preview.space.id,
           (preview: Preview) => html`
    <compass-sidebar-preview side="${preview.side}" aria-hidden="true"
        active-tab="${this.activeTabLook_}"
        folder-style="${this.folderStyle_}"
        .space="${preview.space}" .tree="${preview.tree}"
        .entriesScrollTop="${preview.scrollTop}">
    </compass-sidebar-preview>`)}
  ${this.toast_ ? html`
    <div id="toast" role="status">
      <span class="text">${this.toast_.text}</span>
      ${this.toast_.undoTidyId || this.toast_.undoDeleteId ? html`
        <button id="toastUndo" @click="${this.onToastUndoClick_}">
          ${i18n('sidebarUndo')}
        </button>
      ` : nothing}
      <button id="toastClose" aria-label="${i18n('sidebarDismiss')}"
          title="${i18n('sidebarDismiss')}"
          @click="${this.onToastCloseClick_}"><compass-icon name="close"></compass-icon></button>
    </div>` : nothing}
</div>
<compass-update-notice .ready="${this.updateReady_}"></compass-update-notice>
<compass-whats-new-notice .lead="${this.whatsNewLead_}">
</compass-whats-new-notice>
${!this.miniPlayersOnTop_ ? html`
  <compass-now-playing .items="${this.nowPlaying_}"
      ?compact="${this.compactMiniPlayers_}"></compass-now-playing>` : nothing}
<div id="spaces" role="tablist" aria-label="${i18n('sidebarSpaces')}"
    ?hidden="${this.isBlankWindow_() && !this.appMenuShown_}"
    ?with-menu="${this.appMenuShown_}"
    style="--count: ${this.getSpacesRowCount_()}">
  ${this.appMenuShown_ ? html`
    <button id="appMenu" aria-hidden="true" tabindex="-1"
        title="${i18n('sidebarAppMenu')}"
        ?focused="${this.appMenuFocused_}" ?open="${this.appMenuOpen_}"
        @click="${this.onAppMenuClick_}">
      <compass-icon name="menu"></compass-icon>
    </button>` : nothing}
  ${repeat(this.getShownSpaces_(), (space: Space) => space.id, (space: Space) => html`
    <button class="space" role="tab" data-space-id="${space.id}"
        data-flip="space-${space.id}" draggable="true"
        title="${this.getSpaceTitle_(space)}"
        aria-label="${this.getSpaceTitle_(space)}"
        aria-selected="${this.isActiveSpace_(space)}"
        ?active="${this.isActiveSpace_(space)}"
        ?local-only="${!space.synced}"
        @click="${this.onSpaceClick_}"
        @contextmenu="${this.onSpaceContextmenu_}"
        @dragstart="${this.onSpaceDragstart_}"
        @dragend="${this.onDragend_}"
        @dragover="${this.onSpaceDragover_}"
        @dragleave="${this.onSpaceDragleave_}"
        @drop="${this.onSpaceDrop_}">
      ${this.getSpaceSymbol_(space) ? html`
        <compass-icon class="space-symbol"
            name="${this.getSpaceSymbol_(space)!.icon}"
            ?filled="${this.isActiveSpace_(space)}"></compass-icon>` :
        html`<span class="${this.getSpaceIconClass_(space)}">${
            this.getSpaceIconText_(space)}</span>`}
    </button>`)}
  ${!this.isBlankWindow_() ? html`
    <button id="addSpace" aria-label="${i18n('sidebarNewMenu')}"
        title="${i18n('sidebarNewMenu')}" aria-haspopup="menu"
        @click="${this.onAddSpaceClick_}">
      <compass-icon name="add"></compass-icon>
    </button>` : nothing}
</div>
<div id="ghosts" aria-hidden="true"></div>
<!--_html_template_end_-->`;
  // clang-format on
}
