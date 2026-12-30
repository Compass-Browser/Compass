// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './icon.js';
import './languages.js';
import './search_engines.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {SettingsWindowBrowserProxy} from './browser_proxy.js';

// [font name, display name].
export type FontEntry = string[];
import {getHtml} from './general_pane.html.js';
import type {LayoutGroup} from '/compass_ui/layout.js';
import {applyPics} from '/compass_ui/layout.js';
import {i18n} from '../i18n.js';
import type {PrefValue} from './prefs.js';
import {prefs} from './prefs.js';
import type {DefaultBrowserState, NewTabExtension, SearchEngine, SearchEngines} from '../sidebar.mojom-webui.js';

export const PREF_PROMPT_FOR_DOWNLOAD = 'download.prompt_for_download';
export const PREF_DOWNLOAD_DIRECTORY = 'download.default_directory';
export const PREF_FONT_SIZE = 'webkit.webprefs.default_font_size';
export const PREF_DARK_MODE_ALL_SITES = 'compass.dark_mode.all_sites';
export const PREF_MINIMUM_FONT_SIZE = 'webkit.webprefs.minimum_font_size';
export const PREF_ACCEPT_LANGUAGES = 'intl.accept_languages';
export const PREF_OFFER_TRANSLATE = 'translate.enabled';
export const PREF_SPELLCHECK = 'browser.enable_spellchecking';
export const PREF_HARDWARE_ACCELERATION = 'hardware_acceleration_mode.enabled';
export const PREF_PIP_ON_LEAVING_WINDOW = 'compass.pip.on_leaving_window';
export const PREF_BANGS = 'compass.search.bangs';
export const PREF_SITE_SEARCH = 'compass.search.site_scopes';
export const PREF_DOWNLOADS_ON_HOVER = 'compass.downloads.open_on_hover';
export const PREF_WEBKIT_PLAYER = 'compass.webkit_player.enabled';
export const PREF_AUTO_HIDE_TITLE_BAR = 'compass.window.auto_hide_title_bar';
// compass::prefs::kFrameWidth, one of compass::kContentFrameInsets.
export const PREF_FRAME_WIDTH = 'compass.window.frame_width';
// compass::prefs::kNoFrameInFullScreen.
export const PREF_NO_FRAME_IN_FULL_SCREEN =
    'compass.window.no_frame_in_full_screen';
export const PREF_TOOLBAR_ACTIONS_IN_SITE_INFO =
    'compass.sidebar.toolbar_actions_in_site_info';
// compass::prefs::kShowReaderButton.
export const PREF_SHOW_READER_BUTTON = 'compass.sidebar.show_reader_button';
// compass::prefs::kCompactFavorites.
export const PREF_COMPACT_FAVORITES = 'compass.sidebar.compact_favorites';
// compass::prefs::kFavoritesPerRow: 0 as many as fit, else 2 to 4.
export const PREF_FAVORITES_PER_ROW = 'compass.sidebar.favorites_per_row';
// compass::prefs::kFavoritesPerSpace.
export const PREF_FAVORITES_PER_SPACE =
    'compass.sidebar.favorites_per_space';
// compass::prefs::kMiniPlayers.
export const PREF_MINI_PLAYERS = 'compass.sidebar.mini_players';
// compass::prefs::kCompactMiniPlayers and kMiniPlayersOnTop.
export const PREF_COMPACT_MINI_PLAYERS =
    'compass.sidebar.compact_mini_players';
