// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The settings window's sections, in the toolbar's order, and their pages,
// listed on the left (docs/design/settings-window.md, "Sections and pages").
// A page shows one or more of the window's elements: Compass's sections
// (settings/*_page.ts) and the panes rebuilt from upstream's, each with the
// groups of its rows that page shows (layout.ts).

import {loadTimeData} from '//resources/js/load_time_data.js';

import {i18n, i18nF} from '../i18n.js';
import type {ProfileDetails, Space} from '../sidebar.mojom-webui.js';
import {findSpaceGlyph} from '../space_icons.js';

import type {LayoutGroup} from '/compass_ui/layout.js';

// Rows only Windows has: the title bar's auto-hiding (macOS has its traffic
// lights in the sidebar).
export const IS_MAC = navigator.userAgent.includes('Mac OS X');
// macOS with FairPlay through the WebKit player on
// (docs/design/webkit-player.md): CompassSettingsUI says so.
export const WEBKIT_PLAYER_AVAILABLE =
    loadTimeData.valueExists('webkitPlayerAvailable') &&
    loadTimeData.getBoolean('webkitPlayerAvailable');

// The colors of the row tiles (Compass UI's list.css, .tile).
export type TileColor = 'blue'|'indigo'|'purple'|'pink'|'red'|'orange'|'yellow'|
    'green'|'teal'|'gray'|'slate';

// One of the elements a page shows.
export interface PagePart {
  tag: string;
  // Its rows' groups, for the panes that take a layout (layout.ts); others
  // are shown whole.
  layout?: LayoutGroup[];
  // One of its own views the page opens it at (`?view=`), for Compass's
  // older sections (settings/page_base.ts).
  view?: string;
  // Properties the window sets on the element as it shows the page (one
  // element serves every page it's on): Shortcuts' `category`.
  props?: Record<string, unknown>;
}

export interface SettingsPage {
  // Its path's second part: "design/sidebar".
  id: string;
  label: string;
  icon: string;
  // The caption over it and the pages after it in the section's list, up
  // to the next page with one (Profiles: "Spaces in Work").
  group?: string;
  // Under its title.
  blurb?: string;
  parts: PagePart[];
  // Words search finds the page by, besides its rows'.
  keywords?: string;
  // Not in the list on the left: reached from a row ("you/sync").
  hidden?: boolean;
  // The page draws its own header (About).
  noHeader?: boolean;
  // Its first part in a column of its own, on the left, next to the others
  // (You's card).
  columns?: boolean;
  // Elements kept in the page, hidden, for the statuses they report
  // (`subpage-detail`), which parts with a `subpageDetails` property get.
  mounts?: string[];
  // A banner in place of its title: the design's art (pics/banner_<name>
  // .svg) with the page's icon and name over it (Chat, Agents).
  // Without an icon the banner is only art, above the usual title (Links).
  banner?: {pic: string, icon?: string};
  // Rows after its elements that open other pages of the section (with the
  // status their element reports, `subpage-detail`).
  pageRows?: {title: string, rows: PageRow[]};
  // Rows that open a browser page in a tab.
  urlRows?: UrlRow[];
}

export interface PageRow {
  page: string;
  icon: string;
  color: TileColor;
}

export interface UrlRow {
  id: string;
  label: string;
  detail: string;
  url: string;
  icon: string;
  color: TileColor;
}

export interface SettingsSection {
  id: string;
  label: string;
  icon: string;
  pages: SettingsPage[];
}

const GENERAL = 'compass-settings-general-pane';
const PRIVACY = 'compass-settings-privacy-pane';
const PASSWORDS = 'compass-settings-passwords-pane';
const ADVANCED = 'compass-settings-advanced-pane';
const ABOUT = 'compass-settings-about-pane';
const CLAUDE = 'compass-claude-page';
const SHORTCUTS = 'compass-shortcuts-page';

