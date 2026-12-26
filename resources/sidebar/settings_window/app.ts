// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import '../settings/arc_import_page.js';
import '../settings/boosts_page.js';
import '../settings/claude_page.js';
import '../settings/dev_mode_page.js';
import '../settings/links_page.js';
import '../settings/plugins_page.js';
import '../settings/shortcuts_page.js';
import '../settings/sync_page.js';
import './about_pane.js';
import './advanced_pane.js';
import './app_icon_pane.js';
import './general_pane.js';
import './icon.js';
import './passwords_pane.js';
import './privacy_pane.js';
import './profile_page.js';
import './profile_section.js';
import './space_page.js';
import './spaces_pane.js';
import './you_card.js';
import './you_rows.js';

import {ColorChangeUpdater} from '//resources/cr_components/color_change_listener/colors_css_updater.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import {adoptInDocument} from '/compass_ui/adopt.js';
import {getCss as getSwitchCss} from '/compass_ui/switch.css.js';

import {i18n} from '../i18n.js';
import type {ProfileDetails, Space, SpaceColor} from '../sidebar.mojom-webui.js';

import {getHtml} from './app.html.js';
import {SettingsWindowBrowserProxy} from './browser_proxy.js';
import type {LayoutGroup} from '/compass_ui/layout.js';
import type {PageRow, PagePart, SettingsPage, SettingsSection, UrlRow} from './panes.js';
import {pagePath, PROFILES_SECTION, resolvePath, SEARCH_ROWS, searchRowPath, SECTIONS, setProfilePages} from './panes.js';


// The page the window opens at with no path: the last one shown.
const LAST_PAGE_KEY = 'lastPane';

// A search result: a page, or one of its rows.
export interface SearchResult {
  section: SettingsSection;
  label: string;
  detail: string;
  // The path that shows it.
  path: string;
  // The row to highlight there, if a row.
  rowId: string;
}

// What an element can tell the window (docs/design/settings-window.md,
// "Sections and pages"):
// - `subpage-detail` (detail: string): its status, the detail of a row that
//   opens its page ("On · 3 devices").
// - `settings-view`: it showed one of its own views, or went back to its
//   main one. It marks itself with the `nested` attribute while in a view;
//   the window then hides the page's title (the element draws a "‹ back" of
//   its own).
// - `settings-navigate` (detail: string): show that path ("system/developers").
const SUBPAGE_DETAIL_EVENT = 'subpage-detail';
const VIEW_EVENT = 'settings-view';
const NAVIGATE_EVENT = 'settings-navigate';

function readLastPage(): string {
  try {
    return window.localStorage.getItem(LAST_PAGE_KEY) || '';
  } catch {
    return '';
  }
}

function writeLastPage(path: string) {
  try {
    window.localStorage.setItem(LAST_PAGE_KEY, path);
  } catch {
    // Not kept: the window opens at the first page next time.
  }
}

// Whether typing in |target| writes text there (not a switch or a slider).
function isTextField(target?: EventTarget): boolean {
  if (target instanceof HTMLInputElement) {
    return !['button', 'checkbox', 'color', 'radio', 'range'].includes(
        target.type);
  }
  return target instanceof HTMLTextAreaElement ||
      (target instanceof HTMLElement && target.isContentEditable);
}