export const PREF_MINI_PLAYERS_ON_TOP = 'compass.sidebar.mini_players_on_top';
// compass::prefs::kActiveTabLook: 0 automatic, 1 soft, 2 solid.
export const PREF_ACTIVE_TAB = 'compass.sidebar.active_tab';
// compass::prefs::kFolderStyle: 0 plain, 1 guide line, 2 cards.
export const PREF_FOLDER_STYLE = 'compass.sidebar.folder_style';
// compass::prefs::kCompactToolbar.
export const PREF_COMPACT_TOOLBAR = 'compass.toolbar.compact';
// compass::prefs::kToolbarColor: 0 the space's, 1 the page's.
export const PREF_TOOLBAR_COLOR = 'compass.toolbar.color';
// compass::prefs::kToolbarSiteNameOnly and kToolbarCenterAddress.
export const PREF_TOOLBAR_SITE_NAME_ONLY = 'compass.toolbar.site_name_only';
export const PREF_TOOLBAR_CENTER_ADDRESS = 'compass.toolbar.center_address';
// compass::prefs::CommandBarCentering.
export const PREF_COMMAND_BAR_CENTERING = 'compass.command_bar.centering';
export const PREF_SIDEBAR_HOVER_REVEAL = 'compass.sidebar.hover_reveal';
export const PREF_TABS_FROM_PAGE = 'compass.tabs.from_page';
export const PREF_PINNED_LINKS = 'compass.tabs.pinned_links_in_new_tab';
// compass::prefs::kPeekRememberBounds.
export const PREF_PEEK_REMEMBER_BOUNDS = 'compass.peek.remember_bounds';
// compass::prefs::kLittleWindowRememberBounds.
export const PREF_LITTLE_WINDOW_REMEMBER_BOUNDS =
    'compass.little_window.remember_bounds';
// Ctrl+Tab through recently used tabs (compass::prefs::kCtrlTabRecent) and
// plugins' previews in tab hover cards (kTabPreviewsEnabled): Tabs & Links ›
// Tabs, as the design has them.
export const PREF_CTRL_TAB_RECENT = 'compass.tabs.ctrl_tab_recent';
export const PREF_TAB_PREVIEWS = 'compass.tab_previews.enabled';
export const PREF_INCOGNITO_WINDOWS = 'compass.incognito.windows';
// compass::prefs::kShowToolbar.
export const PREF_SHOW_TOOLBAR = 'compass.toolbar.show';
// compass::prefs::kSidebarOnRight.
export const PREF_SIDEBAR_ON_RIGHT = 'compass.sidebar.on_right';
export const PREF_COMMAND_BAR_COMPACT = 'compass.command_bar.compact';
// The start page (compass::prefs::kNewTabOpensTab and the rest; NewTabPage).
export const PREF_NEW_TAB_OPENS_TAB = 'compass.new_tab.opens_tab';
export const PREF_NEW_TAB_PAGE = 'compass.new_tab.page';
export const PREF_NEW_TAB_IMAGE = 'compass.new_tab.image';
export const PREF_NEW_TAB_URL = 'compass.new_tab.url';
export const PREF_NEW_TAB_EXTENSION = 'compass.new_tab.extension';
// compass::prefs::NewTabPage::kExtension.
const NEW_TAB_PAGE_EXTENSION = 3;

export type GeneralView = 'main'|'engines'|'languages'|'fonts';

// The pane's rows as it grouped them before the window had pages: shown
// where no page says otherwise (the standalone page, tests).
const DEFAULT_LAYOUT: LayoutGroup[] = [
  {
    title: i18n('generalPaneBrowser'),
    rows: ['defaultBrowser', 'search', 'searchEngines', 'bangs', 'siteSearch'],
  },
  {title: i18n('generalPanePip'), rows: ['pipOnLeavingWindow']},
  {title: i18n('generalPaneProtectedVideo'), rows: ['webkitPlayer']},
  {
    title: i18n('generalPaneDownloads'),
    rows: ['downloads', 'promptForDownload', 'downloadsOnHover'],
  },
  {
    title: i18n('generalPaneAppearance'),
    rows: [
      'fontSize', 'zoom', 'darkModeSites', 'fonts', 'commandBarCentering',
      'commandBarCompact', 'newTabOpensTab', 'tabsFromPage', 'pinnedLinks',
      'peekRememberBounds', 'littleWindowRememberBounds', 'incognitoWindows',
      'startPage', 'startPageImage', 'startPageWebsite', 'frameWidth', 'noFrameInFullScreen',
      'sidebarPosition',
      'sidebarHoverReveal', 'showToolbar',
      'toolbarActionsInSiteInfo', 'compactFavorites', 'favoritesPerRow',
      'activeTab', 'folderStyle', 'favoritesPerSpace', 'miniPlayers', 'compactMiniPlayers',
      'miniPlayersPosition',
      'compactToolbar', 'toolbarColor',
      'toolbarSiteNameOnly', 'toolbarCenterAddress', 'showReaderButton',
      'autoHideTitleBar',
    ],
  },
  {
    title: i18n('generalPaneLanguages'),
    rows: ['languages', 'translate', 'spellcheck'],
  },
  {
    title: i18n('generalPaneSystem'),
    rows: ['hardwareAcceleration', 'proxy'],
  },
];