export const SECTIONS: SettingsSection[] = [
  {
    id: 'you',
    label: i18n('settingsWindowSectionYou'),
    icon: 'you',
    pages: [
      {
        id: 'you',
        label: i18n('settingsWindowSectionYou'),
        icon: 'you',
        // The card on the left, the rows on the right.
        columns: true,
        parts: [
          {tag: 'compass-settings-you-card'},
          {tag: GENERAL, layout: [{rows: ['defaultBrowser']}]},
          {tag: 'compass-settings-you-rows'},
        ],
        // For the statuses Sync and Import show.
        mounts: ['compass-sync-page', 'compass-arc-import-page'],
      },
      {
        id: 'sync',
        label: i18n('settingsWindowSync'),
        icon: 'sync',
        parts: [{tag: 'compass-sync-page'}],
        keywords: 'sync devices account sign in pair',
        hidden: true,
      },
      {
        id: 'import',
        label: i18n('settingsWindowImport'),
        icon: 'import',
        parts: [{tag: 'compass-arc-import-page'}],
        keywords: 'import arc chrome safari firefox bookmarks history',
        hidden: true,
      },
    ],
  },
  {
    id: 'profiles',
    label: i18n('settingsWindowPaneProfiles'),
    icon: 'profiles',
    pages: [
      // The list is a page per profile and per space (profilePages(), which
      // app.ts puts first). These list them all, for search and old paths.
      {
        id: 'profiles',
        label: i18n('settingsWindowPaneProfiles'),
        icon: 'profiles',
        blurb: i18n('settingsWindowPaneProfilesBlurb'),
        parts: [{tag: 'compass-settings-profile-section'}],
        hidden: true,
      },
      {
        id: 'spaces',
        label: i18n('settingsWindowPaneSpaces'),
        icon: 'spaces',
        blurb: i18n('settingsWindowPaneSpacesBlurb'),
        parts: [{tag: 'compass-settings-spaces-pane'}],
        hidden: true,
        keywords: 'space spaces workspace switcher icon emoji color theme ' +
            'gradient profile archive sync rename reorder delete',
      },
    ],
  },
  {
    id: 'design',
    label: i18n('settingsWindowSectionDesign'),
    icon: 'design',
    pages: [
      {
        id: 'sidebar',
        label: i18n('settingsWindowPageSidebar'),
        icon: 'sidebar',
        blurb: i18n('settingsWindowPageSidebarBlurb'),
        parts: [{
          tag: GENERAL,
          layout: [{
            rows: [
              {id: 'sidebarPosition', pic: 'sidebar_position'},
              {id: 'sidebarHoverReveal', pic: 'sidebar_hover'},
              {id: 'activeTab', pic: 'active_tab'},
              {id: 'folderStyle', pic: 'folder_style'},
              {id: 'compactFavorites', pic: 'compact_favorites'},
              {id: 'favoritesPerRow', pic: 'favorites_per_row'},
              {id: 'favoritesPerSpace', pic: 'favorites_per_space'},
              {id: 'miniPlayers', pic: 'mini_players'},
              {id: 'compactMiniPlayers', pic: 'compact_mini_players'},
              {id: 'miniPlayersPosition', pic: 'mini_players_position'},
              {id: 'autoHideTitleBar', pic: 'title_bar'},
            ],
          }],
        }],
      },
      {
        id: 'addressBar',
        label: i18n('settingsWindowPageAddressBar'),
        icon: 'titlebar',
        blurb: i18n('settingsWindowPageAddressBarBlurb'),
        parts: [{
          tag: GENERAL,
          layout: [{
            rows: [
              {id: 'showToolbar', pic: 'toolbar'},
              {id: 'compactToolbar', pic: 'compact_toolbar'},
              {id: 'toolbarColor', pic: 'toolbar_color'},
              {id: 'toolbarSiteNameOnly', pic: 'site_name_only'},
              {id: 'toolbarCenterAddress', pic: 'center_address'},
              {id: 'toolbarActionsInSiteInfo', pic: 'site_info'},
              {id: 'showReaderButton', pic: 'reader_button'},
            ],
          }],
        }],
      },
      {
        id: 'commandBar',
        label: i18n('settingsWindowPageCommandBar'),
        icon: 'search',
        blurb: i18n('settingsWindowPageCommandBarBlurb'),
        parts: [{
          tag: GENERAL,
          layout: [{
            rows: [
              {id: 'commandBarCentering', pic: 'command_bar_center'},
              {id: 'commandBarCompact', pic: 'compact_command_bar'},
            ],
          }],
        }],
      },
      {
        id: 'pages',
        label: i18n('settingsWindowPagePages'),
        icon: 'display',
        blurb: i18n('settingsWindowPagePagesBlurb'),
        parts: [{
          tag: GENERAL,
          layout: [
            {
              title: i18n('settingsWindowGroupFrameAndTheme'),
              rows: [
                {id: 'frameWidth', pic: 'page_frame'},
                {id: 'noFrameInFullScreen', pic: 'no_page_frame'},
                {id: 'darkModeSites', pic: 'dark_sites'},
              ],
            },
            {
              title: i18n('settingsWindowGroupText'),
              rows: [
                {id: 'fontSize', pic: 'font_size'},
                {id: 'zoom', pic: 'page_zoom'},
                {id: 'fonts', pic: 'fonts'},
              ],
            },
          ],
        }],
      },
      ...(IS_MAC ? [{
        id: 'app-icon',
        label: i18n('settingsWindowAppIcon'),
        blurb: i18n('settingsWindowAppIconBlurb'),
        icon: 'design',
        keywords: 'dock finder launchpad',
        parts: [{tag: 'compass-app-icon-pane'}],
      }] : []),
    ],
  },
  {
    id: 'tabs',
    label: i18n('settingsWindowSectionTabsLinks'),
    icon: 'links',
    pages: [
      {
        id: 'tabs',
        label: i18n('settingsWindowPageTabs'),
        icon: 'sidebar',
        blurb: i18n('settingsWindowPageTabsBlurb'),
        parts: [{
          tag: GENERAL,
          layout: [
            {
              rows: [
                {id: 'newTabOpensTab', pic: 'new_tab'},
                {id: 'tabsFromPage', pic: 'tab_tree'},
                {id: 'pinnedLinks', pic: 'pinned_links'},
                {id: 'ctrlTabRecent', pic: 'recent_tabs'},
                {id: 'tabPreviews', pic: 'hover_card'},
                {id: 'incognitoWindows', pic: 'incognito_windows'},
                {id: 'startPage', pic: 'start_page'},
                {id: 'startPageImage', pic: 'start_page_image'},
                {id: 'startPageWebsite', pic: 'start_page_website'},
              ],
            },
            {
              title: i18n('settingsWindowGroupPeek'),
              rows: [{id: 'peekRememberBounds', pic: 'peek_bounds'}],
            },
          ],
        }],
      },
      {
        id: 'links',
        label: i18n('settingsWindowPaneLinks'),
        icon: 'link',
        blurb: i18n('settingsWindowPaneLinksBlurb'),
        banner: {pic: 'links'},
        parts: [
          {
            tag: GENERAL,
            layout: [{
              rows: [{
                id: 'littleWindowRememberBounds',
                pic: 'little_window_bounds',
              }],
            }],
          },
          {tag: 'compass-links-page'},
        ],
        keywords: 'air traffic control route domain other apps little window',
      },
      {
        id: 'search',
        label: i18n('settingsWindowPageSearch'),
        icon: 'search',
        blurb: i18n('settingsWindowPageSearchBlurb'),
        parts: [{
          tag: GENERAL,
          layout: [
            {rows: ['search', 'searchEngines']},
            {
              title: i18n('settingsWindowGroupSearchOneSite'),
              rows: [
                {id: 'bangs', pic: 'bangs'},
                {id: 'siteSearch', pic: 'site_search'},
              ],
            },
          ],
        }],
      },
      {
        id: 'video',
        label: i18n('settingsWindowPageVideo'),
        icon: 'pip',
        blurb: i18n('settingsWindowPageVideoBlurb'),
        parts: [{
          tag: GENERAL,
          layout: [{
            rows: [
              {id: 'pipOnLeavingWindow', pic: 'picture_in_picture'},
              {id: 'webkitPlayer', pic: 'protected_video'},
            ],
          }],
        }],
      },
    ],
  },
  {
    id: 'ai',
    label: i18n('settingsWindowPaneAi'),
    icon: 'ai',
    pages: [
      {
        id: 'chat',
        label: i18n('settingsWindowPageChat'),
        icon: 'chat',
        blurb: i18n('settingsWindowPaneAiBlurb'),
        banner: {pic: 'ai', icon: 'ai'},
        parts: [{tag: CLAUDE, view: 'main'}],
        keywords: 'claude model api key assistant chat',
      },
      {
        id: 'connection',
        label: i18n('settingsWindowSearchConnection'),
        icon: 'plug',
        parts: [{tag: CLAUDE, view: 'connection'}],
        keywords: 'claude provider anthropic openai gemini chatgpt server ' +
            'gateway endpoint base url test api key model claude code',
        hidden: true,
      },
      {
        id: 'sidebar',
        label: i18n('settingsWindowPageInTheSidebar'),
        icon: 'tidy',
        parts: [{tag: CLAUDE, view: 'sidebar'}],
        keywords: 'tidy today name link folders shorter tab titles ' +
            'command bar ask apple intelligence',
      },
      {
        id: 'files',
        label: i18n('claudePageFilesAndMemory'),
        icon: 'folder',
        blurb: i18n('claudePageFilesAndMemoryLead'),
        parts: [{tag: CLAUDE, view: 'files'}],
        keywords: 'claude folder save memory remember facts',
      },
      {
        id: 'aiSpaces',
        label: i18n('claudePageSpaces'),
        icon: 'spaces',
        blurb: i18n('claudePageSpacesHint'),
        parts: [{tag: CLAUDE, view: 'spaces'}],
        keywords: 'claude per space turn off private permissions',
      },
      {
        id: 'agents',
        label: i18n('claudePageAgents'),
        icon: 'plug',
        blurb: i18n('claudePageAgentsLead'),
        banner: {pic: 'agents', icon: 'plug'},
        parts: [{tag: CLAUDE, view: 'agents'}],
        keywords: 'mcp clients claude code claude desktop cursor agents ' +
            'connect apps',
      },
    ],
  },
  {
    id: 'shortcuts',
    label: i18n('settingsWindowPaneShortcuts'),
    icon: 'shortcuts',
    // One page a group (the shortcuts' `category`), as the design has it.
    pages: [
      {
        id: 'compass',
        label: i18n('settingsWindowShortcutsCompass'),
        icon: 'compass',
        blurb: i18n('shortcutsPageLead'),
        parts: [{tag: SHORTCUTS, props: {category: 'compass'}}],
        keywords: 'keyboard keys hotkeys ctrl command',
      },
      {
        id: 'tabs',
        label: i18n('settingsWindowPageTabs'),
        icon: 'sidebar',
        blurb: i18n('settingsWindowShortcutsTabsBlurb'),
        parts: [{tag: SHORTCUTS, props: {category: 'tabs'}}],
        keywords: 'keyboard keys hotkeys tab tabs reopen closed next previous mute pin',
      },
      {
        id: 'pages',
        label: i18n('settingsWindowPagePages'),
        icon: 'doc',
        blurb: i18n('settingsWindowShortcutsPagesBlurb'),
        parts: [{tag: SHORTCUTS, props: {category: 'pages'}}],
        keywords: 'keyboard keys hotkeys reload back forward find zoom print save',
      },
      {
        id: 'windows',
        label: i18n('settingsWindowShortcutsWindows'),
        icon: 'titlebar',
        blurb: i18n('settingsWindowShortcutsWindowsBlurb'),
        parts: [{tag: SHORTCUTS, props: {category: 'windows'}}],
        keywords: 'keyboard keys hotkeys new window incognito full screen',
      },
      {
        id: 'browser',
        label: i18n('settingsWindowShortcutsBrowser'),
        icon: 'compass',
        blurb: i18n('settingsWindowShortcutsBrowserBlurb'),
        parts: [{tag: SHORTCUTS, props: {category: 'browser'}}],
        keywords: 'keyboard keys hotkeys history downloads extensions settings clear browsing data',
      },
      {
        id: 'developer',
        label: i18n('settingsWindowShortcutsDeveloper'),
        icon: 'code',
        blurb: i18n('settingsWindowShortcutsDeveloperBlurb'),
        parts: [{tag: SHORTCUTS, props: {category: 'developer'}}],
        keywords: 'keyboard keys hotkeys devtools developer tools console inspect view source',
      },
      {
        id: 'spaces',
        label: i18n('settingsWindowPaneSpaces'),
        icon: 'spaces',
        blurb: i18n('settingsWindowShortcutsSpacesBlurb'),
        parts: [{tag: SHORTCUTS, props: {category: 'spaces'}}],
        keywords: 'keyboard keys hotkeys switch space',
      },
    ],
  },
  {
    id: 'extensions',
    label: i18n('settingsWindowSectionExtensions'),
    icon: 'extensions',
    pages: [
      {
        id: 'extensions',
        label: i18n('settingsWindowSectionExtensions'),
        icon: 'extension',
        blurb: i18n('settingsWindowPageExtensionsBlurb'),
        parts: [],
        urlRows: [{
          id: 'manageExtensions',
          label: i18n('settingsWindowManageExtensions'),
          detail: i18n('settingsWindowManageExtensionsDetail'),
          url: 'chrome://extensions',
          icon: 'extension',
          color: 'orange',
        }],
        keywords: 'web store add-ons addons',
      },
      {
        id: 'plugins',
        label: i18n('settingsWindowPanePlugins'),
        icon: 'plugins',
        blurb: i18n('settingsWindowPanePluginsBlurb'),
        parts: [{tag: 'compass-plugins-page', props: {previewsSwitch: false}}],
        keywords: 'live folders tab previews badges extensions',
      },
      {
        id: 'boosts',
        label: i18n('settingsWindowPaneBoosts'),
        icon: 'boosts',
        blurb: i18n('settingsWindowPaneBoostsBlurb'),
        parts: [{tag: 'compass-boosts-page'}],
        keywords: 'css javascript custom style site',
      },
    ],
  },
  {
    id: 'privacy',
    label: i18n('settingsWindowPanePrivacy'),
    icon: 'privacy',
    pages: [
      {
        id: 'overview',
        label: i18n('settingsWindowPageOverview'),
        icon: 'privacy',
        blurb: i18n('settingsWindowPagePrivacyOverviewBlurb'),
        parts: [{
          tag: PRIVACY,
          layout: [
            {embed: '@safety'},
            {
              title: i18n('settingsWindowAtAGlance'),
              rows: [
                'glanceBrowsingData',
                'glanceTracking',
                'glanceAdBlocker',
                'glanceSecurity',
                'glanceSiteSettings',
              ],
            },
          ],
        }],
      },
      {
        id: 'browsingData',
        label: i18n('privacyPaneBrowsingData'),
        icon: 'history',
        blurb: i18n('settingsWindowPageBrowsingDataBlurb'),
        parts: [{
          tag: PRIVACY,
          layout: [{rows: ['keepHistory']}, {embed: '@clear'}],
        }],
      },
      {
        id: 'tracking',
        label: i18n('settingsWindowPageTracking'),
        icon: 'eyeoff',
        blurb: i18n('settingsWindowPageTrackingBlurb'),
        parts: [{
          tag: PRIVACY,
          layout: [{rows: ['cookies', 'doNotTrack', 'cleanLinks']}],
        }],
      },
      {
        id: 'adBlocker',
        label: i18n('privacyPaneAdBlocker'),
        icon: 'filter',
        blurb: i18n('settingsWindowPageAdBlockerBlurb'),
        parts: [{
          tag: PRIVACY,
          layout: [
            {rows: ['adblockEnabled', 'blockingLevel']},
            {embed: '@adblock'},
          ],
        }],
      },
      {
        id: 'improve',
        label: i18n('settingsWindowPageImprove'),
        icon: 'chart',
        blurb: i18n('settingsWindowPageImproveBlurb'),
        parts: [{
          tag: PRIVACY,
          layout: [
            {rows: ['analyticsEnabled', 'analyticsWhatsSent']},
            {rows: ['sendFeedback']},
          ],
        }],
      },
      {
        id: 'security',
        label: i18n('privacyPaneSecurity'),
        icon: 'lock',
        blurb: i18n('settingsWindowPageSecurityBlurb'),
        parts: [{
          tag: PRIVACY,
          layout: [{
            rows: ['safeBrowsing', 'httpsOnly', 'secureDns', 'certificates'],
          }],
        }],
      },
      {
        id: 'siteSettings',
        label: i18n('privacyPaneSiteSettings'),
        icon: 'globe',
        blurb: i18n('settingsWindowPageSiteSettingsBlurb'),
        parts: [{
          tag: PRIVACY,
          layout: [{rows: ['sites']}, {embed: '@permissions'}],
        }],
      },
    ],
  },
  {
    id: 'passwords',
    label: i18n('settingsWindowPanePasswords'),
    icon: 'passwords',
    pages: [
      {
        id: 'passwords',
        label: i18n('settingsWindowPanePasswords'),
        icon: 'passwords',
        blurb: i18n('settingsWindowPanePasswordsBlurb'),
        parts: [{
          tag: PASSWORDS,
          layout: [
            {rows: ['offerToSave', 'autoSignIn']},
            {
              title: i18n('settingsWindowGroupSaved'),
              rows: ['savedPasswords', 'passwordManager'],
            },
          ],
        }],
      },
      {
        id: 'cards',
        label: i18n('passwordsPaneCards'),
        icon: 'card',
        blurb: i18n('settingsWindowPageCardsBlurb'),
        parts: [{
          tag: PASSWORDS,
          layout: [{rows: ['saveCards']}, {embed: '@cards'}],
        }],
      },
      {
        id: 'addresses',
        label: i18n('passwordsPaneAddresses'),
        icon: 'home',
        blurb: i18n('settingsWindowPageAddressesBlurb'),
        parts: [{
          tag: PASSWORDS,
          layout: [{rows: ['saveAddresses']}, {embed: '@addresses'}],
        }],
      },
    ],
  },
  {
    id: 'system',
    label: i18n('settingsWindowSectionSystem'),
    icon: 'general',
    pages: [
      {
        id: 'about',
        label: i18n('settingsWindowPaneAbout'),
        icon: 'about',
        // Compass's icon and version are its header.
        noHeader: true,
        parts: [
          {tag: ABOUT},
          {tag: ADVANCED, layout: [{rows: ['reset']}]},
        ],
      },
      {
        id: 'downloads',
        label: i18n('generalPaneDownloads'),
        icon: 'download',
        blurb: i18n('settingsWindowPageDownloadsBlurb'),
        parts: [{
          tag: GENERAL,
          layout: [
            {rows: ['downloads', 'promptForDownload', 'downloadsOnHover']},
          ],
        }],
      },
      {
        id: 'languages',
        label: i18n('generalPaneLanguages'),
        icon: 'translate',
        blurb: i18n('settingsWindowPageLanguagesBlurb'),
        parts: [{
          tag: GENERAL,
          layout: [{rows: ['languages', 'translate', 'spellcheck']}],
        }],
      },
      {
        id: 'performance',
        label: i18n('advancedPanePerformance'),
        icon: 'pulse',
        blurb: i18n('settingsWindowPagePerformanceBlurb'),
        parts: [
          {
            tag: ADVANCED,
            layout: [{rows: ['memorySaver', 'keepPinnedActive', 'energySaver']}],
          },
          {
            tag: GENERAL,
            layout: [{rows: ['hardwareAcceleration', 'proxy']}],
          },
        ],
      },
      {
        id: 'accessibility',
        label: i18n('advancedPaneAccessibility'),
        icon: 'cursor',
        blurb: i18n('settingsWindowPageAccessibilityBlurb'),
        parts: [{
          tag: ADVANCED,
          layout: [{rows: ['liveCaption', 'focusHighlight', 'caretBrowsing']}],
        }],
      },
      {
        id: 'developers',
        label: i18n('settingsWindowDevelopers'),
        icon: 'code',
        blurb: i18n('settingsWindowPageDevelopersBlurb'),
        parts: [{tag: 'compass-dev-mode-page'}],
        keywords: 'development developer localhost devtools cache',
      },
    ],
  },
];

