// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassSettingsGeneralPaneElement} from './general_pane.js';
import {PREF_AUTO_HIDE_TITLE_BAR, PREF_DARK_MODE_ALL_SITES, PREF_BANGS, PREF_SITE_SEARCH, PREF_DOWNLOADS_ON_HOVER, PREF_COMMAND_BAR_CENTERING, PREF_COMMAND_BAR_COMPACT, PREF_SIDEBAR_HOVER_REVEAL, PREF_TABS_FROM_PAGE, PREF_PEEK_REMEMBER_BOUNDS, PREF_LITTLE_WINDOW_REMEMBER_BOUNDS, PREF_FAVORITES_PER_SPACE, PREF_PINNED_LINKS, PREF_CTRL_TAB_RECENT, PREF_TAB_PREVIEWS, PREF_INCOGNITO_WINDOWS, PREF_FRAME_WIDTH, PREF_NO_FRAME_IN_FULL_SCREEN, PREF_HARDWARE_ACCELERATION, PREF_MINI_PLAYERS, PREF_COMPACT_MINI_PLAYERS, PREF_MINI_PLAYERS_ON_TOP, PREF_ACTIVE_TAB, PREF_FOLDER_STYLE, PREF_NEW_TAB_OPENS_TAB, PREF_NEW_TAB_PAGE, PREF_NEW_TAB_URL, PREF_SHOW_TOOLBAR, PREF_SIDEBAR_ON_RIGHT, PREF_PIP_ON_LEAVING_WINDOW, PREF_OFFER_TRANSLATE, PREF_PROMPT_FOR_DOWNLOAD, PREF_SPELLCHECK, PREF_FONT_SIZE, PREF_TOOLBAR_ACTIONS_IN_SITE_INFO, PREF_SHOW_READER_BUTTON, PREF_COMPACT_FAVORITES, PREF_FAVORITES_PER_ROW, PREF_COMPACT_TOOLBAR, PREF_TOOLBAR_COLOR, PREF_TOOLBAR_SITE_NAME_ONLY, PREF_TOOLBAR_CENTER_ADDRESS, PREF_WEBKIT_PLAYER} from './general_pane.js';
import type {RowTemplates} from '/compass_ui/layout.js';
import {IS_MAC, WEBKIT_PLAYER_AVAILABLE} from './panes.js';

