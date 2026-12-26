// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n, i18nF} from '../i18n.js';

import type {CompassSettingsWindowAppElement} from './app.js';
import {IS_MAC} from './panes.js';

export function getHtml(this: CompassSettingsWindowAppElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<header id="toolbar">
  <div id="titleRow">
    <h1 id="title">${this.getTitle_()}</h1>
    <label id="search">
      <compass-settings-icon name="search"></compass-settings-icon>
      <input id="searchInput" type="search" placeholder="${i18n('settingsWindowSearch')}"
          aria-label="${i18n('settingsWindowSearchLabel')}" spellcheck="false" autocomplete="off"
          aria-keyshortcuts="${IS_MAC ? 'Meta+F' : 'Control+F'} /"
          .value="${this.query_}" @input="${this.onSearchInput_}"
          @keydown="${this.onSearchKeydown_}">
      <kbd id="searchShortcut" aria-hidden="true">${IS_MAC ? '⌘F' : 'Ctrl+F'}</kbd>
    </label>
  </div>
  <nav id="tabs" role="tablist" aria-label="${i18n('settingsWindowTitle')}">
    ${this.sections.map(s => html`
      <button class="tab" role="tab" data-section="${s.id}"
          aria-selected="${this.isSelected_(s)}"
          tabindex="${s === this.section_ ? 0 : -1}"
          @click="${this.onTabClick_}" @keydown="${this.onTabKeydown_}">
        <compass-settings-icon name="${s.icon}" ?filled="${this.isSelected_(s)}">
        </compass-settings-icon>
        <span>${s.label}</span>
      </button>`)}
  </nav>
</header>
<main id="scroller" ?bounces="${IS_MAC}">
  <div id="body" ?data-list="${this.showsPageList_()}">
    ${this.showsPageList_() ? html`
      <nav id="pageList" aria-label="${this.section_.label}">
        ${this.getListedPages_().map(page => html`
          ${page.group ? html`
            <h3 class="page-group">${page.group}</h3>` : nothing}
          <button class="page-item" data-path="${this.getPagePath_(page)}"
              aria-current="${this.isPageSelected_(page) ? 'page' : 'false'}"
              @click="${this.onPageClick_}">
            <compass-settings-icon name="${page.icon}"></compass-settings-icon>
            <span>${page.label}</span>
          </button>`)}
        ${this.showsListActions_() ? html`
          <div class="page-actions">
            <button class="page-item" id="newSpace"
                @click="${this.onNewSpaceClick_}">
              <compass-settings-icon name="add"></compass-settings-icon>
              <span>${i18n('spacesPaneNewSpace')}</span>
            </button>
            <button class="page-item" id="newProfile"
                @click="${this.onNewProfileClick_}">
              <compass-settings-icon name="add"></compass-settings-icon>
              <span>${i18n('profileSectionNewProfile')}</span>
            </button>
          </div>` : nothing}
      </nav>` : nothing}
    <div id="content">
      ${this.isSearching_() ? html`
        <div id="results" class="group" role="list">
          ${this.results_.map((r, index) => html`
            <button class="row result" role="listitem" data-index="${index}"
                @click="${this.onResultClick_}">
              <compass-settings-icon class="row-icon" name="${r.section.icon}">
              </compass-settings-icon>
              <span class="row-text">
                <span class="row-label">${r.label}</span>
                <span class="row-detail">${r.detail}</span>
              </span>
              <compass-settings-icon class="row-trail" name="chevron">
              </compass-settings-icon>
            </button>`)}
          <p class="empty" ?hidden="${this.results_.length > 0}">
            ${i18nF('settingsWindowNoResults', this.getQuery_())}
          </p>
        </div>` : nothing}
      ${this.showsBack_() ? html`
        <button class="back" id="pageBack" @click="${this.onBackClick_}">
          <compass-settings-icon name="back"></compass-settings-icon>
          ${this.getBackLabel_()}
        </button>` : nothing}
      ${this.showsPageHeader_() ? html`
        <header class="page-header">
          ${this.page_.banner?.icon ? html`
            <div class="page-banner" style="${this.getBannerStyle_()}">
              <compass-settings-icon name="${this.page_.banner.icon}" filled>
              </compass-settings-icon>
              <h2 class="page-title">${this.page_.label}</h2>
            </div>` : html`
            ${this.page_.banner ? html`
              <div class="page-banner art" style="${this.getBannerStyle_()}">
              </div>` : nothing}
            <h2 class="page-title">${this.page_.label}</h2>`}
          ${this.page_.blurb ? html`
            <p class="page-blurb">${this.page_.blurb}</p>` : nothing}
        </header>` : nothing}
      <div id="sections" data-single ?hidden="${this.isSearching_()}"
          ?data-columns="${!!this.page_.columns}"></div>
      ${!this.isSearching_() && this.getPageRows_().length ? html`
        <section class="row-group" id="pageRows">
          <h2 class="group-title">${this.getPageRowsTitle_()}</h2>
          <div class="group">
            ${this.getPageRows_().map(row => html`
              <button class="row" data-page="${row.page}" data-row="${row.page}"
                  @click="${this.onPageRowClick_}">
                <span class="tile" data-color="${row.color}">
                  <compass-settings-icon name="${row.icon}">
                  </compass-settings-icon>
                </span>
                <span class="row-text">
                  <span class="row-label">${this.getRowPage_(row)?.label}</span>
                  <span class="row-detail"
                      ?hidden="${!this.getPageRowDetail_(row)}">
                    ${this.getPageRowDetail_(row)}
                  </span>
                </span>
                <compass-settings-icon class="row-trail" name="chevron">
                </compass-settings-icon>
              </button>`)}
          </div>
        </section>` : nothing}
      ${!this.isSearching_() && this.getUrlRows_().length ? html`
        <section class="row-group" id="urlRows">
          <div class="group">
            ${this.getUrlRows_().map(row => html`
              <button class="row" data-row="${row.id}"
                  @click="${this.onUrlRowClick_}">
                <span class="tile" data-color="${row.color}">
                  <compass-settings-icon name="${row.icon}">
                  </compass-settings-icon>
                </span>
                <span class="row-text">
                  <span class="row-label">${row.label}</span>
                  <span class="row-detail">${row.detail}</span>
                </span>
                <compass-settings-icon class="row-trail" name="external"
                    title="${i18n('settingsWindowOpensInTab')}">
                </compass-settings-icon>
              </button>`)}
          </div>
        </section>` : nothing}
    </div>
  </div>
</main>
<!--_html_template_end_-->`;
  // clang-format on
}