// A row search can take you to, by its `data-row` id. Its page is the one
// whose layout has it, else the one showing its element (`tag`), at
// `view` if it's in one of the element's views.
export interface SearchRow {
  id: string;
  label: string;
  keywords?: string;
  // For rows of elements shown whole (and so not in a layout).
  tag?: string;
  view?: string;
  // For a row whose view is a page of its own ("privacy/browsingData").
  path?: string;
}

export const SEARCH_ROWS: SearchRow[] = [
  {id: 'defaultBrowser', label: i18n('generalPaneDefaultBrowser')},
  {
    id: 'search',
    label: i18n('generalPaneSearchEngine'),
    keywords: 'google bing duckduckgo omnibox',
  },
  {id: 'searchEngines', label: i18n('generalPaneManageSearchEngines')},
  {
    id: 'bangs',
    label: i18n('generalPaneBangs'),
    keywords: 'bang ! shortcut youtube wikipedia site search',
  },
  {
    id: 'darkModeSites',
    label: i18n('generalPaneDarkModeSites'),
    keywords: 'dark mode night theme websites pages invert',
  },
  {
    id: 'siteSearch',
    label: i18n('generalPaneSiteSearch'),
    keywords: 'tab site search scope youtube history',
  },
  {
    id: 'downloads',
    label: i18n('settingsWindowSearchDownloadLocation'),
    keywords: 'folder',
  },
  {id: 'promptForDownload', label: i18n('generalPanePromptForDownload')},
  {
    id: 'downloadsOnHover',
    label: i18n('generalPaneDownloadsOnHover'),
    keywords: 'downloads hover drag',
  },
  {
    id: 'fontSize',
    label: i18n('generalPaneFontSize'),
    keywords: 'text larger smaller',
  },
  {id: 'zoom', label: i18n('generalPanePageZoom')},
  {
    id: 'fonts',
    label: i18n('generalPaneFonts'),
    keywords: 'serif sans-serif fixed typeface minimum font size',
  },
  {id: 'languages', label: i18n('generalPanePreferredLanguages')},
  {id: 'translate', label: i18n('generalPaneOfferTranslate')},
  {
    id: 'spellcheck',
    label: i18n('generalPaneSpellcheck'),
    keywords: 'spellcheck',
  },
  {
    id: 'hardwareAcceleration',
    label: i18n('generalPaneHardwareAcceleration'),
    keywords: 'hardware gpu',
  },
  {id: 'proxy', label: i18n('generalPaneProxy'), keywords: 'network'},
  {
    id: 'pipOnLeavingWindow',
    label: i18n('settingsWindowSearchPipOnLeavingWindow'),
    keywords: 'video call pip',
  },
  ...(WEBKIT_PLAYER_AVAILABLE ? [{
    id: 'webkitPlayer',
    label: i18n('generalPaneWebKitPlayer'),
    keywords: 'drm fairplay netflix apple tv video safari webkit',
  }] :
                                []),
  {
    id: 'commandBarCentering',
    label: i18n('generalPaneCommandBarCentering'),
    keywords: 'command bar search center middle window page position',
  },
  {
    id: 'newTabOpensTab',
    label: i18n('generalPaneNewTabOpensTab'),
    keywords: 'new tab page start page home page ntp blank empty ' +
        'background wallpaper picture image website url',
  },
  {
    id: 'frameWidth',
    label: i18n('generalPaneFrameWidth'),
    keywords: 'frame border margin edge padding thin thick width window',
  },
  {
    id: 'noFrameInFullScreen',
    label: i18n('generalPaneNoFrameInFullScreen'),
    keywords: 'frame border margin edge full screen fullscreen',
  },
  {
    id: 'sidebarPosition',
    label: i18n('generalPaneSidebarPosition'),
    keywords: 'sidebar side left right position tabs vertical move flip ' +
        'mirror',
  },
  {
    id: 'sidebarHoverReveal',
    label: i18n('generalPaneSidebarHoverReveal'),
    keywords: 'sidebar hover reveal open delay instant fast quick collapsed ' +
        'hidden edge pointer',
  },
  {
    id: 'tabsFromPage',
    label: i18n('generalPaneTabsFromPage'),
    keywords: 'tab tree tree style nested hierarchy flat list links opened ' +
        'from page children',
  },
  {
    id: 'pinnedLinks',
    label: i18n('generalPanePinnedLinks'),
    keywords: 'pinned favorites links other site domain new tab stay keep ' +
        'navigate away external',
  },
  {
    id: 'peekRememberBounds',
    label: i18n('generalPanePeekRememberBounds'),
    keywords: 'peek preview card popup link size position resize move drag ' +
        'remember shift click',
  },
  {
    id: 'littleWindowRememberBounds',
    label: i18n('generalPaneLittleWindowRememberBounds'),
    keywords: 'little window link other apps size position place resize ' +
        'move remember',
  },
  {
    id: 'ctrlTabRecent',
    label: i18n('shortcutsPageCtrlTab'),
    keywords: 'ctrl tab control switch recent most recently used mru cards ' +
        'previous last',
  },
  {
    id: 'tabPreviews',
    label: i18n('pluginsPageTabPreviews'),
    keywords: 'hover card tab preview plugins live',
  },
  {
    id: 'incognitoWindows',
    label: i18n('generalPaneIncognitoWindows'),
    keywords: 'incognito private window new separate focus existing ' +
        'mirror same tabs shortcut',
  },
  {
    id: 'showToolbar',
    label: i18n('generalPaneShowToolbar'),
    keywords: 'toolbar top bar address bar url omnibox chrome classic layout',
  },
  {
    id: 'commandBarCompact',
    label: i18n('generalPaneCommandBarCompact'),
    keywords: 'command bar search compact dense small rows list spacing',
  },
  {
    id: 'toolbarActionsInSiteInfo',
    label: i18n('generalPaneToolbarActionsInSiteInfo'),
    keywords: 'extensions downloads toolbar compact site info',
  },
  {
    id: 'favoritesPerRow',
    label: i18n('generalPaneFavoritesPerRow'),
    keywords: 'favorites tiles row columns grid count number pinned sites',
  },
  {
    id: 'favoritesPerSpace',
    label: i18n('generalPaneFavoritesPerSpace'),
    keywords: 'favorites tiles separate own different space spaces workspace ' +
        'only this',
  },
  {
    id: 'compactToolbar',
    label: i18n('generalPaneCompactToolbar'),
    keywords: 'toolbar compact small smaller short shorter height thin bar',
  },
  {
    id: 'toolbarColor',
    label: i18n('generalPaneToolbarColor'),
    keywords: 'toolbar color colour page site theme tint match',
  },
  {
    id: 'toolbarSiteNameOnly',
    label: i18n('generalPaneToolbarSiteNameOnly'),
    keywords: 'toolbar address url domain host short full hide path',
  },
  {
    id: 'toolbarCenterAddress',
    label: i18n('generalPaneToolbarCenterAddress'),
    keywords: 'toolbar address url center centre middle align',
  },
  {
    id: 'compactFavorites',
    label: i18n('generalPaneCompactFavorites'),
    keywords: 'favorites tiles icons small compact sidebar',
  },
  {
    id: 'miniPlayers',
    label: i18n('generalPaneMiniPlayers'),
    keywords: 'media music video audio now playing player controls sidebar',
  },
  {
    id: 'compactMiniPlayers',
    label: i18n('generalPaneCompactMiniPlayers'),
    keywords: 'media music video audio now playing player small bar line',
  },
  {
    id: 'miniPlayersPosition',
    label: i18n('generalPaneMiniPlayersPosition'),
    keywords: 'media music video audio now playing player top bottom',
  },
  {
    id: 'activeTab',
    label: i18n('generalPaneActiveTab'),
    keywords: 'selected current tab highlight color colour shade solid soft ' +
        'white sidebar',
  },
  {
    id: 'folderStyle',
    label: i18n('generalPaneFolderStyle'),
    keywords: 'folders look guide line cards color colour tint indent sidebar',
  },
  {
    id: 'showReaderButton',
    label: i18n('generalPaneShowReaderButton'),
    keywords: 'reader reading mode article address button',
  },
  {
    id: 'autoHideTitleBar',
    label: i18n('generalPaneAutoHideTitleBar'),
    keywords: 'window buttons minimize maximize close caption',
  },
  {
    id: 'profileName',
    label: i18n('settingsWindowSearchProfileName'),
    keywords: 'people',
    path: 'profiles',
  },
  {
    id: 'addProfile',
    label: i18n('profileSectionNewProfile'),
    keywords: 'add create people',
    path: 'profiles',
  },
  {
    id: 'connectionRow',
    label: i18n('settingsWindowSearchConnection'),
    keywords: 'claude provider anthropic openai gemini chatgpt server ' +
        'gateway endpoint base url test',
    tag: CLAUDE,
  },
  {
    id: 'apiKey',
    label: i18n('settingsWindowSearchApiKey'),
    keywords: 'claude key token',
    tag: CLAUDE,
    view: 'connection',
  },
  {
    id: 'backend',
    label: 'Claude Code',
    keywords: 'connect with subscription',
    tag: CLAUDE,
    view: 'connection',
  },
  {
    id: 'model',
    label: i18n('settingsWindowSearchModel'),
    keywords: 'claude opus sonnet haiku',
    tag: CLAUDE,
    view: 'connection',
  },
  {
    id: 'browserScope',
    label: i18n('settingsWindowSearchBrowserScope'),
    keywords: 'tabs windows',
    tag: CLAUDE,
  },
  {
    id: 'devtools',
    label: i18n('settingsWindowSearchDevtools'),
    keywords: 'network storage',
    tag: CLAUDE,
  },
  {
    id: 'boosts',
    label: i18n('settingsWindowSearchClaudeBoosts'),
    keywords: 'css javascript',
    tag: CLAUDE,
  },
  {
    id: 'boostsInIncognito',
    label: i18n('boostsPageInIncognito'),
    keywords: 'css javascript private window',
    tag: 'compass-boosts-page',
  },
  {
    id: 'plugins',
    label: i18n('settingsWindowSearchClaudePlugins'),
    keywords: 'live folders',
    tag: CLAUDE,
  },
  {
    id: 'godMode',
    label: i18n('settingsWindowSearchGodMode'),
    keywords: 'settings extensions everything',
    tag: CLAUDE,
  },
  {
    id: 'mcpEnabled',
    label: i18n('settingsWindowSearchMcp'),
    keywords: 'claude code desktop mcp agents',
    tag: CLAUDE,
    view: 'agents',
  },
  {
    id: 'minimumFontSize',
    label: i18n('generalPaneMinimumFontSize'),
    keywords: 'fonts text small smallest',
    path: 'design/pages?view=fonts',
  },
  {
    id: 'clearBrowserData',
    label: i18n('privacyPaneClearBrowsingData'),
    keywords: 'delete history cache cookies',
    path: 'privacy/browsingData',
  },
  {
    id: 'keepHistory',
    label: i18n('privacyPaneKeepHistory'),
    keywords: 'history days expire retention forever 90',
  },
  {
    id: 'cookies',
    label: i18n('privacyPaneThirdPartyCookies'),
    keywords: 'tracking',
  },
  {
    id: 'doNotTrack',
    label: i18n('privacyPaneDoNotTrack'),
    keywords: 'do not track dnt',
  },
  {
    id: 'cleanLinks',
    label: i18n('privacyPaneCleanLinks'),
    keywords: 'clean links utm copy url',
  },
  {
    id: 'adblockEnabled',
    label: i18n('privacyPaneBlockAds'),
    keywords: 'ad blocker adblock content blocking trackers',
  },
  {
    id: 'blockingLevel',
    label: i18n('privacyPaneBlockingLevel'),
    keywords: 'ad blocker adblock compass shield standard strict ' +
        'strictest trackers cookie notices',
  },
  {
    id: 'safeBrowsing',
    label: i18n('privacyPaneSafeBrowsing'),
    keywords: 'security dangerous malware phishing',
  },
  {id: 'httpsOnly', label: i18n('privacyPaneHttpsOnly'), keywords: 'https'},
  {id: 'secureDns', label: i18n('privacyPaneSecureDns'), keywords: 'doh'},
  {id: 'certificates', label: i18n('privacyPaneManageCertificates')},
  {
    id: 'sites',
    label: i18n('privacyPaneSitesWithPermissions'),
    keywords: 'site settings exceptions',
  },
  {id: 'offerToSave', label: i18n('passwordsPaneOfferToSave')},
  {id: 'autoSignIn', label: i18n('passwordsPaneAutoSignIn')},
  {
    id: 'passwordManager',
    label: i18n('passwordsPanePasswordManager'),
    keywords: 'checkup import export passkeys',
  },
  {
    id: 'savedPasswords',
    label: i18n('passwordsPaneSavedPasswords'),
    keywords: 'login username',
  },
  {
    id: 'saveCards',
    label: i18n('passwordsPaneSaveCards'),
    keywords: 'credit card payment',
  },
  {
    id: 'saveAddresses',
    label: i18n('passwordsPaneSaveAddresses'),
    keywords: 'autofill phone email',
  },
  {
    id: 'memorySaver',
    label: i18n('advancedPaneHibernate'),
    keywords: 'performance memory saver sleep discard unload',
  },
  {
    id: 'keepPinnedActive',
    label: i18n('advancedPaneKeepPinnedActive'),
    keywords: 'performance memory saver hibernate favorites',
  },
  {
    id: 'energySaver',
    label: i18n('advancedPaneEnergySaver'),
    keywords: 'battery performance',
  },
  {
    id: 'liveCaption',
    label: i18n('advancedPaneLiveCaption'),
    keywords: 'accessibility captions',
  },
  {
    id: 'focusHighlight',
    label: i18n('advancedPaneFocusHighlight'),
    keywords: 'accessibility',
  },
  {
    id: 'caretBrowsing',
    label: i18n('advancedPaneCaretBrowsing'),
    keywords: 'caret browsing accessibility',
  },
  {
    id: 'reset',
    label: i18n('advancedPaneResetSettings'),
    keywords: 'restore defaults',
  },
  {
    id: 'updates',
    label: i18n('settingsWindowSearchCheckForUpdates'),
    keywords: 'version about compass update',
  },
  {
    id: 'channel',
    label: i18n('aboutPaneUpdateChannel'),
    keywords: 'beta canary stable',
  },
  {
    id: 'sidebarNotice',
    label: i18n('aboutPaneSidebarNotice'),
    keywords: 'update ready relaunch restart notification sidebar',
  },
  {
    id: 'licenses',
    label: i18n('aboutPaneLicenses'),
    keywords: 'credits third party',
  },
];

