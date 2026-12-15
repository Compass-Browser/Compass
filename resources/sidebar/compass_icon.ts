// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Compass's WebUI icons: the Solar icons of ui/solar_icons/webui.json
// (solar_icons.ts, generated; docs/design/icons.md), drawn by
// <compass-icon name="..."> or, outside a template, by createIconSvg().
// Linear icons are strokes, Bold ones fills, both in currentColor.

import {SOLAR_ICONS} from './solar_icons.js';
import type {SolarIconName} from './solar_icons.js';

export type IconName = SolarIconName;

export const ICON_VIEW_BOX = '0 0 24 24';

const SVG_NS = 'http://www.w3.org/2000/svg';

// An icon's body is plain SVG markup that tools/solar_icons.py checked
// (elements and quoted attributes only). It's built with createElementNS,
// not innerHTML: WebUI pages only take Trusted Types there.
const TAG = /<(\/?)([a-zA-Z]+)((?:\s+[a-zA-Z:-]+="[^"]*")*)\s*(\/?)>/g;
const ATTRIBUTE = /([a-zA-Z:-]+)="([^"]*)"/g;

const svgs = new Map<string, SVGSVGElement>();

function appendBody(svg: SVGSVGElement, body: string) {
  const open: Element[] = [svg];
  for (const [, closing, tag, attributes, selfClosing] of body.matchAll(TAG)) {
    if (closing) {
      open.pop();
      continue;
    }
    const element = document.createElementNS(SVG_NS, tag!);
    for (const [, key, value] of (attributes ?? '').matchAll(ATTRIBUTE)) {
      element.setAttribute(key!, value!);
    }
    open[open.length - 1]!.append(element);
    if (!selfClosing) {
      open.push(element);
    }
  }
}

export function hasIcon(name: string): name is IconName {
  return Object.hasOwn(SOLAR_ICONS, name);
}

// The icon |name| (or, with |filled|, its Bold "-filled" twin when it has
// one) as a new <svg> with a 24 × 24 view box; an empty one for a name
// that isn't an icon. Its size is the page's to set.
export function createIconSvg(name: string, filled = false): SVGSVGElement {
  if (filled && hasIcon(`${name}-filled`)) {
    name = `${name}-filled`;
  }
  let svg = svgs.get(name);
  if (!svg) {
    svg = document.createElementNS(SVG_NS, 'svg');
    svg.setAttribute('viewBox', ICON_VIEW_BOX);
    svg.setAttribute('aria-hidden', 'true');
    if (hasIcon(name)) {
      appendBody(svg, SOLAR_ICONS[name]);
    }
    svgs.set(name, svg);
  }
  return svg.cloneNode(true) as SVGSVGElement;
}

// The icon as an image URL, for an <img>, a page's favicon or a CSS
// background: drawn in |color|, or |darkColor| when the system is dark, a
// Linear icon's lines |stroke| wide (in the view box's units, as
// --icon-stroke), |size| pixels square if given (a background's size).
export function iconDataUrl(
    name: IconName, color: string, darkColor: string, stroke = 1.5,
    size?: number): string {
  const dimensions = size ? ` width="${size}" height="${size}"` : '';
  return 'data:image/svg+xml,' +
      encodeURIComponent(
          `<svg xmlns="${SVG_NS}" viewBox="${ICON_VIEW_BOX}"${dimensions}>` +
          `<style>svg{color:${color}}[stroke-width]{stroke-width:${stroke}}` +
          `@media (prefers-color-scheme:dark){svg{color:${darkColor}}}` +
          `</style>${SOLAR_ICONS[name]}</svg>`);
}

// Its size is --icon-size (or the host's own width and height); a Linear
// icon's stroke is --icon-stroke, in the view box's units (Solar's 1.5 by
// default: thicker reads better at small sizes).
function iconStyle(defaultSize: string): string {
  return `
:host {
  display: inline-block;
  flex: none;
  height: var(--icon-size, ${defaultSize});
  line-height: 0;
  vertical-align: middle;
  width: var(--icon-size, ${defaultSize});
}

svg {
  display: block;
  fill: currentColor;
  height: 100%;
  overflow: visible;
  width: 100%;
}

[stroke-width] {
  stroke-width: var(--icon-stroke, 1.5);
}
`;
}

// <compass-icon name="close">: an icon of SOLAR_ICONS, in currentColor.
// With the filled attribute, its Bold twin ("<name>-filled") if it has one,
// for a selected or active state. Drawn in a shadow root: children of its
// own would shift the nodes of a Lit template being cloned around it, and
// Lit would put its parts in the wrong places.
export class CompassIconElement extends HTMLElement {
  static get observedAttributes() {
    return ['name', 'filled'];
  }

  // The size it has when the page sets none.
  protected static defaultSize = '24px';

  private drawn_: string|null = null;

  constructor() {
    super();
    const root = this.attachShadow({mode: 'open'});
    const style = document.createElement('style');
    style.textContent =
        iconStyle((this.constructor as typeof CompassIconElement).defaultSize);
    root.append(style);
  }

  attributeChangedCallback() {
    const name = this.getAttribute('name') || '';
    const filled = this.hasAttribute('filled');
    const key = `${name}${filled ? ':filled' : ''}`;
    if (key === this.drawn_) {
      return;
    }
    this.drawn_ = key;
    const svg = createIconSvg(name, filled);
    const old = this.shadowRoot!.querySelector('svg');
    if (old) {
      old.replaceWith(svg);
    } else {
      this.shadowRoot!.append(svg);
    }
  }
}

customElements.define('compass-icon', CompassIconElement);

declare global {
  interface HTMLElementTagNameMap {
    'compass-icon': CompassIconElement;
  }
}