// The settings window (docs/design/settings-window.md): a toolbar with the
// sections as tabs (and search), the section's pages on the left, and the
// shown page. Its elements are kept once made; Compass UI's window sheets
// and window.css give them the window's look. Rendered in the light DOM, so
// those stylesheets reach the elements' markup too.
export class CompassSettingsWindowAppElement extends CrLitElement {
  static get is() {
    return 'compass-settings-window-app';
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      section_: {type: Object},
      page_: {type: Object},
      subpageDetails_: {type: Object},
      nested_: {type: Boolean},
      query_: {type: String},
      results_: {type: Array},
    };
  }

  protected accessor section_: SettingsSection = SECTIONS[0]!;
  protected accessor page_: SettingsPage = SECTIONS[0]!.pages[0]!;
  // The elements' statuses, by tag (`subpage-detail`).
  protected accessor subpageDetails_: Record<string, string> = {};
  // Whether a shown element is in one of its own views.
  protected accessor nested_: boolean = false;
  protected accessor query_: string = '';
  protected accessor results_: SearchResult[] = [];

  protected readonly sections = SECTIONS;
  protected readonly isMac = navigator.userAgent.includes('Mac OS X');

  private proxy_ = SettingsWindowBrowserProxy.getInstance();
  // The elements made so far, by tag.
  private elements_ = new Map<string, HTMLElement>();
  private resizeObserver_: ResizeObserver|null = null;
  private reportedHeight_ = 0;
  // Profiles' list is made of them (panes.ts, profilePages()).
  private profiles_: ProfileDetails[] = [];
  private spaces_: Space[] = [];

  override createRenderRoot() {
    return this;
  }

  // Whether search shows its results instead of the page.
  protected isSearching_(): boolean {
    return !!this.query_.trim();
  }

  protected getTitle_(): string {
    return this.isSearching_() ? i18n('settingsWindowSearch') :
                                 this.section_.label;
  }

  protected isSelected_(section: SettingsSection): boolean {
    return !this.isSearching_() && section === this.section_;
  }

  // The pages listed on the left, for a section with more than one.
  protected getListedPages_(): SettingsPage[] {
    const pages = this.section_.pages.filter(p => !p.hidden);
    return pages.length > 1 ? pages : [];
  }

  protected showsPageList_(): boolean {
    return !this.isSearching_() && this.getListedPages_().length > 0;
  }

  protected isPageSelected_(page: SettingsPage): boolean {
    return page === this.page_;
  }

  protected getPagePath_(page: SettingsPage): string {
    return pagePath(this.section_, page);
  }

  // The page's title and blurb, unless an element is in one of its views
  // (it draws its own way back).
  protected showsPageHeader_(): boolean {
    return !this.isSearching_() && !this.nested_ && !this.page_.noHeader;
  }

  // The banner's art, as an absolute URL (a relative one would resolve
  // against the stylesheet).
  protected getBannerStyle_(): string {
    const pic = this.page_.banner?.pic;
    return pic ? `--banner: url("${
                     new URL(`/settings_window/pics/banner_${pic}.svg`,
                             document.baseURI)
                         .href}")` :
                 '';
  }

  // A page reached from a row: the way back to the section's first page.
  protected showsBack_(): boolean {
    return !this.isSearching_() && !this.nested_ && !!this.page_.hidden;
  }

  protected getBackLabel_(): string {
    return this.section_.pages.find(p => !p.hidden)?.label ||
        this.section_.label;
  }

  protected getPageRows_(): PageRow[] {
    return this.nested_ ? [] : (this.page_.pageRows?.rows || []);
  }

  protected getPageRowsTitle_(): string {
    return this.page_.pageRows?.title || '';
  }

  protected getRowPage_(row: PageRow): SettingsPage|undefined {
    return this.section_.pages.find(p => p.id === row.page);
  }

  protected getPageRowDetail_(row: PageRow): string {
    const page = this.getRowPage_(row);
    const tag = page?.parts[0]?.tag;
    return tag ? this.subpageDetails_[tag] || '' : '';
  }

  protected getUrlRows_(): UrlRow[] {
    return this.nested_ ? [] : (this.page_.urlRows || []);
  }

  protected getQuery_(): string {
    return this.query_.trim();
  }

  override connectedCallback() {
    super.connectedCallback();
    // The panes' on/off rows are `input.switch`: Compass UI's switch.
    adoptInDocument(getSwitchCss());
    document.documentElement.classList.toggle('mac', this.isMac);
    const router = this.proxy_.callbackRouter;
    router.showPath.addListener((path: string) => this.showPath_(path));
    router.setAccent.addListener(
        (color: SpaceColor|null, translucency: number) =>
            this.setAccent_(color, translucency));
    this.proxy_.handler.getAccent().then(
        ({color, translucency}:
             {color: SpaceColor|null, translucency: number}) =>
            this.setAccent_(color, translucency));
    document.addEventListener('keydown', e => this.onKeyDown_(e));
    this.addEventListener(SUBPAGE_DETAIL_EVENT, e => {
      const tag = (e.target as HTMLElement).localName;
      this.subpageDetails_ = {
        ...this.subpageDetails_,
        [tag]: (e as CustomEvent<string>).detail,
      };
      this.passSubpageDetails_();
    });
    this.addEventListener(VIEW_EVENT, () => this.updateNested_());
    this.addEventListener(NAVIGATE_EVENT, e => {
      e.stopPropagation();
      this.showPath_((e as CustomEvent<string>).detail);
    });
    // Profiles' pages are there before the first page shows, so a path to
    // one of them opens it.
    router.profilesChanged.addListener((profiles: ProfileDetails[]) => {
      this.profiles_ = profiles;
      this.updateProfilePages_();
    });
    router.spacesChanged.addListener((spaces: Space[]) => {
      this.spaces_ = spaces;
      this.updateProfilePages_();
    });
    Promise
        .all([
          this.proxy_.handler.getProfiles(),
          this.proxy_.handler.getSpaces(),
        ])
        .then(([{profiles}, {spaces}]:
                   [{profiles: ProfileDetails[]}, {spaces: Space[]}]) => {
          this.profiles_ = profiles;
          this.spaces_ = spaces;
          setProfilePages(profiles, spaces);
        })
        .finally(
            () => this.showPath_(
                window.location.pathname.replace(/^\//, '') +
                window.location.search));
  }

  // A profile or space added, renamed or gone: the list follows, and a
  // page that's gone gives way to the section's first.
  private updateProfilePages_() {
    setProfilePages(this.profiles_, this.spaces_);
    if (this.section_.id !== PROFILES_SECTION) {
      return;
    }
    const page = this.section_.pages.find(p => p.id === this.page_.id);
    if (!page) {
      this.showPath_(PROFILES_SECTION);
    } else if (page !== this.page_) {
      // The same page, renamed: its title follows, its elements stay.
      this.page_ = page;
    }
    this.requestUpdate();
  }

  // Profiles' list ends with ways to add to it.
  protected showsListActions_(): boolean {
    return this.section_.id === PROFILES_SECTION;
  }

  protected onNewSpaceClick_() {
    const current = this.profiles_.find(profile => profile.current);
    if (current) {
      this.proxy_.handler.addSpace(current.id);
    }
  }

  protected onNewProfileClick_() {
    this.proxy_.handler.createProfile();
  }

  override firstUpdated() {
    const content = this.querySelector<HTMLElement>('#body')!;
    this.resizeObserver_ = new ResizeObserver(() => this.reportHeight_());
    this.resizeObserver_.observe(content);
    // The toolbar's hairline, once the page scrolls under it.
    const scroller = this.querySelector<HTMLElement>('#scroller')!;
    const toolbar = this.querySelector<HTMLElement>('#toolbar')!;
    scroller.addEventListener('scroll', () => {
      // Past the pixel a pane that fits has (window.css, [bounces]).
      toolbar.toggleAttribute('scrolled', scroller.scrollTop > 1);
    }, {passive: true});
    // Over the toolbar, the pane scrolls: not the page behind them both.
    toolbar.addEventListener('wheel', e => {
      if (e.ctrlKey) {
        return;  // A pinch.
      }
      e.preventDefault();
      const unit = e.deltaMode === WheelEvent.DOM_DELTA_LINE ? 16 :
          e.deltaMode === WheelEvent.DOM_DELTA_PAGE ? scroller.clientHeight :
                                                      1;
      scroller.scrollBy({top: e.deltaY * unit, behavior: 'instant'});
    }, {passive: false});
  }

  // The window takes the height the page and the toolbar need, within the
  // screen (SettingsWindow::SetContentHeight()).
  private reportHeight_() {
    const body = this.querySelector<HTMLElement>('#body');
    const toolbar = this.querySelector<HTMLElement>('#toolbar');
    if (!body || !toolbar) {
      return;
    }
    const height = Math.ceil(toolbar.offsetHeight + body.offsetHeight);
    if (height !== this.reportedHeight_) {
      this.reportedHeight_ = height;
      this.proxy_.handler.setContentHeight(height);
    }
  }

  // The profile's active space's color tints the window and is the accent
  // (switches, focus rings, the elements' buttons); a grey space leaves the
  // window grey and the accent a fixed blue (window_colors.css). A translucent
  // space lets what's behind the window show through its background, as in
  // the browser window.
  private setAccent_(color: SpaceColor|null, translucency: number) {
    const root = document.documentElement.style;
    root.setProperty(
        '--translucency', String(Math.min(1, Math.max(0, translucency))));
    if (color) {
      root.setProperty(
          '--space', `rgb(${color.red}, ${color.green}, ${color.blue})`);
    } else {
      root.removeProperty('--space');
    }
  }

  // Shows |path| ("design/pages?view=fonts", "extensions/boosts?add=x", an
  // old path such as "privacy?view=clear", or "" for the last page).
  private async showPath_(path: string) {
    const resolved = resolvePath(path) || resolvePath(readLastPage()) ||
        resolvePath(SECTIONS[0]!.id)!;
    const {section, page} = resolved;
    const params = new URLSearchParams(resolved.query);
    // An older section opened at one of its views reads it from the path
    // as it's made (settings/page_base.ts).
    for (const part of page.parts) {
      if (part.view && part.view !== 'main' && !params.has('view')) {
        params.set('view', part.view);
      }
    }
    const query = params.toString();
    const shownPath = pagePath(section, page);
    window.history.replaceState(
        null, '', '/' + shownPath + (query ? `?${query}` : ''));
    writeLastPage(shownPath);
    SettingsWindowBrowserProxy.getInstance().handler.paneShown(section.id);
    // A path with a query is for the elements to act on ("?add=",
    // "?view="): they read it as they're made, so they're made again; so
    // are those that a page opens at one of their views.
    for (const part of page.parts) {
      if (query || part.view) {
        this.elements_.delete(part.tag);
      }
    }
    this.query_ = '';
    this.results_ = [];
    this.section_ = section;
    this.page_ = page;
    await this.updateComplete;
    this.mountParts_();
    this.updateNested_();
    await this.updateComplete;
    this.querySelector<HTMLElement>('#scroller')!.scrollTop = 0;
    this.reportHeight_();
  }

  // The page's elements, with the rows it shows of each. The elements of
  // the section's pages that rows here open are in the page too, hidden,
  // so they can report their status for those rows.
  private mountParts_() {
    const container = this.querySelector<HTMLElement>('#sections')!;
    const shown = this.page_.parts.map(part => {
      const element = this.elementFor_(part);
      element.hidden = false;
      this.setLayout_(element, part.layout || null);
      Object.assign(element, part.props || {});
      // A page that is one of the element's views has the page's title and
      // way back, not the view's own (window.css).
      element.toggleAttribute(
          'data-page-is-view', !!part.view && part.view !== 'main');
      return element;
    });
    const mounted = (this.page_.mounts || [])
                        .filter(tag => !this.page_.parts.some(p => p.tag === tag))
                        .map(tag => {
                          const element = this.elementFor_({tag});
                          element.hidden = true;
                          return element;
                        });
    const linked = (this.page_.pageRows?.rows || []).flatMap(row => {
      const page = this.getRowPage_(row);
      return (page?.parts || [])
          .filter(part => !this.page_.parts.some(p => p.tag === part.tag))
          .map(part => {
            const element = this.elementFor_(part);
            element.hidden = true;
            return element;
          });
    });
    container.replaceChildren(...shown, ...linked, ...mounted);
    this.passSubpageDetails_();
  }

  // The statuses, to the page's parts that show them (You's rows).
  private passSubpageDetails_() {
    for (const part of this.page_?.parts || []) {
      const element = this.elements_.get(part.tag);
      if (element && 'subpageDetails' in element) {
        (element as HTMLElement & {subpageDetails: Record<string, string>})
            .subpageDetails = this.subpageDetails_;
      }
    }
  }

  private setLayout_(element: HTMLElement, layout: LayoutGroup[]|null) {
    if ('layout' in element) {
      (element as HTMLElement & {layout: LayoutGroup[] | null}).layout =
          layout;
    }
  }

  private elementFor_(part: PagePart): HTMLElement {
    let element = this.elements_.get(part.tag);
    if (!element) {
      element = document.createElement(part.tag);
      this.elements_.set(part.tag, element);
    }
    return element;
  }

  private updateNested_() {
    this.nested_ = this.page_.parts.some(part => {
      const element = this.elements_.get(part.tag);
      return element && !element.hidden && element.hasAttribute('nested') &&
          // A page that opens an element at one of its views has it nested
          // from the start: that's the page itself.
          !(part.view && part.view !== 'main');
    });
  }

  protected onPageClick_(e: Event) {
    this.showPath_((e.currentTarget as HTMLElement).dataset['path']!);
  }

  protected onPageRowClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['page']!;
    const page = this.section_.pages.find(p => p.id === id);
    if (page) {
      this.showPath_(pagePath(this.section_, page));
    }
  }

  protected onUrlRowClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['row']!;
    const row = this.page_.urlRows?.find(r => r.id === id);
    if (row) {
      this.proxy_.handler.openUrl(row.url);
    }
  }

  protected onBackClick_() {
    this.showPath_(this.section_.id);
  }

  protected onTabClick_(e: Event) {
    this.showPath_((e.currentTarget as HTMLElement).dataset['section']!);
  }

  // Left and right move between the tabs, as in a toolbar.
  protected onTabKeydown_(e: KeyboardEvent) {
    if (e.key !== 'ArrowLeft' && e.key !== 'ArrowRight') {
      return;
    }
    e.preventDefault();
    const index = SECTIONS.indexOf(this.section_);
    const next = SECTIONS[(index + (e.key === 'ArrowRight' ? 1 : -1) +
                           SECTIONS.length) %
                          SECTIONS.length]!;
    this.showPath_(next.id).then(() => {
      this.querySelector<HTMLElement>(`.tab[data-section="${next.id}"]`)
          ?.focus();
    });
  }

  protected onSearchInput_(e: Event) {
    this.query_ = (e.target as HTMLInputElement).value;
    this.results_ = this.search_(this.query_);
  }

  protected onSearchKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter' && this.results_.length) {
      e.preventDefault();
      this.openResult_(this.results_[0]!);
    }
  }

  protected onResultClick_(e: Event) {
    const index = Number((e.currentTarget as HTMLElement).dataset['index']);
    const result = this.results_[index];
    if (result) {
      this.openResult_(result);
    }
  }

  private async openResult_(result: SearchResult) {
    await this.showPath_(result.path);
    if (!result.rowId) {
      return;
    }
    // An element renders its rows once connected.
    await new Promise(resolve => requestAnimationFrame(resolve));
    const row = this.querySelector<HTMLElement>(
        `#sections [data-row="${CSS.escape(result.rowId)}"]`);
    if (row) {
      row.scrollIntoView({block: 'center'});
      this.flash_(row);
    }
  }

  private flash_(element: HTMLElement) {
    element.classList.remove('flash');
    // Restarts the animation.
    void element.offsetWidth;
    element.classList.add('flash');
  }

  // The rows and pages whose words have all of |query|'s.
  private search_(query: string): SearchResult[] {
    const words = query.toLowerCase().split(/\s+/).filter(w => w);
    if (!words.length) {
      return [];
    }
    const matches = (text: string) => {
      const haystack = text.toLowerCase();
      return words.every(w => haystack.includes(w));
    };
    const results: SearchResult[] = [];
    for (const row of SEARCH_ROWS) {
      const path = searchRowPath(row);
      const resolved = path && resolvePath(path);
      if (!resolved) {
        continue;
      }
      const {section, page} = resolved;
      if (matches([
            row.label, row.keywords || '', page.label, section.label
          ].join(' '))) {
        results.push({
          section,
          label: row.label,
          detail: `${section.label} › ${page.label}`,
          path,
          rowId: row.id,
        });
      }
    }
    // Pages by what they're called and for, not by their elements' text:
    // that would depend on which ones were made already.
    for (const section of SECTIONS) {
      for (const page of section.pages) {
        if (matches([
              page.label, page.blurb || '', page.keywords || '', section.label,
              ...(page.urlRows || []).map(r => `${r.label} ${r.detail}`)
            ].join(' '))) {
          results.push({
            section,
            label: page.label,
            detail: section.label,
            path: pagePath(section, page),
            rowId: '',
          });
        }
      }
    }
    // Those whose name has every word first ("Minimum font size" before
    // Fonts, whose keywords name it); sort() keeps the order otherwise.
    const named = (r: SearchResult) => matches(r.label) ? 0 : 1;
    return results.sort((a, b) => named(a) - named(b));
  }

  private onKeyDown_(e: KeyboardEvent) {
    const command = this.isMac ? e.metaKey : e.ctrlKey;
    // Cmd+F (Ctrl+F): search.
    if (command && e.key === 'f') {
      e.preventDefault();
      this.querySelector<HTMLInputElement>('#searchInput')?.focus();
      return;
    }
    // "/" too, as on many sites, unless it's being typed in a field.
    if (e.key === '/' && !e.metaKey && !e.ctrlKey && !e.altKey &&
        !e.defaultPrevented && !isTextField(e.composedPath()[0])) {
      e.preventDefault();
      this.querySelector<HTMLInputElement>('#searchInput')?.focus();
      return;
    }
    // Cmd+W (Ctrl+W) closes the window, as the system's settings windows.
    if (command && e.key === 'w') {
      e.preventDefault();
      this.proxy_.handler.close();
      return;
    }
    if (e.key === 'Escape' && !e.defaultPrevented) {
      if (this.query_) {
        this.query_ = '';
        this.results_ = [];
        return;
      }
      // Not while an element's own field or dialog has it (it handles Esc).
      const target = e.composedPath()[0] as HTMLElement;
      if (target === document.body || target.closest('#toolbar')) {
        this.proxy_.handler.close();
      }
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-settings-window-app': CompassSettingsWindowAppElement;
  }
}

customElements.define(
    CompassSettingsWindowAppElement.is, CompassSettingsWindowAppElement);

ColorChangeUpdater.forDocument().start();