export interface ResolvedPath {
  section: SettingsSection;
  page: SettingsPage;
  // What's after the path's `?`, for the page's elements ("view=fonts",
  // "add=example.com").
  query: string;
}

// A section's first page is the section's path alone: "ai", "system".
export function pagePath(section: SettingsSection, page: SettingsPage) {
  return page === section.pages.find(p => !p.hidden) ?
      section.id :
      `${section.id}/${page.id}`;
}

// The page whose layouts show row |id|.
export function findRowPage(id: string):
    {section: SettingsSection, page: SettingsPage}|null {
  for (const section of SECTIONS) {
    for (const page of section.pages) {
      for (const part of page.parts) {
        for (const group of part.layout || []) {
          if ((group.rows || []).some(
                  row => (typeof row === 'string' ? row : row.id) === id)) {
            return {section, page};
          }
        }
      }
    }
  }
  return null;
}

// The first page showing element |tag| (at |view|, when given).
function findTagPage(tag: string, view?: string):
    {section: SettingsSection, page: SettingsPage}|null {
  for (const section of SECTIONS) {
    for (const page of section.pages) {
      if (page.parts.some(
              part => part.tag === tag &&
                  (!view || (part.view || 'main') === view))) {
        return {section, page};
      }
    }
  }
  return null;
}

