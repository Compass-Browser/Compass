// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {emojiPickerLabels} from '../emoji_picker_labels.js';
import {i18n, i18nF} from '../i18n.js';

import type {SpaceGlyph} from '../space_glyphs.js';
import type {ArchiveDelay} from '../space_options.js';

import type {CompassSettingsSpacePageElement} from './space_page.js';

export function getHtml(this: CompassSettingsSpacePageElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.space_ ? html`
<section class="row-group space-page" data-space-id="${this.space_.id}">
  <h2 class="group-title">${i18n('settingsWindowLookGroup')}</h2>
  <div class="group">
    <div class="row control-row" data-row="spaceName">
      <span class="row-text">
        <span class="row-label">${i18n('settingsWindowName')}</span>
      </span>
      <input class="field space-name" type="text"
          aria-label="${i18nF('spacesPaneNameOf', this.space_.name)}"
          data-space-id="${this.space_.id}" spellcheck="false" autocomplete="off"
          ?disabled="${this.space_.viewOnly}" .value="${this.space_.name}"
          @change="${this.onNameChange_}" @keydown="${this.onNameKeydown_}">
    </div>
                <div class="row control-row space-detail-row">
              <span class="row-text"><span class="row-label">${i18n('spacesPaneIcon')}</span></span>
              <div class="space-icons" role="radiogroup" aria-label="${i18n('spacesPaneIcon')}">
                <button class="icon-choice" role="radio"
                    data-space-id="${this.space_.id}" data-symbol=""
                    title="${i18n('spacesPaneNoIcon')}"
                    aria-label="${i18n('spacesPaneNoIcon')}"
                    aria-checked="${this.isIcon_(this.space_, '')}"
                    ?selected="${this.isIcon_(this.space_, '')}"
                    ?disabled="${this.space_.viewOnly}"
                    @click="${this.onSymbolClick_}">
                  ${this.getSpaceInitial_(this.space_)}
                </button>
                ${this.quickGlyphs_.map((glyph: SpaceGlyph) => html`
                  <button class="icon-choice" role="radio"
                      data-space-id="${this.space_!.id}" data-symbol="${glyph.name}"
                      title="${this.getGlyphLabel_(glyph)}"
                      aria-label="${this.getGlyphLabel_(glyph)}"
                      aria-checked="${this.isIcon_(this.space_!, glyph.name)}"
                      ?selected="${this.isIcon_(this.space_!, glyph.name)}"
                      ?disabled="${this.space_!.viewOnly}"
                      @click="${this.onSymbolClick_}">
                    <compass-icon name="${glyph.icon}"
                        ?filled="${this.isIcon_(this.space_!, glyph.name)}">
                    </compass-icon>
                  </button>`)}
                <button class="icon-choice glyph-choice"
                    title="${this.getOtherGlyph_(this.space_) ?
                        this.getGlyphLabel_(this.getOtherGlyph_(this.space_)!) :
                        i18n('glyphPickerMore')}"
                    aria-label="${i18n('glyphPickerMore')}"
                    aria-expanded="${this.isGlyphOpen_(this.space_)}"
                    ?selected="${!!this.getOtherGlyph_(this.space_)}"
                    ?disabled="${this.space_.viewOnly}"
                    @click="${this.onGlyphButtonClick_}">
                  <compass-icon name="${this.getOtherGlyph_(this.space_)?.icon ?? 'add'}"
                      ?filled="${!!this.getOtherGlyph_(this.space_)}"></compass-icon>
                </button>
                <button class="icon-choice emoji-choice"
                    title="${i18n('spacesPaneEmoji')}"
                    aria-label="${i18n('spacesPaneEmoji')}"
                    aria-expanded="${this.isEmojiOpen_(this.space_)}"
                    ?selected="${!!this.space_.icon?.emoji}"
                    ?disabled="${this.space_.viewOnly}"
                    @click="${this.onEmojiButtonClick_}">
                  ${this.space_.icon?.emoji ?? html`
                    <compass-icon class="emoji-add" name="emoji"></compass-icon>`}
                </button>
              </div>
            </div>
            ${this.isEmojiOpen_(this.space_) ? html`
              <div class="row space-emoji-row">
                <compass-emoji-picker data-space-id="${this.space_.id}"
                    .selected="${this.space_.icon?.emoji ?? ''}"
                    .labels="${emojiPickerLabels()}"
                    @emoji-pick="${this.onEmojiPick_}"
                    @keydown="${this.onPickerKeydown_}">
                </compass-emoji-picker>
              </div>` : nothing}
            ${this.isGlyphOpen_(this.space_) ? html`
              <div class="row space-emoji-row">
                <compass-glyph-picker data-space-id="${this.space_.id}"
                    .selected="${this.space_.icon?.symbol ?? ''}"
                    @glyph-pick="${this.onGlyphPick_}"
                    @keydown="${this.onPickerKeydown_}">
                </compass-glyph-picker>
              </div>` : nothing}
                <div class="row control-row space-detail-row">
              <span class="row-text"><span class="row-label">${i18n('spacesPaneTheme')}</span></span>
              <span class="theme-chip" style="${this.getSpaceStyle_(this.space_)}">
              </span>
              <button class="pill small"
                  aria-expanded="${this.isThemeOpen_(this.space_)}"
                  ?disabled="${this.space_.viewOnly}" @click="${this.onThemeClick_}">
                ${this.isThemeOpen_(this.space_) ? i18n('done') :
                                          i18n('spacesPaneEditThemeEllipsis')}
              </button>
            </div>
            ${this.isThemeOpen_(this.space_) ? html`
              <div class="row space-theme-row">
                <compass-theme-editor .space="${this.space_}"
                    .handler="${this.getHandler_()}">
                </compass-theme-editor>
              </div>` : nothing}
  </div>
</section>
<section class="row-group space-page">
  <h2 class="group-title">${i18n('settingsWindowBehaviorGroup')}</h2>
  <div class="group">
                <div class="row control-row space-detail-row"
                ?hidden="${!this.hasProfiles_()}">
              <span class="row-text">
                <span class="row-label">${i18n('spacesPaneProfile')}</span>
                <span class="row-detail">
                  ${i18n('spacesPaneProfileDetail')}
                </span>
              </span>
              <select class="popup" aria-label="${i18nF('spacesPaneProfileOf', this.space_.name)}"
                  data-space-id="${this.space_.id}" @change="${this.onProfileChange_}">
                ${this.profiles_.map(profile => html`
                  <option value="${profile.id}"
                      ?selected="${profile.id === this.space_!.profileId}">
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
                  data-space-id="${this.space_.id}"
                  @change="${this.onArchiveDelayChange_}">
                ${this.archiveDelays_.map((delay: ArchiveDelay) => html`
                  <option value="${delay.hours}"
                      ?selected="${delay.hours === this.space_!.archiveAfterHours}">
                    ${delay.label}
                  </option>`)}
              </select>
            </div>
                <label class="row control-row space-detail-row"
                ?hidden="${!this.canChangeSync_(this.space_)}">
              <span class="row-text">
                <span class="row-label">${i18n('spacesPaneSync')}</span>
              </span>
              <input type="checkbox" class="switch" data-space-id="${this.space_.id}"
                  .checked="${this.space_.synced}" @change="${this.onSyncChange_}">
            </label>
            <div class="row control-row confirm-row"
                ?hidden="${!this.isConfirmingUnsync_(this.space_)}">
              <span class="row-text">
                <span class="row-detail">
                  ${i18nF('spacesPaneUnsyncConfirm', this.space_.name)}
                </span>
              </span>
              <button class="pill" @click="${this.onUnsyncCancelClick_}">
                ${i18n('cancel')}
              </button>
              <button class="pill danger" data-space-id="${this.space_.id}"
                  @click="${this.onUnsyncConfirmClick_}">
                ${i18n('spacesPaneStopSyncing')}
              </button>
            </div>
  </div>
</section>
<section class="row-group space-page">
  <div class="group">
    <div class="row control-row" data-row="exportSpace">
      <span class="row-text">
        <span class="row-label">${i18n('settingsWindowExportSpace')}</span>
        <span class="row-detail">
          ${i18n('settingsWindowExportSpaceDetail')}
        </span>
      </span>
      <button class="pill" data-space-id="${this.space_.id}"
          @click="${this.onExportClick_}">
        ${i18n('spacesPaneExportEllipsis')}
      </button>
    </div>
    <div class="row control-row" data-row="deleteSpace"
        ?hidden="${this.isConfirmingDelete_(this.space_)}">
      <span class="row-text">
        <span class="row-label">${i18n('settingsWindowDeleteSpace')}</span>
      </span>
      <button class="pill danger" data-space-id="${this.space_.id}"
          ?disabled="${!this.canDelete_()}" @click="${this.onDeleteClick_}">
        ${i18n('spacesPaneDeleteSpaceEllipsis')}
      </button>
    </div>
    <div class="row control-row confirm-row"
        ?hidden="${!this.isConfirmingDelete_(this.space_)}">
      <span class="row-text">
        <span class="row-detail">${this.getDeleteText_(this.space_)}</span>
      </span>
      <button class="pill" @click="${this.onDeleteCancelClick_}">
        ${i18n('cancel')}
      </button>
      <button class="pill danger" data-space-id="${this.space_.id}"
          @click="${this.onDeleteConfirmClick_}">
        ${i18n('delete')}
      </button>
    </div>
  </div>
</section>` : nothing}
<!--_html_template_end_-->`;
  // clang-format on
}
