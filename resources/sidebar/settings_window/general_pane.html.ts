// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassSettingsGeneralPaneElement} from './general_pane.js';
import {PREF_AUTO_HIDE_TITLE_BAR, PREF_DARK_MODE_ALL_SITES, PREF_BANGS, PREF_SITE_SEARCH, PREF_DOWNLOADS_ON_HOVER, PREF_COMMAND_BAR_CENTERING, PREF_COMMAND_BAR_COMPACT, PREF_FRAME_WIDTH, PREF_HARDWARE_ACCELERATION, PREF_NEW_TAB_OPENS_TAB, PREF_NEW_TAB_PAGE, PREF_NEW_TAB_URL, PREF_SHOW_TOOLBAR, PREF_SIDEBAR_ON_RIGHT, PREF_PIP_ON_LEAVING_WINDOW, PREF_MINIMUM_FONT_SIZE, PREF_OFFER_TRANSLATE, PREF_PROMPT_FOR_DOWNLOAD, PREF_SPELLCHECK, PREF_FONT_SIZE, PREF_TOOLBAR_ACTIONS_IN_SITE_INFO, PREF_SHOW_READER_BUTTON, PREF_COMPACT_FAVORITES, PREF_WEBKIT_PLAYER} from './general_pane.js';
import {IS_MAC, IS_WINDOWS, WEBKIT_PLAYER_AVAILABLE} from './panes.js';

export function getHtml(this: CompassSettingsGeneralPaneElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.isView_('engines') ? html`
  <compass-settings-search-engines @close="${this.onEnginesClose_}">
  </compass-settings-search-engines>` : nothing}
${this.isView_('languages') ? html`
  <compass-settings-languages @close="${this.onLanguagesClose_}">
  </compass-settings-languages>` : nothing}
${this.isView_('fonts') ? html`
<button class="back" @click="${this.onFontsBackClick_}">
  <compass-settings-icon name="back"></compass-settings-icon>
  ${i18n('generalPaneTitle')}
</button>
<h2 class="subpage-title">${i18n('generalPaneFonts')}</h2>
<section class="row-group">
  <div class="group">
    ${this.fontPrefs.map(font => html`
      <div class="row control-row" data-row="${font.pref}">
        <span class="tile" data-color="purple">
          <compass-settings-icon name="font"></compass-settings-icon>
        </span>
        <span class="row-text">
          <span class="row-label">${font.label}</span>
        </span>
        <select class="popup" aria-label="${font.label}"
            data-pref="${font.pref}"
            ?disabled="${this.isEnforced_(font.pref)}"
            @change="${this.onFontChange_}">
          ${this.getFontsFor_(font.pref).map(entry => html`
            <option value="${entry[0]}"
                ?selected="${entry[0] === this.getString_(font.pref)}">
              ${entry[1]}
            </option>`)}
        </select>
      </div>`)}
    <div class="row control-row" data-row="minimumFontSize">
      <span class="tile" data-color="purple">
        <compass-settings-icon name="textsize"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneMinimumFontSize')}</span>
      </span>
      <select class="popup" aria-label="${i18n('generalPaneMinimumFontSize')}"
          data-pref="${PREF_MINIMUM_FONT_SIZE}"
          ?disabled="${this.isEnforced_(PREF_MINIMUM_FONT_SIZE)}"
          @change="${this.onNumberSelectChange_}">
        ${this.minimumFontSizes.map(size => html`
          <option value="${size.value}" ?selected="${
              size.value === this.getNumber_(PREF_MINIMUM_FONT_SIZE)}">
            ${size.label}
          </option>`)}
      </select>
    </div>
  </div>
</section>

` : nothing}
<div ?hidden="${!this.isView_('main')}">
<section class="row-group">
  <h2 class="group-title">${i18n('generalPaneBrowser')}</h2>
  <div class="group">
    <div class="row control-row" data-row="defaultBrowser">
      <span class="tile" data-color="blue">
        <compass-settings-icon name="compass"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneDefaultBrowser')}</span>
        <span class="row-detail">${this.getDefaultBrowserText_()}</span>
      </span>
      <button class="pill accent" ?hidden="${!this.canMakeDefault_()}"
          @click="${this.onMakeDefaultClick_}">
        ${i18n('generalPaneMakeDefault')}
      </button>
    </div>
    <div class="row control-row" data-row="search">
      <span class="tile" data-color="indigo">
        <compass-settings-icon name="search"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneSearchEngine')}</span>
        <span class="row-detail">${i18n('generalPaneSearchEngineDetail')}</span>
      </span>
      <select class="popup" aria-label="${i18n('generalPaneSearchEngine')}"
          ?disabled="${this.isSearchEngineManaged_()}"
          @change="${this.onSearchEngineChange_}">
        ${this.engines_.map(engine => html`
          <option value="${engine.id}"
              ?selected="${engine.id === this.getDefaultEngineId_()}">
            ${engine.name}
          </option>`)}
      </select>
    </div>
    <button class="row" data-row="searchEngines"
        @click="${this.onManageEnginesClick_}">
      <span class="tile" data-color="gray">
        <compass-settings-icon name="search"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneManageSearchEngines')}</span>
      </span>
      <compass-settings-icon class="row-trail" name="chevron">
      </compass-settings-icon>
    </button>
    <label class="row control-row" data-row="bangs">
      <span class="tile" data-color="orange">
        <compass-settings-icon name="bolt"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneBangs')}</span>
        <span class="row-detail">${i18n('generalPaneBangsDetail')}</span>
      </span>
      <input type="checkbox" class="switch" data-pref="${PREF_BANGS}"
          .checked="${this.getBool_(PREF_BANGS)}"
          ?disabled="${this.isEnforced_(PREF_BANGS)}"
          @change="${this.onSwitchChange_}">
    </label>
    <label class="row control-row" data-row="siteSearch">
      <span class="tile" data-color="blue">
        <compass-settings-icon name="search"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneSiteSearch')}</span>
        <span class="row-detail">${i18n('generalPaneSiteSearchDetail')}</span>
      </span>
      <input type="checkbox" class="switch" data-pref="${PREF_SITE_SEARCH}"
          .checked="${this.getBool_(PREF_SITE_SEARCH)}"
          ?disabled="${this.isEnforced_(PREF_SITE_SEARCH)}"
          @change="${this.onSwitchChange_}">
    </label>
  </div>
