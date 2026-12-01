// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassWhatsNewAppElement} from './app.js';

export function getHtml(this: CompassWhatsNewAppElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<header class="hero">
  <div class="aurora" aria-hidden="true">
    <span class="blob one"></span>
    <span class="blob two"></span>
    <span class="blob three"></span>
  </div>
  <div class="hero-inner">
    <div class="hero-text">
      <div class="eyebrow">
        <span class="dot"></span>
        ${this.isUpdate_ ? i18n('whatsNewNoticeTitle') :
                           i18n('whatsNewTitle')}
      </div>
      ${this.state_ === 'ready' ? html`
        <h1>${this.headline_}</h1>
        <div class="stats">
          <span class="stat">
            <b>${this.releaseCount_}</b> ${this.releaseNoun_}
          </span>
          <span class="stat">
            <b>${this.thingCount_}</b> ${this.thingNoun_}
          </span>
          <span class="stat dim">${this.formatDate_(this.newest_!.date)}</span>
        </div>` : nothing}
      ${this.state_ === 'loading' ? html`
        <h1 class="placeholder">${i18n('whatsNewTitle')}</h1>
        <p class="status" role="status">${i18n('whatsNewLoading')}</p>
      ` : nothing}
      ${this.state_ === 'failed' ? html`
        <h1>${i18n('whatsNewTitle')}</h1>
        <p class="status" role="alert">${i18n('whatsNewFailed')}</p>
        <button class="pill primary" @click="${this.onRetryClick_}">
          ${i18n('whatsNewRetry')}
        </button>
      ` : nothing}
    </div>
    <svg class="rose" viewBox="0 0 200 200" aria-hidden="true"
        style="${this.needleStyle_}">
      <circle class="disc" cx="100" cy="100" r="92"></circle>
      <circle class="ring" cx="100" cy="100" r="92"></circle>
      <circle class="ring dashed" cx="100" cy="100" r="72"></circle>
      <g class="ticks">
        <line x1="100" y1="10" x2="100" y2="26" class="north-tick"></line>
        <line x1="190" y1="100" x2="174" y2="100"></line>
        <line x1="100" y1="190" x2="100" y2="174"></line>
        <line x1="10" y1="100" x2="26" y2="100"></line>
        <line x1="163.6" y1="36.4" x2="157.2" y2="42.8" class="minor"></line>
        <line x1="163.6" y1="163.6" x2="157.2" y2="157.2" class="minor"></line>
        <line x1="36.4" y1="163.6" x2="42.8" y2="157.2" class="minor"></line>
        <line x1="36.4" y1="36.4" x2="42.8" y2="42.8" class="minor"></line>
      </g>
      <text x="100" y="45" text-anchor="middle">N</text>
      <text x="155" y="104" text-anchor="middle">E</text>
      <text x="100" y="163" text-anchor="middle">S</text>
      <text x="45" y="104" text-anchor="middle">W</text>
      <g class="needle-swing">
        <g class="needle">
          <path class="north" d="M100 34 L110 100 L90 100 Z"></path>
          <path class="south" d="M100 166 L110 100 L90 100 Z"></path>
        </g>
      </g>
      <circle class="hub" cx="100" cy="100" r="7"></circle>
    </svg>
  </div>

  ${this.state_ === 'ready' && this.showsRoute_ ? html`
    <nav class="route" aria-label="${i18n('whatsNewTitle')}">
      <ol>
        ${this.route_.map((stop, index) => html`
          <li class="stop ${stop.release ? '' : 'from'}
              ${index === this.route_.length - 1 ? 'here' : ''}"
              style="--s: ${index}">
            <button data-version="${stop.version}"
                ?disabled="${!stop.release}" @click="${this.onStopClick_}">
              <span class="pin"></span>
              <span class="stop-label">${stop.label}</span>
              <span class="stop-version">${stop.version}</span>
              <span class="stop-date">${stop.date}</span>
            </button>
          </li>`)}
      </ol>
    </nav>` : nothing}
</header>

${this.state_ === 'ready' ? html`
  <main>
    ${this.notes_!.releases.map((release, r) => html`
      ${r === 1 ? html`
        <h2 class="older-head">${i18n('whatsNewEarlier')}</h2>
      ` : nothing}
      <section class="${r === 0 ? 'newest' : 'older'}"
          data-version="${release.version}"
          aria-label="${release.version}">
        <div class="release-head">
          ${r === 0 ? html`<h2>${i18n('whatsNewThisRelease')}</h2>` : nothing}
          ${r > 0 && release.lead ? html`<h3>${release.lead}</h3>` : nothing}
          <div class="release-meta">
            <span class="version">${release.version}</span>
            ${this.channelName_(release.channel) ? html`
              <span class="badge ${release.channel}">
                ${this.channelName_(release.channel)}
              </span>` : nothing}
            ${this.formatDate_(release.date) ? html`
              <span class="dim">${this.formatDate_(release.date)}</span>
            ` : nothing}
            ${release.chromium ? html`
              <span class="dim">Chromium ${release.chromium}</span>
            ` : nothing}
          </div>
        </div>
        ${this.titled_(release).length ? html`
          <div class="grid ${r === 0 ? 'bento' : ''}">
            ${this.titled_(release).map((item, index) => html`
              <article class="${this.cardClass_(release, index)}"
                  style="${this.riseStyle_(release, index)}"
                  @pointermove="${this.onCardPointermove_}">
                <div class="art" aria-hidden="true">${this.scene_(item)}</div>
                <div class="copy">
                  <h4>
                    <span class="mark" aria-hidden="true">
                      ${this.glyph_(item)}
                    </span>
                    ${item.title}
                  </h4>
                  <p>${item.text}</p>
                </div>
              </article>`)}
          </div>` : nothing}
        ${this.untitled_(release).length ? html`
          <ul class="more">
            ${this.untitled_(release).map(item => html`<li>${item.text}</li>`)}
          </ul>` : nothing}
      </section>`)}

    <footer class="foot">
      <p>
        ${i18n('whatsNewChangelogText')}
        ${this.showsEnglishNote_ ? i18n('whatsNewEnglishOnly') : ''}
      </p>
      <a class="pill primary" href="${this.notes_!.changelogUrl}"
          target="_blank" rel="noopener">
        ${i18n('whatsNewChangelogLink')} →
      </a>
    </footer>
  </main>
` : nothing}
<!--_html_template_end_-->`;
  // clang-format on
}