// The path that shows row |row|.
export function searchRowPath(row: SearchRow): string|null {
  if (row.path) {
    return row.path;
  }
  const found =
      row.tag ? findTagPage(row.tag, row.view) : findRowPage(row.id);
  return found ? pagePath(found.section, found.page) : null;
}

// The window's paths before it had sections and pages, and upstream's
// sub-pages it was opened at, with their new page ("general" → Design ›
// Sidebar). A query's `view` may pick another page.
const OLD_PATHS: Record<string, string> = {
  general: 'design/sidebar',
  sync: 'you/sync',
  importArc: 'you/import',
  links: 'tabs/links',
  shortcuts: 'shortcuts',
  boosts: 'extensions/boosts',
  plugins: 'extensions/plugins',
  claude: 'ai/chat',
  privacy: 'privacy/overview',
  passwords: 'passwords/passwords',
  advanced: 'system/performance',
  devMode: 'system/developers',
  about: 'system/about',
  help: 'system/about',
};

// Old views, which are pages of their own now: "privacy?view=clear".
const OLD_VIEWS: Record<string, string> = {
  'general?view=engines': 'tabs/search?view=engines',
  'general?view=languages': 'system/languages?view=languages',
  'general?view=fonts': 'design/pages?view=fonts',
  'privacy?view=clear': 'privacy/browsingData',
  'privacy?view=adblock': 'privacy/adBlocker',
  'privacy?view=permissions': 'privacy/siteSettings',
  'privacy?view=sites': 'privacy/siteSettings?view=sites',
  'privacy?view=safety': 'privacy/overview',
  'passwords?view=cards': 'passwords/cards',
  'passwords?view=addresses': 'passwords/addresses',
  'ai?view=connection': 'ai/connection',
  'ai?view=sidebar': 'ai/sidebar',
  'ai?view=files': 'ai/files',
  'ai?view=memory': 'ai/files',
  'ai?view=agents': 'ai/agents',
};

