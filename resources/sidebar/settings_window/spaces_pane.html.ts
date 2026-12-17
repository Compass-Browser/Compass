// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing, repeat} from '//resources/lit/v3_0/lit.rollup.js';

import {emojiPickerLabels} from '../emoji_picker_labels.js';
import {i18n, i18nF} from '../i18n.js';

import type {Space} from '../sidebar.mojom-webui.js';
import type {SpaceGlyph} from '../space_glyphs.js';
import type {ArchiveDelay} from '../space_options.js';

import type {CompassSettingsSpacesPaneElement, SpaceGroup} from './spaces_pane.js';

export function getHtml(this: CompassSettingsSpacesPaneElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${repeat(this.getGroups_(), (group: SpaceGroup) => group.profileId,
    (group: SpaceGroup, index: number) => html`
  <section class="row-group" data-row="${index === 0 ? 'spaces' : nothing}">
    <div class="group-header">
      <h2 class="group-title">${this.getGroupTitle_(group)}</h2>
      <button class="pill small" data-profile-id="${group.profileId}"
          aria-label="${i18nF('spacesPaneNewSpaceIn', group.profileName)}"
          @click="${this.onAddClick_}">
        ${i18n('spacesPaneNewSpace')}
      </button>
    </div>
    <div class="group">
      ${group.spaces.length === 0 ? html`
        <div class="row control-row">
          <span class="row-text">
            <span class="row-detail">
              ${i18n('spacesPaneNoSpaces')}
            </span>
          </span>
        </div>` : nothing}
      ${repeat(group.spaces, (space: Space) => space.id,
          (space: Space) => html`
        <div class="row control-row space-row" data-space-id="${space.id}"
            ?expanded="${this.isExpanded_(space)}">
          <span class="space-swatch" style="${this.getSpaceStyle_(space)}"
              aria-hidden="true">
            ${this.getSpaceSymbol_(space) ? html`
              <compass-icon name="${this.getSpaceSymbol_(space)!.icon}">
              </compass-icon>` : html`<span>${this.getSpaceIconText_(space)}</span>`}
          </span>
          <span class="row-text">
            <input class="field space-name" type="text"
                aria-label="${i18nF('spacesPaneNameOf', space.name)}" data-space-id="${space.id}"
                spellcheck="false" autocomplete="off"
                ?disabled="${space.viewOnly}" .value="${space.name}"
                @change="${this.onNameChange_}"
                @keydown="${this.onNameKeydown_}">
            <span class="row-detail" ?hidden="${!this.getSpaceDetail_(space)}">
              ${this.getSpaceDetail_(space)}
            </span>
          </span>
          <button class="pill small move" data-space-id="${space.id}"
              data-step="up" title="${i18n('spacesPaneMoveUp')}"
              aria-label="${i18nF('spacesPaneMoveSpaceUp', space.name)}"
              ?disabled="${!this.canMoveUp_(space)}"
              @click="${this.onMoveClick_}">
            ↑
          </button>
          <button class="pill small move" data-space-id="${space.id}"
              data-step="down" title="${i18n('spacesPaneMoveDown')}"
              aria-label="${i18nF('spacesPaneMoveSpaceDown', space.name)}"
              ?disabled="${!this.canMoveDown_(space)}"
              @click="${this.onMoveClick_}">
            ↓
          </button>
          <button class="pill small" data-space-id="${space.id}"
              aria-expanded="${this.isExpanded_(space)}"
              @click="${this.onExpandClick_}">
            ${this.isExpanded_(space) ? i18n('done') :
                                        i18n('spacesPaneEditEllipsis')}
          </button>
        </div>
        ${this.isExpanded_(space) ? html`
          <div class="space-details">
            <div class="row control-row space-detail-row">
              <span class="row-text"><span class="row-label">${i18n('spacesPaneIcon')}</span></span>
              <div class="space-icons" role="radiogroup" aria-label="${i18n('spacesPaneIcon')}">
                <button class="icon-choice" role="radio"
                    data-space-id="${space.id}" data-symbol=""
                    title="${i18n('spacesPaneNoIcon')}"
                    aria-label="${i18n('spacesPaneNoIcon')}"
                    aria-checked="${this.isIcon_(space, '')}"
                    ?selected="${this.isIcon_(space, '')}"
                    ?disabled="${space.viewOnly}"
                    @click="${this.onSymbolClick_}">
                  ${this.getSpaceInitial_(space)}
                </button>
                ${this.quickGlyphs_.map((glyph: SpaceGlyph) => html`
                  <button class="icon-choice" role="radio"
                      data-space-id="${space.id}" data-symbol="${glyph.name}"
                      title="${this.getGlyphLabel_(glyph)}"
                      aria-label="${this.getGlyphLabel_(glyph)}"
                      aria-checked="${this.isIcon_(space, glyph.name)}"
                      ?selected="${this.isIcon_(space, glyph.name)}"
                      ?disabled="${space.viewOnly}"
                      @click="${this.onSymbolClick_}">
                    <compass-icon name="${glyph.icon}"
                        ?filled="${this.isIcon_(space, glyph.name)}">
                    </compass-icon>
                  </button>`)}
                <button class="icon-choice glyph-choice"
                    title="${this.getOtherGlyph_(space) ?
                        this.getGlyphLabel_(this.getOtherGlyph_(space)!) :
                        i18n('glyphPickerMore')}"
                    aria-label="${i18n('glyphPickerMore')}"
                    aria-expanded="${this.isGlyphOpen_(space)}"
                    ?selected="${!!this.getOtherGlyph_(space)}"
                    ?disabled="${space.viewOnly}"
                    @click="${this.onGlyphButtonClick_}">
                  <compass-icon name="${this.getOtherGlyph_(space)?.icon ?? 'add'}"
                      ?filled="${!!this.getOtherGlyph_(space)}"></compass-icon>
                </button>
                <button class="icon-choice emoji-choice"
                    title="${i18n('spacesPaneEmoji')}"
                    aria-label="${i18n('spacesPaneEmoji')}"
                    aria-expanded="${this.isEmojiOpen_(space)}"
                    ?selected="${!!space.icon?.emoji}"
                    ?disabled="${space.viewOnly}"
                    @click="${this.onEmojiButtonClick_}">
                  ${space.icon?.emoji ?? html`
                    <compass-icon class="emoji-add" name="emoji"></compass-icon>`}
                </button>
              </div>
            </div>
            ${this.isEmojiOpen_(space) ? html`
              <div class="row space-emoji-row">
                <compass-emoji-picker data-space-id="${space.id}"
                    .selected="${space.icon?.emoji ?? ''}"
                    .labels="${emojiPickerLabels()}"
                    @emoji-pick="${this.onEmojiPick_}"
                    @keydown="${this.onPickerKeydown_}">
                </compass-emoji-picker>
              </div>` : nothing}
            ${this.isGlyphOpen_(space) ? html`
              <div class="row space-emoji-row">
                <compass-glyph-picker data-space-id="${space.id}"
                    .selected="${space.icon?.symbol ?? ''}"
                    @glyph-pick="${this.onGlyphPick_}"
                    @keydown="${this.onPickerKeydown_}">
                </compass-glyph-picker>
              </div>` : nothing}
            <div class="row control-row space-detail-row">
              <span class="row-text"><span class="row-label">${i18n('spacesPaneTheme')}</span></span>
              <span class="theme-chip" style="${this.getSpaceStyle_(space)}">
              </span>
              <button class="pill small"
                  aria-expanded="${this.isThemeOpen_(space)}"
                  ?disabled="${space.viewOnly}" @click="${this.onThemeClick_}">
                ${this.isThemeOpen_(space) ? i18n('done') :
                                          i18n('spacesPaneEditThemeEllipsis')}
              </button>
            </div>
            ${this.isThemeOpen_(space) ? html`
              <div class="row space-theme-row">
                <compass-theme-editor .space="${space}"
                    .handler="${this.getHandler_()}">
                </compass-theme-editor>
              </div>` : nothing}
            <div class="row control-row space-detail-row"
                ?hidden="${!this.hasProfiles_()}">
              <span class="row-text">
                <span class="row-label">${i18n('spacesPaneProfile')}</span>
                <span class="row-detail">
                  ${i18n('spacesPaneProfileDetail')}
                </span>
              </span>
              <select class="popup" aria-label="${i18nF('spacesPaneProfileOf', space.name)}"
                  data-space-id="${space.id}" @change="${this.onProfileChange_}">
                ${this.profiles_.map(profile => html`
                  <option value="${profile.id}"
                      ?selected="${profile.id === space.profileId}">
                    ${profile.name}
                  </option>`)}
                <option value="">${i18n('spacesPaneNewProfileEllipsis')}</option>
              </select>
            </div>
            <div class="row control-row space-detail-row">
              <span class="row-text">
                <span class="row-label">${i18n('spacesPaneArchiveAfter')}</span>
              </span>
              <select class="popup" aria-label="${i18n('spacesPaneArchiveAfter')}"
                  data-space-id="${space.id}"
                  @change="${this.onArchiveDelayChange_}">
                ${this.archiveDelays_.map((delay: ArchiveDelay) => html`
                  <option value="${delay.hours}"
                      ?selected="${delay.hours === space.archiveAfterHours}">
                    ${delay.label}
                  </option>`)}
              </select>
            </div>
            <label class="row control-row space-detail-row"
                ?hidden="${!this.canChangeSync_(space)}">
              <span class="row-text">
                <span class="row-label">${i18n('spacesPaneSync')}</span>
              </span>
              <input type="checkbox" class="switch" data-space-id="${space.id}"
                  .checked="${space.synced}" @change="${this.onSyncChange_}">
            </label>
            <div class="row control-row confirm-row"
                ?hidden="${!this.isConfirmingUnsync_(space)}">
              <span class="row-text">
                <span class="row-detail">
                  ${i18nF('spacesPaneUnsyncConfirm', space.name)}
                </span>
              </span>
              <button class="pill" @click="${this.onUnsyncCancelClick_}">
                ${i18n('cancel')}
              </button>
              <button class="pill danger" data-space-id="${space.id}"
                  @click="${this.onUnsyncConfirmClick_}">
                ${i18n('spacesPaneStopSyncing')}
              </button>
            </div>
            <div class="row control-row space-detail-row"
                ?hidden="${this.isConfirmingDelete_(space)}">
              <span class="row-text"></span>
              <button class="pill export" data-space-id="${space.id}"
                  @click="${this.onExportClick_}">
                ${i18n('spacesPaneExportEllipsis')}
              </button>
              <button class="pill danger" data-space-id="${space.id}"
                  ?disabled="${!this.canDelete_()}"
                  @click="${this.onDeleteClick_}">
                ${i18n('spacesPaneDeleteSpaceEllipsis')}
              </button>
            </div>
            <div class="row control-row confirm-row"
                ?hidden="${!this.isConfirmingDelete_(space)}">
              <span class="row-text">
                <span class="row-detail">${this.getDeleteText_(space)}</span>
              </span>
              <button class="pill" @click="${this.onDeleteCancelClick_}">
                ${i18n('cancel')}
              </button>
              <button class="pill danger" data-space-id="${space.id}"
                  @click="${this.onDeleteConfirmClick_}">
                ${i18n('delete')}
              </button>
            </div>
          </div>` : nothing}`)}
    </div>
  </section>`)}
<section class="row-group">
  <div class="group">
    <div class="row control-row">
      <span class="row-text">
        <span class="row-label">${i18n('spacesPaneExportSpaces')}</span>
        <span class="row-detail">
          ${i18n('spacesPaneExportSpacesDetail')}
        </span>
      </span>
      <button class="pill" id="exportAll" @click="${this.onExportAllClick_}">
        ${i18n('spacesPaneExportEllipsis')}
      </button>
    </div>
  </div>
</section>
<!--_html_template_end_-->`;
  // clang-format on
}