export interface FontPref {
  pref: string;
  label: string;
}

export const FONT_PREFS: FontPref[] = [
  {
    pref: 'webkit.webprefs.fonts.standard.Zyyy',
    label: i18n('generalPaneStandardFont')
  },
  {
    pref: 'webkit.webprefs.fonts.serif.Zyyy',
    label: i18n('generalPaneSerifFont')
  },
  {
    pref: 'webkit.webprefs.fonts.sansserif.Zyyy',
    label: i18n('generalPaneSansSerifFont')
  },
  {
    pref: 'webkit.webprefs.fonts.fixed.Zyyy',
    label: i18n('generalPaneFixedWidthFont')
  },
];

const ALL_PREFS = [
  PREF_PROMPT_FOR_DOWNLOAD,
  PREF_DOWNLOADS_ON_HOVER,
  PREF_DOWNLOAD_DIRECTORY,
  PREF_FONT_SIZE,
  PREF_DARK_MODE_ALL_SITES,
  PREF_MINIMUM_FONT_SIZE,
  PREF_ACCEPT_LANGUAGES,
  PREF_OFFER_TRANSLATE,
  PREF_SPELLCHECK,
  PREF_HARDWARE_ACCELERATION,
  PREF_PIP_ON_LEAVING_WINDOW,
  PREF_BANGS,
  PREF_SITE_SEARCH,
  PREF_AUTO_HIDE_TITLE_BAR,
  PREF_FRAME_WIDTH,
  PREF_NO_FRAME_IN_FULL_SCREEN,
  PREF_TOOLBAR_ACTIONS_IN_SITE_INFO,
  PREF_SHOW_READER_BUTTON,
  PREF_COMPACT_FAVORITES,
  PREF_FAVORITES_PER_ROW,
  PREF_FAVORITES_PER_SPACE,
  PREF_MINI_PLAYERS,
  PREF_COMPACT_MINI_PLAYERS,
  PREF_MINI_PLAYERS_ON_TOP,
  PREF_ACTIVE_TAB,
  PREF_FOLDER_STYLE,
  PREF_COMPACT_TOOLBAR,
  PREF_TOOLBAR_COLOR,
  PREF_TOOLBAR_SITE_NAME_ONLY,
  PREF_TOOLBAR_CENTER_ADDRESS,
  PREF_COMMAND_BAR_CENTERING,
  PREF_SIDEBAR_HOVER_REVEAL,
  PREF_TABS_FROM_PAGE,
  PREF_PINNED_LINKS,
  PREF_PEEK_REMEMBER_BOUNDS,
  PREF_LITTLE_WINDOW_REMEMBER_BOUNDS,
  PREF_CTRL_TAB_RECENT,
  PREF_TAB_PREVIEWS,
  PREF_INCOGNITO_WINDOWS,
  PREF_COMMAND_BAR_COMPACT,
  PREF_SHOW_TOOLBAR,
  PREF_SIDEBAR_ON_RIGHT,
  PREF_NEW_TAB_OPENS_TAB,
  PREF_NEW_TAB_PAGE,
  PREF_NEW_TAB_IMAGE,
  PREF_NEW_TAB_URL,
  PREF_NEW_TAB_EXTENSION,
  ...FONT_PREFS.map(f => f.pref),
];

export interface Choice {
  value: number;
  label: string;
}

// Upstream's font sizes (appearance_page): the default font's size.
// Dark mode for websites (compass::dark_mode::AllSites).
export const DARK_MODE_CHOICES: Choice[] = [
  {value: 0, label: i18n('generalPaneDarkModeSitesPicked')},
  {value: 1, label: i18n('generalPaneDarkModeSitesWhenDark')},
  {value: 2, label: i18n('generalPaneDarkModeSitesAlways')},
];

