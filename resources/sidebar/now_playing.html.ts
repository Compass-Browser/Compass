// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing, repeat} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n, i18nF} from './i18n.js';
import type {CompassNowPlayingElement} from './now_playing.js';
import type {NowPlaying} from './sidebar.mojom-webui.js';
import {speakerIcon} from './speaker_icon.js';

export function getHtml(this: CompassNowPlayingElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${repeat(this.items, (item: NowPlaying) => item.id, (item: NowPlaying) => html`
  <div class="card" role="group" aria-label="${item.title}"
      data-id="${item.id}" ?playing="${item.playing && !item.muted}">
    <div class="row">
    <button class="show-tab" title="${item.title}"
        aria-label="${i18nF('nowPlayingGoTo', item.title)}"
        @click="${this.onShowTabClick_}">
      <img alt="" src="${this.getFaviconUrl_(item)}">
    </button>
    <div class="text" title="${item.title}" @click="${this.onShowTabClick_}">
      <span class="title">${item.title}</span>
      <span class="site">${this.getSite_(item)}</span>
    </div>
    <span class="meter" aria-hidden="true">
      <i></i><i></i><i></i><i></i>
    </span>
    ${item.canPrevious ? html`
      <button class="previous" title="${i18n('nowPlayingPrevious')}"
          aria-label="${i18n('nowPlayingPrevious')}"
          @click="${this.onPreviousClick_}">
        <compass-icon class="transport" name="previous"></compass-icon>
      </button>` : nothing}
    <button class="play-pause" title="${this.getPlayPauseLabel_(item)}"
        aria-label="${this.getPlayPauseLabel_(item)}"
        ?disabled="${!item.canPlayPause}"
        @click="${this.onPlayPauseClick_}">
      <compass-icon class="transport glyph pause" name="pause"
          ?shown="${item.playing}"></compass-icon>
      <compass-icon class="transport glyph play" name="play"
          ?shown="${!item.playing}"></compass-icon>
    </button>
    ${item.canNext ? html`
      <button class="next" title="${i18n('nowPlayingNext')}"
          aria-label="${i18n('nowPlayingNext')}"
          @click="${this.onNextClick_}">
        <compass-icon class="transport" name="next"></compass-icon>
      </button>` : nothing}
    <button class="audio" ?muted="${item.muted}"
        title="${this.getMuteLabel_(item)}"
        aria-label="${this.getMuteLabel_(item)}"
        @click="${this.onMuteClick_}">
      ${speakerIcon(item.muted)}
    </button>
    </div>
    ${item.canSetVolume ? html`
      <div class="volume">
        <input type="range" min="0" max="100" step="1"
            title="${i18n('nowPlayingVolume')}"
            aria-label="${i18n('nowPlayingVolume')}"
            .value="${String(this.getVolume_(item))}"
            style="--level: ${this.getVolume_(item)}%"
            @input="${this.onVolumeInput_}"
            @change="${this.onVolumeChange_}">
      </div>` : nothing}
    <div class="corner">
      ${item.canPictureInPicture ? html`
        <button class="pip" title="${i18n('nowPlayingPictureInPicture')}"
            aria-label="${i18n('nowPlayingPictureInPicture')}"
            @click="${this.onPictureInPictureClick_}">
          <compass-icon name="to-pip"></compass-icon>
        </button>` : nothing}
      <button class="close" title="${i18n('close')}"
          aria-label="${i18n('close')}"
          @click="${this.onCloseClick_}">
        <compass-icon name="close"></compass-icon>
      </button>
    </div>
  </div>`)}
<!--_html_template_end_-->`;
  // clang-format on
}
