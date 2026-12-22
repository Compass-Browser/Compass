// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './compass_icon.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss} from './glyph_picker.css.js';
import {getHtml} from './glyph_picker.html.js';
import {SPACE_GLYPH_CATEGORIES, SPACE_GLYPHS} from './space_glyphs.js';
import type {SpaceGlyph, SpaceGlyphCategory} from './space_glyphs.js';
import {glyphLabel} from './space_icons.js';

// A category with the glyphs shown in it.
export interface GlyphSection {
  category: SpaceGlyphCategory;
  label: string;
  glyphs: SpaceGlyph[];
}

// Lower case without accents, so "creativita" finds "Creatività".
function fold(text: string): string {
  return text.normalize('NFD').replace(/\p{Diacritic}/gu, '').toLowerCase();
}

function wordsOf(text: string): string[] {
  return fold(text).split(/[^\p{L}\p{N}]+/u).filter(word => word);
}

// Whether |word| answers |query|: starts with it, or has it anywhere in
// Chinese, which doesn't space its words.
function matchesWord(word: string, query: string): boolean {
  return word.startsWith(query) ||
      (/\p{Script=Han}/u.test(query) && word.includes(query));
}

// Each glyph's words for search: its label in the page's language and in
// English, its name, and its category's label (both languages).
let searchWords: Map<string, string[]>|null = null;

function getSearchWords(glyph: SpaceGlyph): string[] {
  if (!searchWords) {
    const categories = new Map(SPACE_GLYPH_CATEGORIES.map(c => [c.id, c]));
    searchWords = new Map(SPACE_GLYPHS.map(g => {
      const category = categories.get(g.category);
      const texts = [
        g.label.en,
        glyphLabel(g.label),
        g.name,
        category?.label.en ?? '',
        category ? glyphLabel(category.label) : '',
      ];
      return [g.name, wordsOf(texts.join(' '))];
    }));
  }
  return searchWords.get(glyph.name) ?? [];
}