// The main view's rows, by id; the page the pane is on says which show
// (layout.ts).
export function getRows(this: CompassSettingsGeneralPaneElement): RowTemplates {
  // clang-format off
  return {
    'defaultBrowser': () => html`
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
</div>`,
    'search': () => html`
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
</div>`,
    'searchEngines': () => html`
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
</button>`,
    'bangs': () => html`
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
</label>`,
    'siteSearch': () => html`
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
</label>`,
    'pipOnLeavingWindow': () => html`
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
</label>`,
    'webkitPlayer': () => WEBKIT_PLAYER_AVAILABLE ? html`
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
</label>` : nothing,
    'downloads': () => html`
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
</div>`,
    'promptForDownload': () => html`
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
</label>`,
    'downloadsOnHover': () => html`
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
</label>`,
    'fontSize': () => html`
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
</div>`,
    'zoom': () => html`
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
</div>`,
    'darkModeSites': () => html`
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
</div>`,
    'fonts': () => html`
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
</button>`,
    'commandBarCentering': () => html`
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
</div>`,
    'commandBarCompact': () => html`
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
</label>`,
    'newTabOpensTab': () => html`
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
</label>`,
    'startPage': () => this.getBool_(PREF_NEW_TAB_OPENS_TAB) ? html`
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
      @change="${this.onStartPageChange_}">
    <option value="0" ?selected="${this.getStartPage_() === '0'}">
      ${i18n('generalPaneStartPageEmpty')}
    </option>
    <option value="1" ?selected="${this.getStartPage_() === '1'}">
      ${i18n('generalPaneStartPageImage')}
    </option>
    <option value="2" ?selected="${this.getStartPage_() === '2'}">
      ${i18n('generalPaneStartPageWebsite')}
    </option>
    ${this.newTabExtensions_.length ? html`<hr>` : nothing}
    ${this.newTabExtensions_.map(extension => html`
    <option value="${extension.id}"
        ?selected="${this.getStartPage_() === extension.id}">
      ${extension.name}
    </option>`)}
  </select>
</div>` : nothing,
    'startPageImage': () => this.getBool_(PREF_NEW_TAB_OPENS_TAB) && this.getNumber_(PREF_NEW_TAB_PAGE) === 1 ? html`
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
</div>` : nothing,
    'startPageWebsite': () => this.getBool_(PREF_NEW_TAB_OPENS_TAB) && this.getNumber_(PREF_NEW_TAB_PAGE) === 2 ? html`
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
</div>` : nothing,
    'frameWidth': () => html`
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
</div>`,
    'noFrameInFullScreen': () => html`
<label class="row control-row" data-row="noFrameInFullScreen">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="display"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneNoFrameInFullScreen')}</span>
    <span class="row-detail">
      ${i18n('generalPaneNoFrameInFullScreenDetail')}
    </span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_NO_FRAME_IN_FULL_SCREEN}"
      .checked="${this.getBool_(PREF_NO_FRAME_IN_FULL_SCREEN)}"
      ?disabled="${this.isEnforced_(PREF_NO_FRAME_IN_FULL_SCREEN)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'sidebarPosition': () => html`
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
</div>`,
    'favoritesPerRow': () => html`
<div class="row control-row" data-row="favoritesPerRow">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="sidebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneFavoritesPerRow')}</span>
    <span class="row-detail">${i18n('generalPaneFavoritesPerRowDetail')}</span>
  </span>
  <select class="popup" aria-label="${i18n('generalPaneFavoritesPerRow')}"
      data-pref="${PREF_FAVORITES_PER_ROW}"
      ?disabled="${this.isEnforced_(PREF_FAVORITES_PER_ROW)}"
      @change="${this.onNumberSelectChange_}">
    <option value="0"
        ?selected="${this.getNumber_(PREF_FAVORITES_PER_ROW) === 0}">
      ${i18n('generalPaneFavoritesPerRowAuto')}
    </option>
    ${[2, 3, 4].map(count => html`
      <option value="${count}"
          ?selected="${this.getNumber_(PREF_FAVORITES_PER_ROW) === count}">
        ${count}
      </option>`)}
  </select>
</div>`,
    'sidebarHoverReveal': () => html`
<div class="row control-row" data-row="sidebarHoverReveal">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="sidebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneSidebarHoverReveal')}</span>
    <span class="row-detail">
      ${i18n('generalPaneSidebarHoverRevealDetail')}
    </span>
  </span>
  <select class="popup" aria-label="${i18n('generalPaneSidebarHoverReveal')}"
      data-pref="${PREF_SIDEBAR_HOVER_REVEAL}"
      ?disabled="${this.isEnforced_(PREF_SIDEBAR_HOVER_REVEAL)}"
      @change="${this.onNumberSelectChange_}">
    <option value="2" ?selected="${
        this.getNumber_(PREF_SIDEBAR_HOVER_REVEAL) === 2}">
      ${i18n('generalPaneSidebarHoverRevealInstant')}
    </option>
    <option value="1" ?selected="${
        this.getNumber_(PREF_SIDEBAR_HOVER_REVEAL) === 1}">
      ${i18n('generalPaneSidebarHoverRevealFast')}
    </option>
    <option value="0" ?selected="${
        this.getNumber_(PREF_SIDEBAR_HOVER_REVEAL) === 0}">
      ${i18n('generalPaneSidebarHoverRevealDefault')}
    </option>
  </select>
</div>`,
    'tabsFromPage': () => html`
<div class="row control-row" data-row="tabsFromPage">
  <span class="tile" data-color="purple">
    <compass-settings-icon name="sidebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneTabsFromPage')}</span>
    <span class="row-detail">${i18n('generalPaneTabsFromPageDetail')}</span>
  </span>
  <select class="popup" aria-label="${i18n('generalPaneTabsFromPage')}"
      data-pref="${PREF_TABS_FROM_PAGE}"
      ?disabled="${this.isEnforced_(PREF_TABS_FROM_PAGE)}"
      @change="${this.onNumberSelectChange_}">
    <option value="0" ?selected="${
        this.getNumber_(PREF_TABS_FROM_PAGE) === 0}">
      ${i18n('generalPaneTabsFromPageTree')}
    </option>
    <option value="1" ?selected="${
        this.getNumber_(PREF_TABS_FROM_PAGE) === 1}">
      ${i18n('generalPaneTabsFromPageFlat')}
    </option>
  </select>