// The window's path for |path|, old ones made new: "privacy?view=clear" →
// "privacy/browsingData"; "general?focus=bangs" → "tabs/search".
export function migratePath(path: string): string {
  const [name = '', query = ''] = path.replace(/^\/+/, '').split('?', 2);
  const params = new URLSearchParams(query);
  const view = params.get('view');
  const key = `${name === 'claude' ? 'ai' : name}?view=${view}`;
  if (view && OLD_VIEWS[key]) {
    params.delete('view');
    const [target = '', targetQuery = ''] = OLD_VIEWS[key].split('?');
    const merged = new URLSearchParams(targetQuery);
    params.forEach((value, k) => merged.set(k, value));
    const rest = merged.toString();
    return target + (rest ? `?${rest}` : '');
  }
  const focus = params.get('focus');
  if (focus && OLD_PATHS[name]) {
    const found = findRowPage(focus);
    if (found) {
      return `${pagePath(found.section, found.page)}?${query}`;
    }
  }
  if (name === 'privacy' && params.has('site')) {
    return `privacy/siteSettings?${query}`;
  }
  if (name === 'ai') {
    return `ai/chat${query ? `?${query}` : ''}`;
  }
  // The old Spaces pane: the window's profile's first space ("profiles" is
  // the section's own id, its first page).
  const mapped =
      name === 'spaces' ? ownPaths.space || PROFILES_SECTION : OLD_PATHS[name];
  return mapped ? mapped + (query ? `?${query}` : '') : path;
}