export const FONT_SIZES: Choice[] = [
  {value: 9, label: i18n('generalPaneFontSizeVerySmall')},
  {value: 12, label: i18n('generalPaneFontSizeSmall')},
  {value: 16, label: i18n('generalPaneFontSizeMedium')},
  {value: 20, label: i18n('generalPaneFontSizeLarge')},
  {value: 24, label: i18n('generalPaneFontSizeVeryLarge')},
];

// The page frame's widths, in DIP (compass::kContentFrameInsets).
export const FRAME_WIDTHS: Choice[] = [
  {value: 0, label: i18n('generalPaneFrameWidthNone')},
  {value: 2, label: i18n('generalPaneFrameWidthExtraThin')},
  {value: 4, label: i18n('generalPaneFrameWidthThin')},
  {value: 8, label: i18n('generalPaneFrameWidthDefault')},
  {value: 12, label: i18n('generalPaneFrameWidthThick')},
];

export const MINIMUM_FONT_SIZES: Choice[] = [
  0, 6, 8, 10, 12, 14, 16, 18, 20, 24
].map(size => ({
        value: size,
        label: size ? `${size} pt` : i18n('generalPaneMinimumFontSizeNone')
      }));

// Upstream's zoom levels (as factors).
export const ZOOM_FACTORS: number[] = [
  0.25, 0.33, 0.5, 0.67, 0.75, 0.8, 0.9, 1, 1.1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4,
  5
];