</div>`,
    'pinnedLinks': () => html`
<label class="row control-row" data-row="pinnedLinks">
  <span class="tile" data-color="green">
    <compass-settings-icon name="link"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPanePinnedLinks')}</span>
    <span class="row-detail">${i18n('generalPanePinnedLinksDetail')}</span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_PINNED_LINKS}"
      .checked="${this.getBool_(PREF_PINNED_LINKS)}"
      ?disabled="${this.isEnforced_(PREF_PINNED_LINKS)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'peekRememberBounds': () => html`
<label class="row control-row" data-row="peekRememberBounds">
  <span class="tile" data-color="blue">
    <compass-settings-icon name="link"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPanePeekRememberBounds')}</span>
    <span class="row-detail">
      ${i18n('generalPanePeekRememberBoundsDetail')}
    </span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_PEEK_REMEMBER_BOUNDS}"
      .checked="${this.getBool_(PREF_PEEK_REMEMBER_BOUNDS)}"
      ?disabled="${this.isEnforced_(PREF_PEEK_REMEMBER_BOUNDS)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'littleWindowRememberBounds': () => html`
<label class="row control-row" data-row="littleWindowRememberBounds">
  <span class="tile" data-color="blue">
    <compass-settings-icon name="link"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">
      ${i18n('generalPaneLittleWindowRememberBounds')}
    </span>
    <span class="row-detail">
      ${i18n('generalPaneLittleWindowRememberBoundsDetail')}
    </span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_LITTLE_WINDOW_REMEMBER_BOUNDS}"
      .checked="${this.getBool_(PREF_LITTLE_WINDOW_REMEMBER_BOUNDS)}"
      ?disabled="${this.isEnforced_(PREF_LITTLE_WINDOW_REMEMBER_BOUNDS)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'ctrlTabRecent': () => html`
<label class="row control-row" data-row="ctrlTabRecent">
  <span class="tile" data-color="blue">
    <compass-settings-icon name="keyboard"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('shortcutsPageCtrlTab')}</span>
    <span class="row-detail">${i18n('shortcutsPageCtrlTabHint')}</span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_CTRL_TAB_RECENT}"
      .checked="${this.getBool_(PREF_CTRL_TAB_RECENT)}"
      ?disabled="${this.isEnforced_(PREF_CTRL_TAB_RECENT)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'tabPreviews': () => html`
<label class="row control-row" data-row="tabPreviews">
  <span class="tile" data-color="orange">
    <compass-settings-icon name="plugins"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('pluginsPageTabPreviews')}</span>
    <span class="row-detail">${i18n('settingsWindowTabPreviewsDetail')}</span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_TAB_PREVIEWS}"
      .checked="${this.getBool_(PREF_TAB_PREVIEWS)}"
      ?disabled="${this.isEnforced_(PREF_TAB_PREVIEWS)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'incognitoWindows': () => html`
<div class="row control-row" data-row="incognitoWindows">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="eyeoff"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneIncognitoWindows')}</span>
    <span class="row-detail">
      ${i18n('generalPaneIncognitoWindowsDetail')}
    </span>
  </span>
  <select class="popup" aria-label="${i18n('generalPaneIncognitoWindows')}"
      data-pref="${PREF_INCOGNITO_WINDOWS}"
      ?disabled="${this.isEnforced_(PREF_INCOGNITO_WINDOWS)}"
      @change="${this.onNumberSelectChange_}">
    <option value="0" ?selected="${
        this.getNumber_(PREF_INCOGNITO_WINDOWS) === 0}">
      ${i18n('generalPaneIncognitoWindowsFocus')}
    </option>
    <option value="1" ?selected="${
        this.getNumber_(PREF_INCOGNITO_WINDOWS) === 1}">
      ${i18n('generalPaneIncognitoWindowsSeparate')}
    </option>
  </select>
</div>`,
    'showToolbar': () => html`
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
</label>`,
    // With the toolbar shown only: they're its look.
    'compactToolbar': () => this.getBool_(PREF_SHOW_TOOLBAR) ? html`