// The section and page a path shows: "design/pages?view=fonts", "design"
// (its first page), or an old path ("general", "boosts?add=x").
// Profiles' list (docs/design/settings-window.md, "Profiles"): a page per
// profile of this computer, then each profile's spaces, as the switcher
// orders them. Their ids: "p-<profile directory>", "s-<space id>".
export const PROFILES_SECTION = 'profiles';

// The paths of the window's profile's page and of its first space's, once
// setProfilePages() has them.
const ownPaths: {profile?: string, space?: string} = {};

export function profilePages(
    profiles: ProfileDetails[], spaces: Space[]): SettingsPage[] {
  const local = profiles.filter(profile => !profile.elsewhere);
  const pages: SettingsPage[] = local.map((profile, index) => ({
    id: `p-${profile.id}`,
    label: profile.name,
    icon: 'you',
    group: index === 0 ? i18n('settingsWindowPaneProfiles') : undefined,
    blurb: i18n('settingsWindowProfileBlurb'),
    parts: [{
      tag: 'compass-settings-profile-page',
      props: {profileId: profile.id},
    }],
    // For Sync's status.
    mounts: profile.current ? ['compass-sync-page'] : undefined,
    keywords: 'profile name sync delete',
  }));
  for (const profile of local) {
    spaces.filter(space => space.profileId === profile.id)
        .forEach((space, index) => pages.push({
                   id: `s-${space.id}`,
                   label: space.name,
                   icon: (space.icon?.symbol &&
                          findSpaceGlyph(space.icon.symbol)?.icon) ||
                       'spaces',
                   group: index === 0 ?
                       i18nF('settingsWindowSpacesIn', profile.name) :
                       undefined,
                   blurb: i18nF('settingsWindowSpaceBlurb', profile.name),
                   parts: [{
                     tag: 'compass-settings-space-page',
                     props: {spaceId: space.id},
                   }],
                   keywords: 'space icon emoji color theme archive sync ' +
                       'export delete',
                 }));
  }
  return pages;
}

