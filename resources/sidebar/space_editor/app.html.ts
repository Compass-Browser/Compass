// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import type {ProfileOption} from '../sidebar.mojom-webui.js';
import type {SpaceGlyph} from '../space_glyphs.js';
import type {ArchiveDelay} from '../space_options.js';

import {emojiPickerLabels} from '../emoji_picker_labels.js';
import {i18n, i18nF} from '../i18n.js';

import type {CompassSpaceEditorAppElement} from './app.js';

export function getHtml(this: CompassSpaceEditorAppElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.space_ ? html`${this.view_ === 'theme' ? html`
<header>
  <button id="back" class="back" title="${i18n('back')}"
      aria-label="${i18n('back')}"
      @click="${this.onBackClick_}">
    <compass-icon name="back"></compass-icon>
  </button>
  <h1>${i18n('spaceEditorTheme')}</h1>
</header>
<main>
  <div class="card padded">
    <compass-theme-editor .space="${this.space_}" .handler="${this.proxy_.handler}">
    </compass-theme-editor>
  </div>
</main>` : html`${this.view_ === 'emoji' ? html`
<header>
  <button id="back" class="back" title="${i18n('back')}"
      aria-label="${i18n('back')}"
      @click="${this.onBackClick_}">
    <compass-icon name="back"></compass-icon>
  </button>
  <h1>${i18n('spaceEditorEmoji')}</h1>
</header>
<main>
  <div class="card padded">
    <compass-emoji-picker .selected="${this.getEmoji_()}"
        .labels="${emojiPickerLabels()}"
        @emoji-pick="${this.onEmojiPick_}">
    </compass-emoji-picker>
  </div>
</main>` : html`${this.view_ === 'glyph' ? html`
<header>
  <button id="back" class="back" title="${i18n('back')}"
      aria-label="${i18n('back')}"
      @click="${this.onBackClick_}">
    <compass-icon name="back"></compass-icon>
  </button>
  <h1>${i18n('glyphPickerTitle')}</h1>
</header>
<main>
  <div class="card padded">
    <compass-glyph-picker .selected="${this.getSymbol_()}"
        @glyph-pick="${this.onGlyphPick_}">
    </compass-glyph-picker>
  </div>
</main>` : html`
<header>
  <input id="name" aria-label="${i18n('spaceEditorName')}" spellcheck="false"
      autocomplete="off" .value="${this.space_.name}"
      ?disabled="${this.space_.viewOnly}"
      @keydown="${this.onNameKeydown_}" @change="${this.onNameChange_}">
  <button id="close" title="${i18n('close')}"
      aria-label="${i18n('close')}"
      @click="${this.onCloseClick_}">
    <compass-icon name="close"></compass-icon>
  </button>
</header>
<main>
  <div class="card">
    <button id="theme" class="row link" ?disabled="${this.space_.viewOnly}"
        @click="${this.onThemeClick_}">
      <span class="label">${i18n('spaceEditorTheme')}</span>
      <span id="themeChip" style="${this.getThemeChipStyle_()}"></span>
      <compass-icon class="chevron" name="chevron"></compass-icon>
    </button>
  </div>

  <div class="caption">${i18n('spaceEditorIcon')}</div>
  <div class="card padded">
    <div id="icons" role="radiogroup" aria-label="${i18n('spaceEditorIcon')}">
      <button class="icon-choice" role="radio" data-symbol=""
          title="${i18n('spaceEditorNoIcon')}"
          aria-label="${i18n('spaceEditorNoIcon')}"
          aria-checked="${this.isIcon_('')}" ?selected="${this.isIcon_('')}"
          ?disabled="${this.space_.viewOnly}" @click="${this.onSymbolClick_}">
        ${this.getInitial_()}
      </button>
      ${this.quickGlyphs_.map((glyph: SpaceGlyph) => html`
        <button class="icon-choice" role="radio" data-symbol="${glyph.name}"
            title="${this.getGlyphLabel_(glyph)}"
            aria-label="${this.getGlyphLabel_(glyph)}"
            aria-checked="${this.isIcon_(glyph.name)}"
            ?selected="${this.isIcon_(glyph.name)}"
            ?disabled="${this.space_!.viewOnly}" @click="${this.onSymbolClick_}">
          <compass-icon name="${glyph.icon}"
              ?filled="${this.isIcon_(glyph.name)}"></compass-icon>
        </button>`)}
      <button id="glyphButton" class="icon-choice"
          title="${this.getOtherGlyph_() ?
              this.getGlyphLabel_(this.getOtherGlyph_()!) :
              i18n('glyphPickerMore')}"
          aria-label="${i18n('glyphPickerMore')}" aria-haspopup="dialog"
          ?selected="${!!this.getOtherGlyph_()}"
          ?disabled="${this.space_.viewOnly}" @click="${this.onGlyphClick_}">
        <compass-icon name="${this.getOtherGlyph_()?.icon ?? 'add'}"
            ?filled="${!!this.getOtherGlyph_()}"></compass-icon>
      </button>
      <button id="emojiButton" class="icon-choice" title="${i18n('spaceEditorEmoji')}"
          aria-label="${i18n('spaceEditorEmoji')}" aria-haspopup="dialog"
          ?selected="${!!this.getEmoji_()}" ?disabled="${this.space_.viewOnly}"
          @click="${this.onEmojiClick_}">
        ${this.getEmoji_() || html`
          <compass-icon class="emoji-add" name="emoji"></compass-icon>`}
      </button>
    </div>
  </div>

  <div class="caption">${i18n('spaceEditorSpace')}</div>
  <div class="card">
    <label id="archiveDelay" class="row">
      <span class="label">${i18n('spaceEditorArchiveAfter')}</span>
      <select @change="${this.onArchiveDelayChange_}">
        ${this.archiveDelays_.map((delay: ArchiveDelay) => html`
          <option value="${delay.hours}"
              ?selected="${delay.hours === this.space_!.archiveAfterHours}">
            ${delay.label}
          </option>`)}
      </select>
    </label>
    ${this.hasProfiles_() ? html`
      <label id="profile" class="row">
        <span class="label">${i18n('spaceEditorProfile')}</span>
        <select @change="${this.onProfileChange_}">
          ${this.profiles_.map((profile: ProfileOption) => html`
            <option value="${profile.id}"
                ?selected="${profile.id === this.space_!.profileId}">
              ${profile.name}
            </option>`)}
          <option value="">${i18n('spaceEditorNewProfile')}</option>
        </select>
      </label>` : nothing}
    ${this.canChangeSync_() ? html`
      <div class="row">
        <span class="label">${i18n('spaceEditorSync')}</span>
        <button id="sync" class="switch" role="switch"
            aria-label="${i18n('spaceEditorSync')}"
            aria-checked="${this.space_.synced}" ?checked="${this.space_.synced}"
            @click="${this.onSyncClick_}"></button>
      </div>
      ${this.confirming_ === 'unsync' ? html`
        <div class="confirm">
          <p>${i18nF('spaceEditorUnsyncConfirm', this.space_.name)}</p>
          <div class="buttons">
            <button class="pill" @click="${this.onConfirmCancelClick_}">${i18n('cancel')}</button>
            <button id="confirmUnsync" class="pill danger-fill"
                @click="${this.onUnsyncConfirmClick_}">
              ${i18n('spaceEditorStopSyncing')}
            </button>
          </div>
        </div>` : nothing}` : nothing}
  </div>

  <div class="actions">
    ${this.canShare_() ? html`
      <button id="share" class="pill" @click="${this.onShareClick_}">
        ${this.getShareLabel_()}
      </button>` : nothing}
    <span class="spacer"></span>
    <button id="delete" class="pill danger" ?disabled="${!this.canDelete_}"
        title="${this.canDelete_ ? '' : i18n('spaceEditorLastSpace')}"
        @click="${this.onDeleteClick_}">${i18n('spaceEditorDelete')}</button>
  </div>
  ${this.confirming_ === 'delete' ? html`
    <div class="confirm">
      <p>${i18nF('spaceEditorDeleteConfirm', this.space_.name)}</p>
      <div class="buttons">
        <button class="pill" @click="${this.onConfirmCancelClick_}">${i18n('cancel')}</button>
        <button id="confirmDelete" class="pill danger-fill"
            @click="${this.onDeleteConfirmClick_}">${i18n('delete')}</button>
      </div>
    </div>` : nothing}
</main>`}`}`}` : ''}
<!--_html_template_end_-->`;
  // clang-format on
}
