// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Compass's look for upstream's chrome://downloads and chrome://extensions
// (docs/design/page-look.md). The page's HTML loads this module before its
// own (see patches/), so it runs before the page defines its elements.
//
// Upstream's elements are Lit elements, each with its styles in its shadow
// root, so a page-wide sheet can't reach them. Rather than patching each of
// their CSS files (which would conflict at every rebase), this wraps
// customElements.define(): each element named in SHEETS gets Compass's
// sheet for it after upstream's own, in its shadow root, and wins where
// they disagree. The tokens (Compass UI's window colors and radii, and
// upstream's variables mapped onto them) are document sheets, which custom
// properties carry into every shadow root.

import type {CSSResultGroup} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss as getCrButtonCss} from './cr_button.css.js';
import {getCss as getCrIconButtonCss} from './cr_icon_button.css.js';
import {getCss as getCrToggleCss} from './cr_toggle.css.js';
import {getCss as getCrToolbarCss} from './cr_toolbar.css.js';
import {getCss as getCrToolbarSearchFieldCss} from './cr_toolbar_search_field.css.js';
import {getCss as getDownloadsItemCss} from './downloads_item.css.js';
import {getCss as getDownloadsManagerCss} from './downloads_manager.css.js';
import {getCss as getDownloadsToolbarCss} from './downloads_toolbar.css.js';
import {getCss as getExtensionsItemCss} from './extensions_item.css.js';
import {getCss as getExtensionsItemListCss} from './extensions_item_list.css.js';
import {getCss as getExtensionsManagerCss} from './extensions_manager.css.js';
import {getCss as getExtensionsPageCss} from './extensions_page.css.js';
import {getCss as getExtensionsSidebarCss} from './extensions_sidebar.css.js';
import {getCss as getExtensionsToolbarCss} from './extensions_toolbar.css.js';
import {getCss as getTokensCss} from './tokens.css.js';
import {PageLookHandler, PageLookPageCallbackRouter} from '../page_look.mojom-webui.js';
import type {PageLookColor} from '../page_look.mojom-webui.js';

const SHEETS: Record<string, () => CSSResultGroup> = {
  'cr-button': getCrButtonCss,
  'cr-icon-button': getCrIconButtonCss,
  'cr-toggle': getCrToggleCss,
  'cr-toolbar': getCrToolbarCss,
  'cr-toolbar-search-field': getCrToolbarSearchFieldCss,
  'downloads-item': getDownloadsItemCss,
  'downloads-manager': getDownloadsManagerCss,
  'downloads-toolbar': getDownloadsToolbarCss,
  'extensions-activity-log': getExtensionsPageCss,
  'extensions-detail-view': getExtensionsPageCss,
  'extensions-error-page': getExtensionsPageCss,
  'extensions-item': getExtensionsItemCss,
  'extensions-item-list': getExtensionsItemListCss,
  'extensions-manager': getExtensionsManagerCss,
  'extensions-site-permissions': getExtensionsPageCss,
  'extensions-site-permissions-by-site': getExtensionsPageCss,
  'extensions-sidebar': getExtensionsSidebarCss,
  'extensions-toolbar': getExtensionsToolbarCss,
};

// The style sheets of what a css_to_wrapper getCss() returns: a css``
// result, or (with includes) a list of them.
function sheetsOf(group: CSSResultGroup): CSSStyleSheet[] {
  if (Array.isArray(group)) {
    return group.flatMap(sheetsOf);
  }
  if (group instanceof CSSStyleSheet) {
    return [group];
  }
  const sheet = group.styleSheet;
  if (sheet) {
    return [sheet];
  }
  // No constructable sheets (never in Chromium); kept for the type.
  const made = new CSSStyleSheet();
  made.replaceSync(group.cssText);
  return [made];
}

// A Lit element's prototype, as far as the hooks need it.
interface LitPrototype {
  createRenderRoot?: (this: HTMLElement) => HTMLElement | DocumentFragment;
  updated?: (this: HTMLElement, changed: Map<PropertyKey, unknown>) => void;
}

// Adds `sheets` to the shadow root of each element the class makes, after
// upstream's styles, which Lit adopts as it makes the root.
function addSheets(prototype: LitPrototype, sheets: CSSStyleSheet[]) {
  const create = prototype.createRenderRoot;
  if (!create) {
    return;
  }
  prototype.createRenderRoot = function() {
    const root = create.call(this);
    if (root instanceof ShadowRoot) {
      root.adoptedStyleSheets = [...root.adoptedStyleSheets, ...sheets];
    }
    return root;
  };
}

// A download row is its day's group's first row when it shows the day
// (upstream's `hideDate`): the attribute lets the sheets round the group's
// top and leave out its first hairline. The group's end is the next row's
// start, which downloads_manager.css finds.
function markFirstOfDay(prototype: LitPrototype) {
  const updated = prototype.updated;
  prototype.updated = function(changed) {
    updated?.call(this, changed);
    const data = (this as HTMLElement & {data?: {hideDate?: boolean}}).data;
    this.toggleAttribute('first-of-day', !!data && data.hideDate === false);
  };
}

const define = customElements.define.bind(customElements);
customElements.define = function(
    name: string, constructor: CustomElementConstructor,
    options?: ElementDefinitionOptions) {
  const getCss = SHEETS[name];
  if (getCss) {
    const prototype = constructor.prototype as LitPrototype;
    addSheets(prototype, sheetsOf(getCss()));
    if (name === 'downloads-item') {
      markFirstOfDay(prototype);
    }
  }
  define(name, constructor, options);
};

const root = document.documentElement;
root.toggleAttribute('compass-look', true);
// Compass UI's tokens (the corner radii) and window colors, the settings
// window's, which tokens.css maps upstream's variables onto. Linked before
// the page's own sheets, and holding its first paint.
for (const href of ['/compass_tokens.css', '/compass_ui/window_colors.css']) {
  const link = document.createElement('link');
  link.rel = 'stylesheet';
  link.href = href;
  link.setAttribute('blocking', 'render');
  document.head.prepend(link);
}
document.adoptedStyleSheets =
    [...document.adoptedStyleSheets, ...sheetsOf(getTokensCss())];

// The window's space's color tints the page and is its accent, as the
// settings window's (window_colors.css): null for a grey space.
const router = new PageLookPageCallbackRouter();
router.setSpaceColor.addListener((color: PageLookColor|null) => {
  if (color) {
    root.style.setProperty(
        '--space', `rgb(${color.red}, ${color.green}, ${color.blue})`);
  } else {
    root.style.removeProperty('--space');
  }
});
PageLookHandler.getRemote().setPage(router.$.bindNewPipeAndPassRemote());
