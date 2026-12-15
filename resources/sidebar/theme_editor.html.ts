// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {PaletteColor, PaletteGradient} from './colors.js';
import {i18n} from './i18n.js';
import type {SpaceColor} from './sidebar.mojom-webui.js';
import type {CompassThemeEditorElement, DialTick, ModeOption} from './theme_editor.js';

export function getHtml(this: CompassThemeEditorElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<div id="modes" role="radiogroup" aria-label="${i18n('themeEditorAppearance')}">
  ${this.modes_.map((mode: ModeOption) => html`
    <button class="mode" role="radio" data-appearance="${mode.appearance}"
        title="${mode.label}" aria-label="${mode.label}"
        aria-checked="${this.isMode_(mode)}" ?selected="${this.isMode_(mode)}"
        @click="${this.onModeClick_}">
      <compass-icon name="${this.getModeIcon_(mode)}"
          ?filled="${this.isMode_(mode)}"></compass-icon>
    </button>`)}
</div>
<div id="pad" role="group" aria-label="${i18n('themeEditorColors')}" style="${this.getPadStyle_()}"
    @pointerdown="${this.onPadPointerdown_}"
    @pointermove="${this.onPadPointermove_}"
    @pointerup="${this.onPadPointerup_}"
    @pointercancel="${this.onPadPointercancel_}">
  ${this.getColors_().map((color: SpaceColor, index: number) => html`
    <div class="dot" ?main="${index === 0}" data-index="${index}"
        role="slider" tabindex="0" aria-label="${this.getDotLabel_(index)}"
        aria-valuetext="${this.getHexLabel_(color)}"
        style="${this.getDotStyle_(color)}"
        @pointerdown="${this.onDotPointerdown_}"
        @keydown="${this.onDotKeydown_}">
    </div>`)}
  <div id="count" @pointerdown="${this.onCountPointerdown_}">
    <button id="removeColor" title="${i18n('themeEditorFewerColors')}"
        aria-label="${i18n('themeEditorFewerColors')}" ?disabled="${!this.canRemoveColor_()}"
        @click="${this.onRemoveColorClick_}">−</button>
    <button id="addColor" title="${i18n('themeEditorMoreColors')}"
        aria-label="${i18n('themeEditorMoreColors')}"
        ?disabled="${!this.canAddColor_()}"
        @click="${this.onAddColorClick_}">+</button>
  </div>
</div>
<div id="palette">
  <button class="page" title="${i18n('themeEditorColors')}"
      aria-label="${i18n('themeEditorColors')}"
      ?disabled="${this.isFirstPage_()}"
      @click="${this.onPreviousPageClick_}">
    <compass-icon name="back"></compass-icon>
  </button>
  <div id="swatches" role="group" aria-label="${i18n('themeEditorPalette')}">
    ${this.isFirstPage_() ? html`${this.paletteColors_.map(
        (entry: PaletteColor, index: number) => html`
      <button class="swatch" data-index="${index}" title="${entry.name}"
          aria-label="${entry.name}"
          aria-pressed="${this.isPaletteColor_(entry)}"
          ?selected="${this.isPaletteColor_(entry)}"
          style="--swatch: ${this.getSwatchCss_(entry.color)}"
          @click="${this.onPaletteColorClick_}">
      </button>`)}` : html`
      ${this.paletteGradients_.map(
          (gradient: PaletteGradient, index: number) => html`
        <button class="swatch" data-index="${index}" title="${gradient.name}"
            aria-label="${gradient.name}"
            aria-pressed="${this.isPaletteGradient_(gradient)}"
            ?selected="${this.isPaletteGradient_(gradient)}"
            style="--swatch: ${this.getGradientCss_(gradient)}"
            @click="${this.onPaletteGradientClick_}">
        </button>`)}
      <label class="swatch" id="customColor" title="${i18n('themeEditorAnyColor')}">
        <input type="color" aria-label="${i18n('themeEditorAnyColor')}"
            .value="${this.getCustomHex_()}"
            @input="${this.onCustomColorInput_}">
      </label>`}
  </div>
  <button class="page" title="${i18n('themeEditorGradients')}"
      aria-label="${i18n('themeEditorGradients')}"
      ?disabled="${!this.isFirstPage_()}"
      @click="${this.onNextPageClick_}">
    <compass-icon name="chevron"></compass-icon>
  </button>
</div>
<div id="controls">
  <div id="wave" role="slider" tabindex="0" aria-label="${i18n('themeEditorIntensity')}"
      title="${i18n('themeEditorIntensity')}" aria-valuemin="0" aria-valuemax="100"
      aria-valuenow="${this.getIntensityPercent_()}"
      @pointerdown="${this.onWavePointerdown_}"
      @pointermove="${this.onWavePointermove_}"
      @pointerup="${this.onSliderPointerup_}"
      @pointercancel="${this.onSliderPointercancel_}"
      @keydown="${this.onWaveKeydown_}">
    <svg viewBox="0 0 200 36" preserveAspectRatio="none" aria-hidden="true">
      <path class="wave-line" d="${this.getWavePath_()}"></path>
      <path class="track-line" d="${this.getTrackPath_()}"></path>
    </svg>
    <div id="waveThumb" style="${this.getThumbStyle_()}"></div>
  </div>
  <div id="dial" role="slider" tabindex="0" aria-label="${i18n('themeEditorGrain')}"
      title="${i18n('themeEditorGrain')}"
      aria-valuemin="0" aria-valuemax="100"
      aria-valuenow="${this.getGrainPercent_()}"
      @pointerdown="${this.onDialPointerdown_}"
      @pointermove="${this.onDialPointermove_}"
      @pointerup="${this.onSliderPointerup_}"
      @pointercancel="${this.onSliderPointercancel_}"
      @keydown="${this.onDialKeydown_}">
    ${this.getDialTicks_().map((tick: DialTick) => html`
      <span class="tick" ?lit="${tick.lit}"
          style="${this.getTickStyle_(tick)}"></span>`)}
    <div id="knob" style="${this.getKnobStyle_()}"></div>
  </div>
</div>
<div id="translucency" role="slider" tabindex="0" aria-label="${i18n('themeEditorTranslucency')}"
    title="${i18n('themeEditorTranslucency')}" aria-valuemin="0" aria-valuemax="100"
    aria-valuenow="${this.getTranslucencyPercent_()}"
    @pointerdown="${this.onTranslucencyPointerdown_}"
    @pointermove="${this.onTranslucencyPointermove_}"
    @pointerup="${this.onSliderPointerup_}"
    @pointercancel="${this.onSliderPointercancel_}"
    @keydown="${this.onTranslucencyKeydown_}">
  <compass-icon class="pane" name="translucency"></compass-icon>
  <div id="translucencyTrack">
    <div id="translucencyFill"
        style="${this.getTranslucencyFillStyle_()}"></div>
    <div id="translucencyThumb"
        style="${this.getTranslucencyThumbStyle_()}"></div>
  </div>
</div>
<!--_html_template_end_-->`;
  // clang-format on
}