</section>

<section class="row-group">
  <h2 class="group-title">${i18n('generalPanePip')}</h2>
  <div class="group">
    <label class="row control-row" data-row="pipOnLeavingWindow">
      <span class="tile" data-color="pink">
        <compass-settings-icon name="pip"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPanePipOnLeavingWindow')}</span>
        <span class="row-detail">
          ${i18n('generalPanePipOnLeavingWindowDetail')}
        </span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_PIP_ON_LEAVING_WINDOW}"
          .checked="${this.getBool_(PREF_PIP_ON_LEAVING_WINDOW)}"
          ?disabled="${this.isEnforced_(PREF_PIP_ON_LEAVING_WINDOW)}"
          @change="${this.onSwitchChange_}">
    </label>
  </div>
</section>

${WEBKIT_PLAYER_AVAILABLE ? html`
<section class="row-group">
  <h2 class="group-title">${i18n('generalPaneProtectedVideo')}</h2>
  <div class="group">
    <label class="row control-row" data-row="webkitPlayer">
      <span class="tile" data-color="purple">
        <compass-settings-icon name="lock"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneWebKitPlayer')}</span>
        <span class="row-detail">${i18n('generalPaneWebKitPlayerDetail')}</span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_WEBKIT_PLAYER}"
          .checked="${this.getBool_(PREF_WEBKIT_PLAYER)}"
          ?disabled="${this.isEnforced_(PREF_WEBKIT_PLAYER)}"
          @change="${this.onSwitchChange_}">
    </label>
  </div>
</section>` : nothing}