// Picks a glyph for a space's icon (docs/design/spaces.md, "Space icons"):
// a search field, then every glyph of ui/space_glyphs/space_glyphs.json in
// its category's section, or the search's results in theirs. The glyphs
// are one radio group: Tab reaches the chosen one (or the first), arrows
// move between them, Enter or Space picks. Fires 'glyph-pick' with {name}.
// Enter in the search field picks the first result; Esc there clears the
// search first.
export class CompassGlyphPickerElement extends CrLitElement {
  static get is() {
    return 'compass-glyph-picker';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      // The space's glyph's name, shown as picked.
      selected: {type: String},
      query_: {type: String},
      sections_: {type: Array},
    };
  }

  accessor selected: string = '';
  protected accessor query_: string = '';
  protected accessor sections_: GlyphSection[] = this.findSections_();

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    const changedPrivate = changed as Map<PropertyKey, unknown>;
    if (changedPrivate.has('query_')) {
      this.sections_ = this.findSections_();
    }
  }

  override firstUpdated(changed: PropertyValues<this>) {
    super.firstUpdated(changed);
    this.focusSearch();
    // The chosen glyph in view.
    const chosen = this.shadowRoot.querySelector<HTMLElement>(
        '.glyph[aria-checked="true"]');
    chosen?.scrollIntoView({block: 'center'});
  }

  focusSearch() {
    this.shadowRoot.querySelector<HTMLInputElement>('#search')?.focus();
  }

  // The categories with their glyphs, or with the search's results (empty
  // ones left out).
  private findSections_(): GlyphSection[] {
    const query = wordsOf(this.query_);
    const matches = (glyph: SpaceGlyph) => query.every(
        q => getSearchWords(glyph).some(word => matchesWord(word, q)));
    return SPACE_GLYPH_CATEGORIES
        .map(category => ({
               category,
               label: glyphLabel(category.label),
               glyphs: SPACE_GLYPHS.filter(
                   glyph => glyph.category === category.id &&
                       (query.length === 0 || matches(glyph))),
             }))
        .filter(section => section.glyphs.length > 0);
  }

  protected getLabel_(glyph: SpaceGlyph): string {
    return glyphLabel(glyph.label);
  }

  protected isSelected_(glyph: SpaceGlyph): boolean {
    return glyph.name === this.selected;
  }

  // The radio group's one tab stop: the chosen glyph, or the first shown.
  protected getTabIndex_(glyph: SpaceGlyph): number {
    const shown = this.sections_.flatMap(section => section.glyphs);
    const stop = shown.find(g => g.name === this.selected) ?? shown[0];
    return glyph === stop ? 0 : -1;
  }

  protected isEmpty_(): boolean {
    return this.sections_.length === 0;
  }

  protected onSearchInput_(e: Event) {
    this.query_ = (e.target as HTMLInputElement).value;
    this.shadowRoot.querySelector('#list')?.scrollTo(0, 0);
  }

  protected onSearchKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter') {
      const first = this.sections_[0]?.glyphs[0];
      if (first) {
        this.pick_(first.name);
      }
    } else if (e.key === 'ArrowDown') {
      e.preventDefault();
      this.getCells_()[0]?.focus();
    } else if (e.key === 'Escape' && this.query_) {
      // Clears the search first; the next Esc is the host's.
      e.stopPropagation();
      e.preventDefault();
      this.query_ = '';
      (e.target as HTMLInputElement).value = '';
    }
  }

  protected onGlyphClick_(e: Event) {
    this.pick_((e.currentTarget as HTMLElement).dataset['glyph']!);
  }

  // Left and right go to the previous and next glyph, across sections; up
  // and down to the nearest glyph of the row above or below. Up from the
  // first row goes back to the search field.
  protected onListKeydown_(e: KeyboardEvent) {
    const cells = this.getCells_();
    const index = cells.indexOf(e.target as HTMLElement);
    if (index === -1) {
      return;
    }
    let next: HTMLElement|null|undefined;
    switch (e.key) {
      case 'ArrowLeft':
      case 'ArrowRight': {
        const rtl = getComputedStyle(this).direction === 'rtl';
        const forward = (e.key === 'ArrowRight') !== rtl;
        next = cells[index + (forward ? 1 : -1)];
        break;
      }
      case 'ArrowUp':
      case 'ArrowDown':
        next = this.findInNextRow_(cells, index, e.key === 'ArrowDown');
        if (!next && e.key === 'ArrowUp') {
          e.preventDefault();
          this.focusSearch();
          return;
        }
        break;
      case 'Home':
        next = cells[0];
        break;
      case 'End':
        next = cells[cells.length - 1];
        break;
      default:
        return;
    }
    e.preventDefault();
    if (next) {
      next.focus();
      next.scrollIntoView({block: 'nearest'});
    }
  }

  private getCells_(): HTMLElement[] {
    return Array.from(
        this.shadowRoot.querySelectorAll<HTMLElement>('#list .glyph'));
  }

  // The glyph of the row below (or above) |index|'s closest to it across.
  private findInNextRow_(cells: HTMLElement[], index: number, down: boolean):
      HTMLElement|null {
    const from = cells[index]!.getBoundingClientRect();
    const center = from.left + from.width / 2;
    let rowTop: number|null = null;
    let best: HTMLElement|null = null;
    let bestDistance = Infinity;
    const step = down ? 1 : -1;
    for (let i = index + step; i >= 0 && i < cells.length; i += step) {
      const rect = cells[i]!.getBoundingClientRect();
      if (Math.abs(rect.top - from.top) < 1) {
        continue;
      }
      if (rowTop === null) {
        rowTop = rect.top;
      } else if (Math.abs(rect.top - rowTop) >= 1) {
        break;
      }
      const distance = Math.abs(rect.left + rect.width / 2 - center);
      if (distance < bestDistance) {
        bestDistance = distance;
        best = cells[i]!;
      }
    }
    return best;
  }

  private pick_(name: string) {
    this.fire('glyph-pick', {name});
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-glyph-picker': CompassGlyphPickerElement;
  }
}

customElements.define(
    CompassGlyphPickerElement.is, CompassGlyphPickerElement);
