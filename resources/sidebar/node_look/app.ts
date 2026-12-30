// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://compass-node-look/?id=<node>: a folder's or divider's color (the
// palette's, or any) and icon (a glyph from the grid or the glyph picker, or
// an emoji from the emoji picker, both in the bubble's place), in a bubble
// beside its row (docs/design/sidebar.md, "Icon and color"). Edits go to the
// browser as they're made; the node comes back from it (NodeChanged()).

import '/compass_ui/emoji_picker.js';
import '../glyph_picker.js';
import '../compass_icon.js';

import {ColorChangeUpdater} from '//resources/cr_components/color_change_listener/colors_css_updater.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {applyBubbleLook} from '../bubble_look.js';
import type {PaletteColor} from '../colors.js';
import {colorToCss, colorToHex, CUSTOM_COLOR_MS, hexToColor, sameColor, SPACE_COLORS} from '../colors.js';
import {i18n} from '../i18n.js';
import type {NodeLook} from '../node_look.mojom-webui.js';
import type {SpaceColor} from '../sidebar.mojom-webui.js';
import type {SpaceGlyph} from '../space_glyphs.js';
import {findSpaceGlyph, glyphLabel, QUICK_SPACE_GLYPHS} from '../space_icons.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import {NodeLookBrowserProxy} from './browser_proxy.js';

// What the bubble shows: the choices, or the emoji or glyph picker in their
// place.
export type View = 'main'|'emoji'|'glyph';

export class CompassNodeLookAppElement extends CrLitElement {
  static get is() {
    return 'compass-node-look-app';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      node_: {type: Object},
      view_: {type: String},
    };
  }

  protected accessor node_: NodeLook|null = null;
  protected accessor view_: View = 'main';
  // Without grey, which stands for none here.
  protected readonly colors_: PaletteColor[] =
      SPACE_COLORS.filter(entry => entry.color);
  protected readonly quickGlyphs_: SpaceGlyph[] = QUICK_SPACE_GLYPHS;

  private readonly proxy_ = NodeLookBrowserProxy.getInstance();
  private shown_ = false;
  // The color being dragged in the picker, sent at most every
  // CUSTOM_COLOR_MS.
  private pendingColor_: SpaceColor|null = null;
  private colorTimer_: number|null = null;

  override connectedCallback() {
    super.connectedCallback();
    ColorChangeUpdater.forDocument().start();
    this.proxy_.callbackRouter.nodeChanged.addListener(() => this.loadNode_());
    window.matchMedia('(prefers-color-scheme: dark)')
        .addEventListener('change', () => this.applyLook_());
    document.addEventListener('keydown', this.onKeydown_);
    this.start_();
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    document.removeEventListener('keydown', this.onKeydown_);
  }

  private async start_() {
    await this.applyLook_();
    await this.loadNode_();
    await this.updateComplete;
    if (!this.shown_) {
      this.shown_ = true;
      this.proxy_.handler.showUI();
    }
  }

  private async applyLook_() {
    const {look} = await this.proxy_.handler.getLook();
    applyBubbleLook(look);
  }

  private async loadNode_() {
    const {node} = await this.proxy_.handler.getNode();
    this.node_ = node;
    if (!node) {
      this.proxy_.handler.close();
    }
  }

  // Esc goes back from a picker (whose own Esc clears its search first), and
  // closes the bubble from the choices.
  private onKeydown_ = (e: KeyboardEvent) => {
    if (e.key !== 'Escape' || e.defaultPrevented) {
      return;
    }
    e.preventDefault();
    if (this.view_ !== 'main') {
      this.view_ = 'main';
    } else {
      this.proxy_.handler.close();
    }
  };

  protected getTitle_(): string {
    return this.node_!.title || i18n('sidebarDivider');
  }

  protected onCloseClick_() {
    this.proxy_.handler.close();
  }

  protected onBackClick_() {
    this.view_ = 'main';
  }

  // The color ----------------------------------------------------------------

  // |color| null stands for none.
  protected isColor_(color: SpaceColor|null): boolean {
    return sameColor(this.node_!.color, color);
  }

  protected isCustomColor_(): boolean {
    return !!this.node_!.color &&
        !this.colors_.some(entry => this.isColor_(entry.color));
  }

  protected getColorStyle_(color: SpaceColor|null): string {
    return `--swatch: ${colorToCss(color)}`;
  }

  // The rainbow, until the color is one of the user's own.
  protected getCustomStyle_(): string {
    return this.isCustomColor_() ? this.getColorStyle_(this.node_!.color) : '';
  }

  protected getCustomHex_(): string {
    return colorToHex(this.node_!.color);
  }

  // The chosen glyph's color.
  protected getIconStyle_(): string {
    const color = this.node_!.color;
    return color ? `--chosen: ${colorToCss(color)}` : '';
  }

  protected onNoColorClick_() {
    this.setColor_(null);
  }

  protected onColorClick_(e: Event) {
    const index = Number((e.currentTarget as HTMLElement).dataset['index']);
    this.setColor_(this.colors_[index]!.color);
  }

  private setColor_(color: SpaceColor|null) {
    if (this.colorTimer_ !== null) {
      clearTimeout(this.colorTimer_);
      this.colorTimer_ = null;
    }
    this.proxy_.handler.setColor(color);
  }

  protected onCustomColorInput_(e: Event) {
    const color = hexToColor((e.target as HTMLInputElement).value);
    if (!color) {
      return;
    }
    this.pendingColor_ = color;
    this.colorTimer_ ??= setTimeout(() => {
      this.colorTimer_ = null;
      this.proxy_.handler.setColor(this.pendingColor_);
    }, CUSTOM_COLOR_MS);
  }

  // The icon -----------------------------------------------------------------

  protected getNoIconLabel_(): string {
    return this.node_!.divider ? i18n('spaceEditorNoIcon') :
                                 i18n('nodeLookFolderIcon');
  }

  // |symbol| '' stands for no icon.
  protected isIcon_(symbol: string): boolean {
    const icon = this.node_!.icon;
    return symbol ? icon?.symbol === symbol : !icon;
  }

  protected getGlyphLabel_(glyph: SpaceGlyph): string {
    return glyphLabel(glyph.label);
  }

  // The node's glyph when the grid doesn't offer it (the glyph picker's
  // button shows it), else null.
  protected getOtherGlyph_(): SpaceGlyph|null {
    const name = this.getSymbol_();
    if (!name || this.quickGlyphs_.some(glyph => glyph.name === name)) {
      return null;
    }
    return findSpaceGlyph(name);
  }

  protected getSymbol_(): string {
    return this.node_!.icon?.symbol ?? '';
  }

  protected getEmoji_(): string {
    return this.node_!.icon?.emoji ?? '';
  }

  protected onSymbolClick_(e: Event) {
    const name = (e.currentTarget as HTMLElement).dataset['symbol'];
    this.proxy_.handler.setIcon(name ? {symbol: name} : null);
  }

  protected onEmojiClick_() {
    this.view_ = 'emoji';
  }

  protected onGlyphClick_() {
    this.view_ = 'glyph';
  }

  protected onGlyphPick_(e: CustomEvent<{name: string}>) {
    this.proxy_.handler.setIcon({symbol: e.detail.name});
    this.view_ = 'main';
  }

  protected onEmojiPick_(e: CustomEvent<{emoji: string}>) {
    this.proxy_.handler.setIcon({emoji: e.detail.emoji});
    this.view_ = 'main';
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-node-look-app': CompassNodeLookAppElement;
  }
}

customElements.define(CompassNodeLookAppElement.is, CompassNodeLookAppElement);