<section class="row-group">
  <h2 class="group-title">${i18n('generalPaneDownloads')}</h2>
  <div class="group">
    <div class="row control-row" data-row="downloads">
      <span class="tile" data-color="blue">
        <compass-settings-icon name="download"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneDownloadLocation')}</span>
        <span class="row-detail path">${this.downloadLocation_}</span>
      </span>
      <button class="pill" @click="${this.onChangeDownloadLocationClick_}">
        ${i18n('generalPaneChangeEllipsis')}
      </button>
    </div>
    <label class="row control-row" data-row="promptForDownload">
      <span class="tile" data-color="teal">
        <compass-settings-icon name="folder"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPanePromptForDownload')}</span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_PROMPT_FOR_DOWNLOAD}"
          .checked="${this.getBool_(PREF_PROMPT_FOR_DOWNLOAD)}"
          ?disabled="${this.isEnforced_(PREF_PROMPT_FOR_DOWNLOAD)}"
          @change="${this.onSwitchChange_}">
    </label>
    <label class="row control-row" data-row="downloadsOnHover">
      <span class="tile" data-color="teal">
        <compass-settings-icon name="download"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneDownloadsOnHover')}</span>
        <span class="row-detail">
          ${i18n('generalPaneDownloadsOnHoverDetail')}
        </span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_DOWNLOADS_ON_HOVER}"
          .checked="${this.getBool_(PREF_DOWNLOADS_ON_HOVER)}"
          ?disabled="${this.isEnforced_(PREF_DOWNLOADS_ON_HOVER)}"
          @change="${this.onSwitchChange_}">
    </label>
  </div>
</section>