// General (docs/design/settings-window.md, phase 2): the default browser,
// the search engine, downloads, appearance and fonts, languages and the
// system, with a view of its own for managing search engines and site
// search, on the window's handler (SettingsWindowHandler, which does what
// upstream's settings handlers do) and its prefs (prefs.ts). Managing search
// engines and editing the languages list still open upstream's sections.
export class CompassSettingsGeneralPaneElement extends CrLitElement {
  static get is() {
    return 'compass-settings-general-pane';
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      defaultBrowser_: {type: Object},
      engines_: {type: Array},
      enginesManaged_: {type: Boolean},
      downloadLocation_: {type: String},
      fonts_: {type: Array},
      zoom_: {type: Number},
      prefsVersion_: {type: Number},
      hardwareAccelerationAtStart_: {type: Boolean},
      view_: {type: String},
      newTabExtensions_: {type: Array},
      newTabImageFailed_: {type: Boolean},
      newTabUrlInvalid_: {type: Boolean},
      layout: {type: Array},
    };
  }

  protected accessor defaultBrowser_: DefaultBrowserState|null = null;
  protected accessor engines_: SearchEngine[] = [];
  protected accessor enginesManaged_: boolean = false;
  protected accessor downloadLocation_: string = '';
  protected accessor fonts_: FontEntry[] = [];
  protected accessor zoom_: number = 1;
  // Bumped as prefs change, to render again.
  protected accessor prefsVersion_: number = 0;
  protected accessor hardwareAccelerationAtStart_: boolean|null = null;
  protected accessor view_: GeneralView = 'main';
  // The picture last chosen couldn't be used.
  protected accessor newTabImageFailed_: boolean = false;
  // The extensions with a new tab page, in the start page's menu.
  protected accessor newTabExtensions_: NewTabExtension[] = [];
  // What was last typed as the start page's website isn't one.
  protected accessor newTabUrlInvalid_: boolean = false;
  // The page's groups of this pane's rows (layout.ts), set by the window;
  // the pane's own grouping without one.
  accessor layout: LayoutGroup[]|null = null;
  // What the path asked to scroll to.
  private focus_ = '';

  protected readonly fontPrefs = FONT_PREFS;
  protected readonly fontSizes = FONT_SIZES;
  protected readonly darkModeChoices = DARK_MODE_CHOICES;
  protected readonly minimumFontSizes = MINIMUM_FONT_SIZES;
  protected readonly frameWidths = FRAME_WIDTHS;
  protected readonly zoomFactors = ZOOM_FACTORS;

  private handler_ = SettingsWindowBrowserProxy.getInstance().handler;
  private prefListener_ = (name: string, _pref: PrefValue) =>
      this.onPrefChanged_(name);
  // One may have been added, turned off or removed meanwhile.
  private focusListener_ = () => this.updateNewTabExtensions_();

  override createRenderRoot() {
    return this;
  }

  override connectedCallback() {
    super.connectedCallback();
    // ?view=engines (chrome://settings/searchEngines), ?view=fonts,
    // ?focus=<row>.
    const params = new URLSearchParams(window.location.search);
    this.focus_ = params.get('focus') || '';
    const view = params.get('view');
    if (view === 'engines' || view === 'languages' || view === 'fonts') {
      this.setView_(view);
    }
    prefs.addListener(this.prefListener_);
    window.addEventListener('focus', this.focusListener_);
    this.updateNewTabExtensions_();
    prefs.load(ALL_PREFS).then(() => {
      if (this.hardwareAccelerationAtStart_ === null) {
        this.hardwareAccelerationAtStart_ =
            this.getBool_(PREF_HARDWARE_ACCELERATION);
      }
      this.updateDownloadLocation_();
      this.prefsVersion_++;
    });
    const router = SettingsWindowBrowserProxy.getInstance().callbackRouter;
    this.handler_.getDefaultBrowser().then(
        ({state}: {state: DefaultBrowserState}) => this.defaultBrowser_ =
            state);
    router.defaultBrowserChanged.addListener(
        (state: DefaultBrowserState) => this.defaultBrowser_ = state);
    this.handler_.getSearchEngines().then(
        ({engines}: {engines: SearchEngines}) =>
            this.setSearchEngines_(engines));
    router.searchEnginesChanged.addListener(
        (engines: SearchEngines) => this.setSearchEngines_(engines));
    this.handler_.getFonts().then(
        ({fonts}: {fonts: string[][]}) => this.fonts_ = fonts);
    this.handler_.getDefaultZoom().then(
        ({factor}: {factor: number}) => this.zoom_ = factor);
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    prefs.removeListener(this.prefListener_);
    window.removeEventListener('focus', this.focusListener_);
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);
    applyPics(this, this.getLayout_(), '/settings_window/pics/');
    if (this.focus_ && this.view_ === 'main') {
      this.querySelector(`[data-row="${CSS.escape(this.focus_)}"]`)
          ?.scrollIntoView({block: 'start'});
      this.focus_ = '';
    }
  }

  // Template helpers.

  protected getLayout_(): LayoutGroup[] {
    return this.layout || DEFAULT_LAYOUT;
  }

  protected isView_(view: GeneralView): boolean {
    return this.view_ === view;
  }

  protected getBool_(name: string): boolean {
    return prefs.get(name)?.value === true;
  }

  protected getNumber_(name: string): number {
    const value = prefs.get(name)?.value;
    return typeof value === 'number' ? value : 0;
  }

  // The frame's width, as the browser reads it: a value that isn't one of
  // the choices is the default (compass::SanitizeContentFrameInset()).
  protected getFrameWidth_(): number {
    const width = this.getNumber_(PREF_FRAME_WIDTH);
    return FRAME_WIDTHS.some(choice => choice.value === width) ? width : 8;
  }

  protected getString_(name: string): string {
    const value = prefs.get(name)?.value;
    return typeof value === 'string' ? value : '';
  }

  protected isEnforced_(name: string): boolean {
    return !!prefs.get(name)?.enforced;
  }

  protected getDefaultBrowserText_(): string {
    const info = this.defaultBrowser_;
    if (!info) {
      return '';
    }
    if (info.disabledByPolicy) {
      return i18n('generalPaneDefaultBrowserManaged');
    }
    if (info.isDefault) {
      return i18n('generalPaneDefaultBrowserIsDefault');
    }
    if (info.unknown || !info.canBeDefault) {
      return i18n('generalPaneDefaultBrowserUnknown');
    }
    return i18n('generalPaneDefaultBrowserNotDefault');
  }

  protected canMakeDefault_(): boolean {
    const info = this.defaultBrowser_;
    return !!info && !info.isDefault && info.canBeDefault &&
        !info.disabledByPolicy && !info.unknown;
  }

  protected getDefaultEngineId_(): string {
    return this.engines_.find(e => e.isDefault)?.id || '';
  }

  protected isSearchEngineManaged_(): boolean {
    return this.enginesManaged_;
  }

  protected getZoomLabel_(factor: number): string {
    return `${Math.round(factor * 100)}%`;
  }

  // The zoom levels, with the current one if it isn't among them.
  protected getZoomFactors_(): number[] {
    const factors = [...ZOOM_FACTORS];
    if (!factors.some(f => Math.abs(f - this.zoom_) < 0.001)) {
      factors.push(this.zoom_);
      factors.sort((a, b) => a - b);
    }
    return factors;
  }

  protected isZoomSelected_(factor: number): boolean {
    return Math.abs(factor - this.zoom_) < 0.001;
  }

  // The fonts to choose from, with the pref's own if the list lacks it.
  protected getFontsFor_(pref: string): FontEntry[] {
    const current = this.getString_(pref);
    if (!current || this.fonts_.some(f => f[0] === current)) {
      return this.fonts_;
    }
    return [[current, current], ...this.fonts_];
  }

  // The languages, by name ("English (United States), Italian").
  protected getLanguagesText_(): string {
    const codes = this.getString_(PREF_ACCEPT_LANGUAGES)
                      .split(',')
                      .map(c => c.trim())
                      .filter(c => c);
    if (!codes.length) {
      return '';
    }
    let names: Intl.DisplayNames|null = null;
    try {
      names = new Intl.DisplayNames(
          [document.documentElement.lang || navigator.language],
          {type: 'language'});
    } catch {
      // Codes, then.
    }
    return codes.map(c => names?.of(c) || c).join(', ');
  }

  protected needsRelaunch_(): boolean {
    return this.hardwareAccelerationAtStart_ !== null &&
        this.getBool_(PREF_HARDWARE_ACCELERATION) !==
        this.hardwareAccelerationAtStart_;
  }

  // Events.

  protected onMakeDefaultClick_() {
    this.handler_.setAsDefaultBrowser();
  }

  protected onSearchEngineChange_(e: Event) {
    this.handler_.setDefaultSearchEngine((e.target as HTMLSelectElement).value);
  }

  protected onChangeDownloadLocationClick_() {
    this.handler_.chooseDownloadLocation();
  }

  // A switch bound to a boolean pref (data-pref).
  protected onSwitchChange_(e: Event) {
    const input = e.target as HTMLInputElement;
    prefs.set(input.dataset['pref']!, input.checked);
  }

  // The sidebar's side: a select of "left" and "right" for a bool pref.
  protected onSidebarPositionChange_(e: Event) {
    const select = e.target as HTMLSelectElement;
    prefs.set(PREF_SIDEBAR_ON_RIGHT, select.value === 'right');
  }

  protected onMiniPlayersPositionChange_(e: Event) {
    const select = e.target as HTMLSelectElement;
    prefs.set(PREF_MINI_PLAYERS_ON_TOP, select.value === 'top');
  }

  // A select bound to a number pref (data-pref).
  protected onNumberSelectChange_(e: Event) {
    const select = e.target as HTMLSelectElement;
    prefs.set(select.dataset['pref']!, Number(select.value));
  }

  // A select bound to a string pref (data-pref).
  protected onFontChange_(e: Event) {
    const select = e.target as HTMLSelectElement;
    prefs.set(select.dataset['pref']!, select.value);
  }

  // The start page.

  protected getNewTabImageText_(): string {
    if (this.newTabImageFailed_) {
      return i18n('generalPaneNewTabImageFailed');
    }
    return this.getString_(PREF_NEW_TAB_IMAGE) ?
        i18n('generalPaneNewTabImageSet') :
        i18n('generalPaneNewTabImageNone');
  }

  private async updateNewTabExtensions_() {
    this.newTabExtensions_ =
        (await this.handler_.getNewTabExtensions()).extensions;
  }

  // The chosen option of the start page's menu: a NewTabPage, or an
  // extension's ID. Empty while the extension is off or gone.
  protected getStartPage_(): string {
    const page = this.getNumber_(PREF_NEW_TAB_PAGE);
    if (page !== NEW_TAB_PAGE_EXTENSION) {
      return String(page);
    }
    const id = this.getString_(PREF_NEW_TAB_EXTENSION);
    return this.newTabExtensions_.some(e => e.id === id) ? id : '0';
  }

  protected onStartPageChange_(e: Event) {
    const value = (e.target as HTMLSelectElement).value;
    if (this.newTabExtensions_.some(e => e.id === value)) {
      prefs.set(PREF_NEW_TAB_EXTENSION, value);
      prefs.set(PREF_NEW_TAB_PAGE, NEW_TAB_PAGE_EXTENSION);
    } else {
      prefs.set(PREF_NEW_TAB_PAGE, Number(value));
    }
  }

  protected async onChooseNewTabImageClick_() {
    const {failed} = await this.handler_.chooseNewTabImage();
    this.newTabImageFailed_ = failed;
  }

  protected async onNewTabUrlChange_(e: Event) {
    const input = e.target as HTMLInputElement;
    if (!input.value.trim()) {
      this.newTabUrlInvalid_ = false;
      return;
    }
    const {url} = await this.handler_.setNewTabUrl(input.value);
    this.newTabUrlInvalid_ = !url;
    if (url) {
      input.value = url;
    }
  }

  protected onNewTabUrlKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter') {
      (e.target as HTMLInputElement).blur();
    }
  }

  protected onZoomChange_(e: Event) {
    this.zoom_ = Number((e.target as HTMLSelectElement).value);
    this.handler_.setDefaultZoom(this.zoom_);
  }

  protected onRelaunchClick_() {
    this.handler_.relaunch();
  }

  protected onProxyClick_() {
    this.handler_.showProxySettings();
  }

  // Manage search engines.

  protected onManageEnginesClick_() {
    this.setView_('engines');
  }

  protected onEnginesClose_() {
    this.setView_('main');
  }

  protected onManageLanguagesClick_() {
    this.setView_('languages');
  }

  protected onLanguagesClose_() {
    this.setView_('main');
  }

  // Fonts.

  protected onFontsClick_() {
    this.setView_('fonts');
  }

  protected onFontsBackClick_() {
    this.setView_('main');
  }

  // The Fonts row's detail: the standard, sans-serif and fixed-width fonts'
  // names ("Times · Helvetica · Courier").
  protected getFontsSummary_(): string {
    const names =
        [0, 2, 3]
            .map(index => {
              const pref = FONT_PREFS[index]!.pref;
              const value = this.getString_(pref);
              return this.fonts_.find(f => f[0] === value)?.[1] || value;
            })
            .filter(name => name);
    return names.join(' · ');
  }

  private setView_(view: GeneralView) {
    this.view_ = view;
    // The path of the page the pane is on ("design/pages").
    window.history.replaceState(
        null, '',
        window.location.pathname + (view === 'main' ? '' : `?view=${view}`));
    // The window hides the pane's header while a view is shown (app.ts).
    this.toggleAttribute('nested', view !== 'main');
    this.dispatchEvent(new CustomEvent('settings-view', {bubbles: true}));
    this.closest('#scroller')?.scrollTo(0, 0);
  }

  private onPrefChanged_(name: string) {
    if (name === PREF_DOWNLOAD_DIRECTORY) {
      this.updateDownloadLocation_();
    }
    this.prefsVersion_++;
  }

  private async updateDownloadLocation_() {
    const {location} = await this.handler_.getDownloadLocation();
    this.downloadLocation_ = location;
  }

  // The ones that can be the default, as the handler lists them.
  private setSearchEngines_(engines: SearchEngines) {
    this.engines_ = engines.engines;
    this.enginesManaged_ = engines.managed;
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-settings-general-pane': CompassSettingsGeneralPaneElement;
  }
}

customElements.define(
    CompassSettingsGeneralPaneElement.is, CompassSettingsGeneralPaneElement);