<label class="row control-row" data-row="compactToolbar">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="titlebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneCompactToolbar')}</span>
    <span class="row-detail">${i18n('generalPaneCompactToolbarDetail')}</span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_COMPACT_TOOLBAR}"
      .checked="${this.getBool_(PREF_COMPACT_TOOLBAR)}"
      ?disabled="${this.isEnforced_(PREF_COMPACT_TOOLBAR)}"
      @change="${this.onSwitchChange_}">
</label>` : nothing,
    'toolbarColor': () => this.getBool_(PREF_SHOW_TOOLBAR) ? html`
<div class="row control-row" data-row="toolbarColor">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="titlebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneToolbarColor')}</span>
    <span class="row-detail">${i18n('generalPaneToolbarColorDetail')}</span>
  </span>
  <select class="popup" aria-label="${i18n('generalPaneToolbarColor')}"
      data-pref="${PREF_TOOLBAR_COLOR}"
      ?disabled="${this.isEnforced_(PREF_TOOLBAR_COLOR)}"
      @change="${this.onNumberSelectChange_}">
    <option value="0" ?selected="${this.getNumber_(PREF_TOOLBAR_COLOR) === 0}">
      ${i18n('generalPaneToolbarColorSpace')}
    </option>
    <option value="1" ?selected="${this.getNumber_(PREF_TOOLBAR_COLOR) === 1}">
      ${i18n('generalPaneToolbarColorPage')}
    </option>
  </select>
</div>` : nothing,
    'toolbarSiteNameOnly': () => this.getBool_(PREF_SHOW_TOOLBAR) ? html`
<label class="row control-row" data-row="toolbarSiteNameOnly">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="titlebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneToolbarSiteNameOnly')}</span>
    <span class="row-detail">${i18n('generalPaneToolbarSiteNameOnlyDetail')}</span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_TOOLBAR_SITE_NAME_ONLY}"
      .checked="${this.getBool_(PREF_TOOLBAR_SITE_NAME_ONLY)}"
      ?disabled="${this.isEnforced_(PREF_TOOLBAR_SITE_NAME_ONLY)}"
      @change="${this.onSwitchChange_}">
</label>` : nothing,
    'toolbarCenterAddress': () => this.getBool_(PREF_SHOW_TOOLBAR) ? html`
<label class="row control-row" data-row="toolbarCenterAddress">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="titlebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneToolbarCenterAddress')}</span>
    <span class="row-detail">${i18n('generalPaneToolbarCenterAddressDetail')}</span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_TOOLBAR_CENTER_ADDRESS}"
      .checked="${this.getBool_(PREF_TOOLBAR_CENTER_ADDRESS)}"
      ?disabled="${this.isEnforced_(PREF_TOOLBAR_CENTER_ADDRESS)}"
      @change="${this.onSwitchChange_}">
</label>` : nothing,
    'toolbarActionsInSiteInfo': () => html`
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
</label>`,
    'compactFavorites': () => html`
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
</label>`,
    'favoritesPerSpace': () => html`
<label class="row control-row" data-row="favoritesPerSpace">
  <span class="tile" data-color="orange">
    <compass-settings-icon name="sidebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneFavoritesPerSpace')}</span>
    <span class="row-detail">
      ${i18n('generalPaneFavoritesPerSpaceDetail')}
    </span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_FAVORITES_PER_SPACE}"
      .checked="${this.getBool_(PREF_FAVORITES_PER_SPACE)}"
      ?disabled="${this.isEnforced_(PREF_FAVORITES_PER_SPACE)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'miniPlayers': () => html`
<label class="row control-row" data-row="miniPlayers">
  <span class="tile" data-color="orange">
    <compass-settings-icon name="sidebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneMiniPlayers')}</span>
    <span class="row-detail">
      ${i18n('generalPaneMiniPlayersDetail')}
    </span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_MINI_PLAYERS}"
      .checked="${this.getBool_(PREF_MINI_PLAYERS)}"
      ?disabled="${this.isEnforced_(PREF_MINI_PLAYERS)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'compactMiniPlayers': () => this.getBool_(PREF_MINI_PLAYERS) ? html`