<section class="row-group">
  <h2 class="group-title">${i18n('generalPaneAppearance')}</h2>
  <div class="group">
    <div class="row control-row" data-row="fontSize">
      <span class="tile" data-color="purple">
        <compass-settings-icon name="textsize"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneFontSize')}</span>
      </span>
      <select class="popup" aria-label="${i18n('generalPaneFontSize')}"
          data-pref="${PREF_FONT_SIZE}"
          ?disabled="${this.isEnforced_(PREF_FONT_SIZE)}"
          @change="${this.onNumberSelectChange_}">
        ${this.fontSizes.map(size => html`
          <option value="${size.value}"
              ?selected="${size.value === this.getNumber_(PREF_FONT_SIZE)}">
            ${size.label}
          </option>`)}
      </select>
    </div>
    <div class="row control-row" data-row="zoom">
      <span class="tile" data-color="purple">
        <compass-settings-icon name="zoom"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPanePageZoom')}</span>
        <span class="row-detail">${i18n('generalPanePageZoomDetail')}</span>
      </span>
      <select class="popup" aria-label="${i18n('generalPanePageZoom')}"
          @change="${this.onZoomChange_}">
        ${this.getZoomFactors_().map(factor => html`
          <option value="${factor}" ?selected="${this.isZoomSelected_(factor)}">
            ${this.getZoomLabel_(factor)}
          </option>`)}
      </select>
    </div>
    <div class="row control-row" data-row="darkModeSites">
      <span class="tile" data-color="indigo">
        <compass-settings-icon name="moon"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneDarkModeSites')}</span>
        <span class="row-detail">${i18n('generalPaneDarkModeSitesDetail')}</span>
      </span>
      <select class="popup" aria-label="${i18n('generalPaneDarkModeSites')}"
          data-pref="${PREF_DARK_MODE_ALL_SITES}"
          ?disabled="${this.isEnforced_(PREF_DARK_MODE_ALL_SITES)}"
          @change="${this.onNumberSelectChange_}">
        ${this.darkModeChoices.map(choice => html`
          <option value="${choice.value}" ?selected="${
              choice.value === this.getNumber_(PREF_DARK_MODE_ALL_SITES)}">
            ${choice.label}
          </option>`)}
      </select>
    </div>
    <button class="row" data-row="fonts" @click="${this.onFontsClick_}">
      <span class="tile" data-color="purple">
        <compass-settings-icon name="font"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneFonts')}</span>
        <span class="row-detail">${this.getFontsSummary_()}</span>
      </span>
      <compass-settings-icon class="row-trail" name="chevron">
      </compass-settings-icon>
    </button>
    <div class="row control-row" data-row="commandBarCentering">
      <span class="tile" data-color="blue">
        <compass-settings-icon name="search"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneCommandBarCentering')}</span>
        <span class="row-detail">
          ${i18n('generalPaneCommandBarCenteringDetail')}
        </span>
      </span>
      <select class="popup" aria-label="${i18n('generalPaneCommandBarCentering')}"
          data-pref="${PREF_COMMAND_BAR_CENTERING}"
          ?disabled="${this.isEnforced_(PREF_COMMAND_BAR_CENTERING)}"
          @change="${this.onNumberSelectChange_}">
        <option value="0" ?selected="${
            this.getNumber_(PREF_COMMAND_BAR_CENTERING) === 0}">
          ${i18n('generalPaneCommandBarCenteringPage')}
        </option>
        <option value="1" ?selected="${
            this.getNumber_(PREF_COMMAND_BAR_CENTERING) === 1}">
          ${i18n('generalPaneCommandBarCenteringWindow')}
        </option>
      </select>
    </div>
    <label class="row control-row" data-row="commandBarCompact">
      <span class="tile" data-color="blue">
        <compass-settings-icon name="search"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneCommandBarCompact')}</span>
        <span class="row-detail">
          ${i18n('generalPaneCommandBarCompactDetail')}
        </span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_COMMAND_BAR_COMPACT}"
          .checked="${this.getBool_(PREF_COMMAND_BAR_COMPACT)}"
          ?disabled="${this.isEnforced_(PREF_COMMAND_BAR_COMPACT)}"
          @change="${this.onSwitchChange_}">
    </label>
    <label class="row control-row" data-row="newTabOpensTab">
      <span class="tile" data-color="teal">
        <compass-settings-icon name="external"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneNewTabOpensTab')}</span>
        <span class="row-detail">
          ${i18n('generalPaneNewTabOpensTabDetail')}
        </span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_NEW_TAB_OPENS_TAB}"
          .checked="${this.getBool_(PREF_NEW_TAB_OPENS_TAB)}"
          ?disabled="${this.isEnforced_(PREF_NEW_TAB_OPENS_TAB)}"
          @change="${this.onSwitchChange_}">
    </label>
    ${this.getBool_(PREF_NEW_TAB_OPENS_TAB) ? html`
    <div class="row control-row" data-row="startPage">
      <span class="tile" data-color="teal">
        <compass-settings-icon name="home"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneStartPage')}</span>
        <span class="row-detail">${i18n('generalPaneStartPageDetail')}</span>
      </span>
      <select class="popup" aria-label="${i18n('generalPaneStartPage')}"
          data-pref="${PREF_NEW_TAB_PAGE}"
          ?disabled="${this.isEnforced_(PREF_NEW_TAB_PAGE)}"
          @change="${this.onNumberSelectChange_}">
        <option value="0" ?selected="${this.getNumber_(PREF_NEW_TAB_PAGE) === 0}">
          ${i18n('generalPaneStartPageEmpty')}
        </option>
        <option value="1" ?selected="${this.getNumber_(PREF_NEW_TAB_PAGE) === 1}">
          ${i18n('generalPaneStartPageImage')}
        </option>
        <option value="2" ?selected="${this.getNumber_(PREF_NEW_TAB_PAGE) === 2}">
          ${i18n('generalPaneStartPageWebsite')}
        </option>
      </select>
    </div>
    ${this.getNumber_(PREF_NEW_TAB_PAGE) === 1 ? html`
    <div class="row control-row" data-row="startPageImage">
      <span class="tile" data-color="teal">
        <compass-settings-icon name="display"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneStartPageImage')}</span>
        <span class="row-detail ${this.newTabImageFailed_ ? 'error' : ''}">
          ${this.getNewTabImageText_()}
        </span>
      </span>
      <button class="pill" @click="${this.onChooseNewTabImageClick_}">
        ${i18n('generalPaneNewTabImageChoose')}
      </button>
    </div>` : nothing}
    ${this.getNumber_(PREF_NEW_TAB_PAGE) === 2 ? html`
    <div class="row control-row" data-row="startPageWebsite">
      <span class="tile" data-color="teal">
        <compass-settings-icon name="globe"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneStartPageWebsite')}</span>
        <span class="row-detail ${this.newTabUrlInvalid_ ? 'error' : ''}">
          ${this.newTabUrlInvalid_ ? i18n('generalPaneNewTabUrlInvalid') :
                                     i18n('generalPaneNewTabUrlDetail')}
        </span>
      </span>
      <input class="field" type="url" placeholder="example.com"
          aria-label="${i18n('generalPaneStartPageWebsite')}"
          .value="${this.getString_(PREF_NEW_TAB_URL)}"
          ?disabled="${this.isEnforced_(PREF_NEW_TAB_URL)}"
          @change="${this.onNewTabUrlChange_}"
          @keydown="${this.onNewTabUrlKeydown_}">
    </div>` : nothing}` : nothing}
    <div class="row control-row" data-row="frameWidth">
      <span class="tile" data-color="slate">
        <compass-settings-icon name="display"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneFrameWidth')}</span>
        <span class="row-detail">${i18n('generalPaneFrameWidthDetail')}</span>
      </span>
      <select class="popup" aria-label="${i18n('generalPaneFrameWidth')}"
          data-pref="${PREF_FRAME_WIDTH}"
          ?disabled="${this.isEnforced_(PREF_FRAME_WIDTH)}"
          @change="${this.onNumberSelectChange_}">
        ${this.frameWidths.map(width => html`
          <option value="${width.value}"
              ?selected="${width.value === this.getFrameWidth_()}">
            ${width.label}
          </option>`)}
      </select>
    </div>
    <div class="row control-row" data-row="sidebarPosition">
      <span class="tile" data-color="slate">
        <compass-settings-icon name="sidebar"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneSidebarPosition')}</span>
        <span class="row-detail">
          ${i18n('generalPaneSidebarPositionDetail')}
        </span>
      </span>
      <select class="popup" aria-label="${i18n('generalPaneSidebarPosition')}"
          ?disabled="${this.isEnforced_(PREF_SIDEBAR_ON_RIGHT)}"
          @change="${this.onSidebarPositionChange_}">
        <option value="left"
            ?selected="${!this.getBool_(PREF_SIDEBAR_ON_RIGHT)}">
          ${i18n('generalPaneSidebarPositionLeft')}
        </option>
        <option value="right"
            ?selected="${this.getBool_(PREF_SIDEBAR_ON_RIGHT)}">
          ${i18n('generalPaneSidebarPositionRight')}
        </option>
      </select>
    </div>
    <label class="row control-row" data-row="showToolbar">
      <span class="tile" data-color="slate">
        <compass-settings-icon name="titlebar"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneShowToolbar')}</span>
        <span class="row-detail">${i18n('generalPaneShowToolbarDetail')}</span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_SHOW_TOOLBAR}"
          .checked="${this.getBool_(PREF_SHOW_TOOLBAR)}"
          ?disabled="${this.isEnforced_(PREF_SHOW_TOOLBAR)}"
          @change="${this.onSwitchChange_}">
    </label>
    <label class="row control-row" data-row="toolbarActionsInSiteInfo">
      <span class="tile" data-color="orange">
        <compass-settings-icon name="extension"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">
          ${i18n('generalPaneToolbarActionsInSiteInfo')}
        </span>
        <span class="row-detail">
          ${i18n('generalPaneToolbarActionsInSiteInfoDetail')}
        </span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_TOOLBAR_ACTIONS_IN_SITE_INFO}"
          .checked="${this.getBool_(PREF_TOOLBAR_ACTIONS_IN_SITE_INFO)}"
          ?disabled="${this.isEnforced_(PREF_TOOLBAR_ACTIONS_IN_SITE_INFO) ||
              this.getBool_(PREF_SHOW_TOOLBAR)}"
          @change="${this.onSwitchChange_}">
    </label>
    <label class="row control-row" data-row="compactFavorites">
      <span class="tile" data-color="orange">
        <compass-settings-icon name="sidebar"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneCompactFavorites')}</span>
        <span class="row-detail">
          ${i18n('generalPaneCompactFavoritesDetail')}
        </span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_COMPACT_FAVORITES}"
          .checked="${this.getBool_(PREF_COMPACT_FAVORITES)}"
          ?disabled="${this.isEnforced_(PREF_COMPACT_FAVORITES)}"
          @change="${this.onSwitchChange_}">
    </label>
    <label class="row control-row" data-row="showReaderButton">
      <span class="tile" data-color="orange">
        <compass-settings-icon name="doc"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneShowReaderButton')}</span>
        <span class="row-detail">
          ${i18n('generalPaneShowReaderButtonDetail')}
        </span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_SHOW_READER_BUTTON}"
          .checked="${this.getBool_(PREF_SHOW_READER_BUTTON)}"
          ?disabled="${this.isEnforced_(PREF_SHOW_READER_BUTTON) ||
              this.getBool_(PREF_SHOW_TOOLBAR)}"
          @change="${this.onSwitchChange_}">
    </label>
    ${IS_WINDOWS || (IS_MAC && this.getBool_(PREF_SIDEBAR_ON_RIGHT)) ? html`
    <label class="row control-row" data-row="autoHideTitleBar">
      <span class="tile" data-color="slate">
        <compass-settings-icon name="titlebar"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneAutoHideTitleBar')}</span>
        <span class="row-detail">
          ${i18n('generalPaneAutoHideTitleBarDetail')}
        </span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_AUTO_HIDE_TITLE_BAR}"
          .checked="${this.getBool_(PREF_AUTO_HIDE_TITLE_BAR)}"
          ?disabled="${this.isEnforced_(PREF_AUTO_HIDE_TITLE_BAR)}"
          @change="${this.onSwitchChange_}">
    </label>` : nothing}
  </div>