// Puts Profiles' pages (profilePages()) first, in place of the last ones,
// and keeps the paths of the window's profile and its first space, which
// old paths and search open.
export function setProfilePages(profiles: ProfileDetails[], spaces: Space[]) {
  const section = SECTIONS.find(s => s.id === PROFILES_SECTION)!;
  const pages = profilePages(profiles, spaces);
  section.pages = [...pages, ...section.pages.filter(p => p.hidden)];
  const own = profiles.find(profile => profile.current);
  const ownPage = own && pages.find(p => p.id === `p-${own.id}`);
  const spacePage = own && pages.find(
      p => spaces.some(
          space => space.profileId === own.id && p.id === `s-${space.id}`));
  ownPaths.profile = ownPage ? pagePath(section, ownPage) : undefined;
  ownPaths.space = spacePage ? pagePath(section, spacePage) : undefined;
  for (const row of SEARCH_ROWS) {
    if (row.id === 'profileName' || row.id === 'addProfile') {
      row.path = ownPaths.profile || PROFILES_SECTION;
    }
  }
}

export function resolvePath(path: string): ResolvedPath|null {
  const migrated = migratePath(path.replace(/^\/+/, ''));
  const [name = '', query = ''] = migrated.split(/[?#]/, 2);
  const [sectionId, pageId] = name.replace(/\/+$/, '').split('/');
  const section = SECTIONS.find(s => s.id === sectionId);
  if (!section) {
    return null;
  }
  const page = pageId ? section.pages.find(p => p.id === pageId) :
                        section.pages.find(p => !p.hidden);
  return page ? {section, page, query} : null;
}