<label class="row control-row" data-row="compactMiniPlayers">
  <span class="tile" data-color="orange">
    <compass-settings-icon name="sidebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneCompactMiniPlayers')}</span>
    <span class="row-detail">
      ${i18n('generalPaneCompactMiniPlayersDetail')}
    </span>
  </span>
  <input type="checkbox" class="switch"
      data-pref="${PREF_COMPACT_MINI_PLAYERS}"
      .checked="${this.getBool_(PREF_COMPACT_MINI_PLAYERS)}"
      ?disabled="${this.isEnforced_(PREF_COMPACT_MINI_PLAYERS)}"
      @change="${this.onSwitchChange_}">
</label>` : nothing,
    'miniPlayersPosition': () => this.getBool_(PREF_MINI_PLAYERS) ? html`
<div class="row control-row" data-row="miniPlayersPosition">
  <span class="tile" data-color="orange">
    <compass-settings-icon name="sidebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneMiniPlayersPosition')}</span>
    <span class="row-detail">
      ${i18n('generalPaneMiniPlayersPositionDetail')}
    </span>
  </span>
  <select class="popup" aria-label="${i18n('generalPaneMiniPlayersPosition')}"
      ?disabled="${this.isEnforced_(PREF_MINI_PLAYERS_ON_TOP)}"
      @change="${this.onMiniPlayersPositionChange_}">
    <option value="bottom"
        ?selected="${!this.getBool_(PREF_MINI_PLAYERS_ON_TOP)}">
      ${i18n('generalPaneMiniPlayersPositionBottom')}
    </option>
    <option value="top"
        ?selected="${this.getBool_(PREF_MINI_PLAYERS_ON_TOP)}">
      ${i18n('generalPaneMiniPlayersPositionTop')}
    </option>
  </select>
</div>` : nothing,
    'activeTab': () => html`
<div class="row control-row" data-row="activeTab">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="sidebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneActiveTab')}</span>
    <span class="row-detail">${i18n('generalPaneActiveTabDetail')}</span>
  </span>
  <select class="popup" aria-label="${i18n('generalPaneActiveTab')}"
      data-pref="${PREF_ACTIVE_TAB}"
      ?disabled="${this.isEnforced_(PREF_ACTIVE_TAB)}"
      @change="${this.onNumberSelectChange_}">
    <option value="0" ?selected="${this.getNumber_(PREF_ACTIVE_TAB) === 0}">
      ${i18n('generalPaneActiveTabAutomatic')}
    </option>
    <option value="1" ?selected="${this.getNumber_(PREF_ACTIVE_TAB) === 1}">
      ${i18n('generalPaneActiveTabSoft')}
    </option>
    <option value="2" ?selected="${this.getNumber_(PREF_ACTIVE_TAB) === 2}">
      ${i18n('generalPaneActiveTabSolid')}
    </option>
  </select>
</div>`,
    'folderStyle': () => html`
<div class="row control-row" data-row="folderStyle">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="folder"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('generalPaneFolderStyle')}</span>
    <span class="row-detail">${i18n('generalPaneFolderStyleDetail')}</span>
  </span>
  <select class="popup" aria-label="${i18n('generalPaneFolderStyle')}"
      data-pref="${PREF_FOLDER_STYLE}"
      ?disabled="${this.isEnforced_(PREF_FOLDER_STYLE)}"
      @change="${this.onNumberSelectChange_}">
    <option value="0" ?selected="${this.getNumber_(PREF_FOLDER_STYLE) === 0}">
      ${i18n('generalPaneFolderStylePlain')}
    </option>
    <option value="1" ?selected="${this.getNumber_(PREF_FOLDER_STYLE) === 1}">
      ${i18n('generalPaneFolderStyleGuideLine')}
    </option>
    <option value="2" ?selected="${this.getNumber_(PREF_FOLDER_STYLE) === 2}">
      ${i18n('generalPaneFolderStyleCards')}
    </option>
  </select>
</div>`,
    'showReaderButton': () => html`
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
</label>`,
    'autoHideTitleBar': () => !IS_MAC || this.getBool_(PREF_SIDEBAR_ON_RIGHT) ? html`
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
</label>` : nothing,
    'languages': () => html`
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
</button>`,
    'translate': () => html`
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
</label>`,
    'spellcheck': () => html`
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
</label>`,
    'hardwareAcceleration': () => html`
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
</div>`,
    'proxy': () => html`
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
</button>`,
  };
  // clang-format on
}