</section>

<section class="row-group">
  <h2 class="group-title">${i18n('generalPaneLanguages')}</h2>
  <div class="group">
    <button class="row" data-row="languages"
        @click="${this.onManageLanguagesClick_}">
      <span class="tile" data-color="teal">
        <compass-settings-icon name="globe"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPanePreferredLanguages')}</span>
        <span class="row-detail">${this.getLanguagesText_()}</span>
      </span>
      <compass-settings-icon class="row-trail" name="chevron">
      </compass-settings-icon>
    </button>
    <label class="row control-row" data-row="translate">
      <span class="tile" data-color="teal">
        <compass-settings-icon name="translate"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneOfferTranslate')}</span>
        <span class="row-detail">
          ${i18n('generalPaneOfferTranslateDetail')}
        </span>
      </span>
      <input type="checkbox" class="switch"
          data-pref="${PREF_OFFER_TRANSLATE}"
          .checked="${this.getBool_(PREF_OFFER_TRANSLATE)}"
          ?disabled="${this.isEnforced_(PREF_OFFER_TRANSLATE)}"
          @change="${this.onSwitchChange_}">
    </label>
    <label class="row control-row" data-row="spellcheck">
      <span class="tile" data-color="red">
        <compass-settings-icon name="spell"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneSpellcheck')}</span>
      </span>
      <input type="checkbox" class="switch" data-pref="${PREF_SPELLCHECK}"
          .checked="${this.getBool_(PREF_SPELLCHECK)}"
          ?disabled="${this.isEnforced_(PREF_SPELLCHECK)}"
          @change="${this.onSwitchChange_}">
    </label>
  </div>
