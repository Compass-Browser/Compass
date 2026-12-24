// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {SidebarBrowserProxy} from './browser_proxy.js';
import {getFaviconUrl} from './favicon.js';
import {i18n} from './i18n.js';
import {getCss} from './now_playing.css.js';
import {getHtml} from './now_playing.html.js';
import './compass_icon.js';
import type {NowPlaying} from './sidebar.mojom-webui.js';
import {NowPlayingAction} from './sidebar.mojom-webui.js';

// The "now playing" widgets at the bottom of the sidebar, as in Arc
// (docs/design/sidebar.md, "Now playing"): one card per tab that plays media
// (or paused it) and isn't shown in the window, nor in picture-in-picture.
// A card shows the tab's icon and the media's controls; its title row (with
// picture-in-picture and close) shows when the pointer is on it, or always
// when there are several cards, to tell them apart.
export class CompassNowPlayingElement extends CrLitElement {
  static get is() {
    return 'compass-now-playing';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      items: {type: Array},
      compact: {type: Boolean, reflect: true},
      onTop: {type: Boolean, attribute: 'on-top', reflect: true},
    };
  }

  accessor items: NowPlaying[] = [];
  // One line each, as tall as a tab (prefs::kCompactMiniPlayers).
  accessor compact: boolean = false;
  // Over the favorites instead of above the spaces (prefs::kMiniPlayersOnTop).
  accessor onTop: boolean = false;

  // A card's volume (0-100) while its slider is dragged: what the browser
  // sends back lags behind, and mustn't pull the knob back.
  private draggingVolume_ = new Map<string, number>();

  protected getPlayPauseLabel_(item: NowPlaying): string {
    return item.playing ? i18n('nowPlayingPause') : i18n('nowPlayingPlay');
  }

  protected getMuteLabel_(item: NowPlaying): string {
    return item.muted ? i18n('nowPlayingUnmute') : i18n('nowPlayingMute');
  }

  // The tab's site, under the title, without "www.".
  protected getSite_(item: NowPlaying): string {
    try {
      return new URL(item.url).hostname.replace(/^www\./, '');
    } catch {
      return '';
    }
  }

  protected getFaviconUrl_(item: NowPlaying): string {
    return getFaviconUrl(item.url, 32, null);
  }

  protected act_(e: Event, action: NowPlayingAction) {
    e.stopPropagation();
    const id = (e.currentTarget as HTMLElement).closest<HTMLElement>(
                                                   '.card')!.dataset['id']!;
    SidebarBrowserProxy.getInstance().handler.actOnNowPlaying(id, action);
  }

  protected onShowTabClick_(e: Event) {
    this.act_(e, NowPlayingAction.kShowTab);
  }

  protected onPlayPauseClick_(e: Event) {
    const item = this.getItem_(e);
    this.act_(e, item?.playing ? NowPlayingAction.kPause :
                                 NowPlayingAction.kPlay);
  }

  protected onPreviousClick_(e: Event) {
    this.act_(e, NowPlayingAction.kPreviousTrack);
  }

  protected onNextClick_(e: Event) {
    this.act_(e, NowPlayingAction.kNextTrack);
  }

  protected onMuteClick_(e: Event) {
    const item = this.getItem_(e);
    this.act_(e, item?.muted ? NowPlayingAction.kUnmute :
                               NowPlayingAction.kMute);
  }

  protected getVolume_(item: NowPlaying): number {
    return this.draggingVolume_.get(item.id) ?? Math.round(item.volume * 100);
  }

  protected onVolumeInput_(e: Event) {
    const input = e.currentTarget as HTMLInputElement;
    const id = input.closest<HTMLElement>('.card')!.dataset['id']!;
    const value = Number(input.value);
    this.draggingVolume_.set(id, value);
    input.style.setProperty('--level', `${value}%`);
    SidebarBrowserProxy.getInstance().handler.setNowPlayingVolume(
        id, value / 100);
  }

  protected onVolumeChange_(e: Event) {
    const input = e.currentTarget as HTMLInputElement;
    const id = input.closest<HTMLElement>('.card')!.dataset['id']!;
    this.draggingVolume_.delete(id);
    this.requestUpdate();
  }

  protected onPictureInPictureClick_(e: Event) {
    this.act_(e, NowPlayingAction.kPictureInPicture);
  }

  protected onCloseClick_(e: Event) {
    this.act_(e, NowPlayingAction.kDismiss);
  }

  private getItem_(e: Event): NowPlaying|undefined {
    const id = (e.currentTarget as HTMLElement).closest<HTMLElement>(
                                                   '.card')!.dataset['id'];
    return this.items.find(item => item.id === id);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-now-playing': CompassNowPlayingElement;
  }
}

customElements.define(CompassNowPlayingElement.is, CompassNowPlayingElement);