</section>

<section class="row-group">
  <h2 class="group-title">${i18n('generalPaneSystem')}</h2>
  <div class="group">
    <div class="row control-row" data-row="hardwareAcceleration">
      <span class="tile" data-color="slate">
        <compass-settings-icon name="chip"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneHardwareAcceleration')}</span>
        <span class="row-detail" ?hidden="${!this.needsRelaunch_()}">
          ${i18n('generalPaneRelaunchNeeded')}
        </span>
      </span>
      <button class="pill accent" ?hidden="${!this.needsRelaunch_()}"
          @click="${this.onRelaunchClick_}">
        ${i18n('generalPaneRelaunch')}
      </button>
      <input type="checkbox" class="switch"
          aria-label="${i18n('generalPaneHardwareAcceleration')}"
          data-pref="${PREF_HARDWARE_ACCELERATION}"
          .checked="${this.getBool_(PREF_HARDWARE_ACCELERATION)}"
          ?disabled="${this.isEnforced_(PREF_HARDWARE_ACCELERATION)}"
          @change="${this.onSwitchChange_}">
    </div>
    <button class="row" data-row="proxy" @click="${this.onProxyClick_}">
      <span class="tile" data-color="gray">
        <compass-settings-icon name="network"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneProxy')}</span>
        <span class="row-detail">${i18n('generalPaneProxyDetail')}</span>
      </span>
      <compass-settings-icon class="row-trail" name="external"
          title="${i18n('generalPaneOpensSystemSettings')}">
      </compass-settings-icon>
    </button>
  </div>
</section>
</div>
<!--_html_template_end_-->`;
  // clang-format on
}

