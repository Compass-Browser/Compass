// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {SidebarBrowserProxy} from './browser_proxy.js';
import {getFaviconUrl} from './favicon.js';
import {i18n, i18nPlural} from './i18n.js';
import {getHtml} from './node.html.js';
import './compass_icon.js';
import type {IconName} from './compass_icon.js';
import type {LiveFolderState, Node} from './sidebar.mojom-webui.js';
import {AudioState, NodeType} from './sidebar.mojom-webui.js';
import {findSpaceGlyph} from './space_icons.js';

// Cmd selects on macOS, Ctrl elsewhere (as the settings window's keys).
const IS_MAC = navigator.userAgent.includes('Mac OS X');

// A double click right after a favicon's click went back is part of it.
export const WENT_BACK_MS = 1000;

// A node with its live folder's state, which comes apart from the tree
// (Page.LiveFolderStateChanged()).
export type LiveNode = Node&{liveState?: LiveFolderState};

// Whether |node| is a tab tree the sidebar draws as one (docs/design/
// sidebar.md, "Tree-style tabs"): its first entry, a tab or a split, as its
// row, and the rest under it.
export function isTabTree(node: Node|null|undefined): boolean {
  const head = node?.children[0];
  return !!node && node.type === NodeType.kFolder && node.tabTree && !!head &&
      (head.type === NodeType.kTab || head.type === NodeType.kSplit);
}

// The entries Pinned shows (docs/design/sidebar.md, "Folding Pinned
// away"): all of them, or, folded away, only the entry of the window's tab
// (its split, for a pane) if that's in Pinned, at any depth.
export function getShownPinned(
    pinned: Node|null, collapsed: boolean, activeId: string|null): Node[] {
  if (!pinned) {
    return [];
  }
  if (!collapsed) {
    return pinned.children;
  }
  if (!activeId) {
    return [];
  }
  const find = (parent: Node): Node|null => {
    for (const child of parent.children) {
      if (child.id === activeId) {
        return parent.type === NodeType.kSplit ? parent : child;
      }
      const found = find(child);
      if (found) {
        return found;
      }
    }
    return null;
  };
  const entry = find(pinned);
  return entry ? [entry] : [];
}

// One sidebar entry: a tab, a split (its panes in a row) or a folder (its
// children, indented). Renders into the light DOM, so the app's styles and
// drag and drop handling apply to the rows of the whole tree.
//
// Entries carry the `row` class and a `data-node-id`; the app finds drop
// targets by them. A split's panes aren't rows: a split moves as one entry.
// Tabs (panes included) and folder rows take keyboard focus; the app moves it
// between them.
export class CompassSidebarNodeElement extends CrLitElement {
  static get is() {
    return 'compass-sidebar-node';
  }

  override render() {
    return getHtml.bind(this)();
  }

  override createRenderRoot() {
    return this;
  }

  static override get properties() {
    return {
      // The app updates nodes in place, so a render of the parent always
      // re-renders its children.
      node: {type: Object, hasChanged: () => true},
      activeId: {type: String},
      // The entries selected together (docs/design/sidebar.md, "Selecting
      // several entries"): tabs and splits. A new set at each change.
      selectedIds: {type: Object},
      // Whose icons the entries show: the tree's profile.
      profileId: {type: String},
      // In the Pinned section, where × on an unloaded entry asks for a
      // second click.
      pinned: {type: Boolean},
      // The tab tree this entry heads (docs/design/sidebar.md, "Tree-style
      // tabs"), or null: its row gets the tree's disclosure, and dragging it
      // drags the tree.
      tree: {type: Object, hasChanged: () => true},
      editingId_: {type: String, state: true},
      armedCloseId_: {type: String, state: true},
    };
  }

  accessor node: Node|null = null;
  accessor activeId: string|null = null;
  accessor selectedIds: Set<string> = new Set();
  accessor profileId: string|null = null;
  accessor pinned: boolean = false;
  accessor tree: Node|null = null;
  // The node whose name shows as an input: this folder or tab, or a pane.
  protected accessor editingId_: string|null = null;
  // The unloaded pinned entry whose × was clicked once: a second click
  // removes it.
  protected accessor armedCloseId_: string|null = null;
  private disarmTimer_: number|null = null;
  // The tab whose favicon last went back to its pinned URL, and when.
  private wentBack_: {id: string, time: number}|null = null;

  override disconnectedCallback() {
    super.disconnectedCallback();
    this.disarmClose_();
  }

  // What the folder styles (app.css, "Folder style") go by: whether this is
  // a folder, and its color, which is the element's own, not what a folder
  // around it has.
  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    const color = this.isFolder_() ? this.node!.color : '';
    this.toggleAttribute('folder', this.isFolder_());
    this.toggleAttribute('folder-color', !!color);
    if (color) {
      this.style.setProperty('--folder-color', color);
    } else {
      this.style.removeProperty('--folder-color');
    }
  }

  protected isDivider_(): boolean {
    return this.node?.type === NodeType.kDivider;
  }

  // The icon the user gave this folder or divider: a Solar icon's name, or
  // null for none, an emoji, or a glyph this version doesn't know.
  protected getOwnGlyph_(): IconName|null {
    const symbol = this.node?.icon?.symbol;
    return symbol ? findSpaceGlyph(symbol)?.icon ?? null : null;
  }

  protected getOwnEmoji_(): string {
    return this.node?.icon?.emoji ?? '';
  }

  protected hasOwnIcon_(): boolean {
    return !!this.getOwnGlyph_() || !!this.getOwnEmoji_();
  }

  protected onDividerDblclick_(e: Event) {
    e.stopPropagation();
    this.startRename(this.node!.id);
  }

  protected isTab_(): boolean {
    return this.node?.type === NodeType.kTab;
  }

  protected isSplit_(): boolean {
    return this.node?.type === NodeType.kSplit;
  }

  // A live folder's refreshing and error, which the app keeps on the node.
  protected liveState_(): LiveFolderState {
    return (this.node as LiveNode | null)?.liveState ??
        {refreshing: false, error: ''};
  }

  // The plugin's icon, painted in the text color.
  // A folder's color (#35), or none.
  protected folderIconStyle_(): string {
    const color = this.node?.color;
    return color ? `color: ${color}` : '';
  }

  protected liveIconStyle_(): string {
    const url = this.node?.liveFolder?.iconUrl;
    return url ? `--live-icon: url("${url}")` : '';
  }

  // How many of a live folder's entries are new.
  protected unseenCount_(): number {
    return this.node?.liveFolder ?
        this.getChildren_().filter(child => child.unseen).length :
        0;
  }

  protected isFolder_(): boolean {
    return this.node?.type === NodeType.kFolder && !this.isTabTree_();
  }

  // A tab tree with a head to draw, in Today; one without, or in Pinned
  // (where another client may leave one), shows as a folder.
  protected isTabTree_(): boolean {
    return !this.pinned && isTabTree(this.node);
  }

  // A tab tree's first entry, which its row is.
  protected getTreeHead_(): Node|null {
    return this.getChildren_()[0] ?? null;
  }

  // Whether the tree this entry heads has entries under it.
  protected hasTreeChildren_(): boolean {
    return !!this.tree && this.tree.children.length > 1;
  }

  // The head row's aria-expanded, or null where it has none.
  protected getTreeExpanded_(): string|null {
    return this.hasTreeChildren_() ? String(!this.tree!.collapsed) : null;
  }

  protected onTreeToggleClick_(e: Event) {
    // Not the row's click, which would activate the tab.
    e.stopPropagation();
    this.fire('folder-toggle', this.tree!.id);
  }

  protected onTreeToggleDblclick_(e: Event) {
    e.stopPropagation();
  }

  protected isActive_(node: Node): boolean {
    return node.id === this.activeId;
  }

  protected isCollapsed_(): boolean {
    return !!this.node?.collapsed;
  }

  protected getChildren_(): Node[] {
    return this.node?.children ?? [];
  }

  // What the row shows: the user's name, else Claude's short title
  // (docs/design/ai-sidebar.md, "Shorter tab titles"), else the title.
  protected getTitle_(node: Node): string {
    return node.customTitle || node.shortTitle || this.getFullTitle_(node);
  }

  // The row's tooltip and what Rename starts from: never the short title.
  protected getFullTitle_(node: Node): string {
    return node.customTitle || node.title || node.url ||
        i18n('sidebarNewTab');
  }

  protected isEditing_(node: Node): boolean {
    return node.id === this.editingId_;
  }

  // A loaded pinned tab's button only unloads it: the entry stays.
  private unloads_(node: Node): boolean {
    return this.pinned && node.live;
  }

  protected getCloseLabel_(node: Node): string {
    if (this.unloads_(node)) {
      return i18n('nodeUnloadTab');
    }
    return node.live ? i18n('nodeCloseTab') : i18n('remove');
  }

  // − where the button unloads, × where it closes or removes.
  protected getCloseIcon_(node: Node): IconName {
    return this.unloads_(node) ? 'minus' : 'close';
  }

  protected isCloseArmed_(node: Node): boolean {
    return node.id === this.armedCloseId_;
  }

  protected getCloseTitle_(node: Node): string {
    return this.isCloseArmed_(node) ?
        (node.live ? i18n('nodeClickAgainToClose') :
                     i18n('nodeClickAgainToRemove')) :
        this.getCloseLabel_(node);
  }

  protected getDeleteFolderTitle_(): string {
    return this.isCloseArmed_(this.node!) ? i18n('nodeClickAgainToDelete') :
                                            i18n('nodeDeleteFolder');
  }

  // A speaker shows on a tab that plays sound, crossed out on a muted one
  // (docs/design/sidebar.md, "Sound").
  protected hasAudio_(node: Node): boolean {
    return node.live && node.audio !== AudioState.kNone;
  }

  protected isMuted_(node: Node): boolean {
    return node.audio === AudioState.kMuted;
  }

  protected getAudioLabel_(node: Node): string {
    return this.isMuted_(node) ? i18n('sidebarUnmuteTab') :
                                 i18n('sidebarMuteTab');
  }

  protected getBadgeLabel_(node: Node): string {
    return node.badgeCount < 0 ?
        i18n('sidebarNewNotifications') :
        i18nPlural('sidebarNotifications', node.badgeCount);
  }

  protected getUnseenLabel_(count: number): string {
    return i18nPlural('nodeUnseen', count);
  }

  // A pinned tab shows its pinned URL's icon wherever it navigates: it
  // changes only when the user sets another pinned URL (sidebar.md, "Pinned
  // URL").
  protected getFaviconUrl_(node: Node): string {
    return getFaviconUrl(node.savedUrl || node.url, 16, this.profileId);
  }

  // A pinned tab on another page than its pinned URL.
  protected isAwayFromSavedUrl_(node: Node): boolean {
    return !!node.savedUrl && !!node.url && node.url !== node.savedUrl;
  }

  protected getNodeId_(e: Event): string {
    return (e.currentTarget as HTMLElement).dataset['nodeId']!;
  }

  // A click shows the tab. With Shift (a range) or Cmd (Ctrl on Windows and
  // Linux; on macOS Ctrl+click is the context menu) it only selects: the app
  // keeps the selection (docs/design/sidebar.md, "Selecting several
  // entries").
  protected onTabClick_(e: MouseEvent) {
    const toggle = IS_MAC ? e.metaKey : e.ctrlKey;
    this.fire('tab-click', {
      id: this.getNodeId_(e),
      range: e.shiftKey,
      toggle,
    });
  }

  // Whether |node| (a tab or split row) is selected.
  protected isSelected_(node: Node): boolean {
    return this.selectedIds.has(node.id);
  }

  // This node, or one of its panes.
  private findNode_(id: string): Node|undefined {
    return this.node?.id === id ?
        this.node :
        this.getChildren_().find(pane => pane.id === id);
  }

  // Clicking the speaker mutes the tab, or unmutes it.
  protected onAudioClick_(e: Event) {
    e.stopPropagation();
    const id = this.getNodeId_(e);
    const node = this.findNode_(id);
    if (node) {
      SidebarBrowserProxy.getInstance().handler.setNodeMuted(
          id, !this.isMuted_(node));
    }
  }

  protected onAudioDblclick_(e: Event) {
    // Quick clicks on the speaker don't rename the tab.
    e.stopPropagation();
  }

  // A loaded pinned tab unloads on the first click of its ×: the entry
  // stays (and Cmd+Z reopens the tab). An unloaded one is removed on the
  // second click (a double click does it), so a stray click doesn't lose
  // it: the first arms the button for a few seconds, or until the pointer
  // leaves it.
  protected onCloseClick_(e: Event) {
    e.stopPropagation();
    this.close_(this.getNodeId_(e));
  }

  // A middle click on a tab or a pane does what its button does, by the same
  // rules: an unloaded pinned entry goes on the second one.
  protected onTabAuxclick_(e: MouseEvent) {
    if (e.button !== 1 || this.isInNameField_(e)) {
      return;
    }
    e.preventDefault();
    e.stopPropagation();
    this.close_(this.getNodeId_(e));
  }

  // A middle press doesn't start autoscrolling the list (Windows, Linux) or
  // paste (Linux).
  protected onTabMousedown_(e: MouseEvent) {
    if (e.button === 1 && !this.isInNameField_(e)) {
      e.preventDefault();
    }
  }

  // A middle click armed the row: leaving it disarms, as leaving × does.
  protected onTabPointerleave_(e: PointerEvent) {
    if (this.armedCloseId_ === this.getNodeId_(e)) {
      this.disarmClose_();
    }
  }

  private isInNameField_(e: Event): boolean {
    return !!(e.target as Element).closest('.title-input');
  }

  private close_(id: string) {
    if (this.pinned && !this.findNode_(id)?.live &&
        this.armedCloseId_ !== id) {
      this.armClose_(id);
      return;
    }
    this.disarmClose_();
    SidebarBrowserProxy.getInstance().handler.closeNode(id);
  }

  protected onCloseDblclick_(e: Event) {
    // Two quick clicks on × don't rename the tab.
    e.stopPropagation();
  }

  protected onClosePointerleave_() {
    this.disarmClose_();
  }

  private armClose_(id: string) {
    this.disarmClose_();
    this.armedCloseId_ = id;
    this.disarmTimer_ = setTimeout(() => this.disarmClose_(), 3000);
  }

  private disarmClose_() {
    if (this.disarmTimer_ !== null) {
      clearTimeout(this.disarmTimer_);
      this.disarmTimer_ = null;
    }
    this.armedCloseId_ = null;
  }

  protected onFolderClick_() {
    this.fire('folder-toggle', this.node!.id);
  }

  // A folder goes with its tabs: × asks for a second click, as on an
  // unloaded pinned entry, wherever the folder is.
  protected onDeleteFolderClick_(e: Event) {
    e.stopPropagation();
    const id = this.node!.id;
    if (this.armedCloseId_ !== id) {
      this.armClose_(id);
      return;
    }
    this.disarmClose_();
    SidebarBrowserProxy.getInstance().handler.deleteNode(id);
  }

  protected onFolderTitleDblclick_(e: Event) {
    e.stopPropagation();
    this.startRename(this.node!.id);
  }

  // A pinned tab on another page than its pinned URL says, over its
  // favicon, that a click there goes back (sidebar.md, "Pinned URL"): two
  // while another tab shows, as the first one shows it. Others keep the
  // row's tooltip.
  protected getFaviconTitle_(node: Node): string|undefined {
    if (!this.isAwayFromSavedUrl_(node)) {
      return undefined;
    }
    return this.isActive_(node) ? i18n('nodeClickBackToPinnedUrl') :
                                  i18n('nodeBackToPinnedUrl');
  }

  // The favicon of the shown tab, a pinned one that left its pinned URL, goes
  // back there (#39). Any other click is the row's: it shows the tab, or
  // selects it.
  protected onFaviconClick_(e: MouseEvent) {
    const id = this.getNodeId_(e);
    const node = this.findNode_(id);
    if (!node || !this.isActive_(node) || !this.isAwayFromSavedUrl_(node) ||
        e.shiftKey || e.metaKey || e.ctrlKey) {
      return;
    }
    e.stopPropagation();
    this.wentBack_ = {id, time: e.timeStamp};
    SidebarBrowserProxy.getInstance().handler.backToSavedUrl(id);
  }

  // A double click there was one click or two of the above, and doesn't also
  // name the tab. Elsewhere, or at its pinned URL, it does, as on the rest
  // of the row.
  protected onFaviconDblclick_(e: MouseEvent) {
    const id = this.getNodeId_(e);
    if (this.wentBack_?.id === id &&
        e.timeStamp - this.wentBack_.time < WENT_BACK_MS) {
      e.stopPropagation();
      return;
    }
    const node = this.findNode_(id);
    if (!node || !this.isAwayFromSavedUrl_(node)) {
      return;
    }
    // The browser hasn't said yet that the first click showed the tab.
    e.stopPropagation();
    SidebarBrowserProxy.getInstance().handler.backToSavedUrl(id);
  }

  // As in Arc, double-clicking a tab names it.
  protected onTabDblclick_(e: Event) {
    e.stopPropagation();
    this.startRename(this.getNodeId_(e));
  }

  // Shows the name of this folder or tab, or of pane |id|, as an input,
  // selected.
  async startRename(id: string) {
    const node = this.node?.id === id ?
        this.node :
        this.getChildren_().find(pane => pane.id === id && this.isSplit_());
    if (!node || node.type === NodeType.kSplit) {
      return;
    }
    this.editingId_ = id;
    await this.updateComplete;
    const input = this.querySelector<HTMLInputElement>('.title-input');
    input?.select();
    input?.scrollIntoView({block: 'nearest'});
  }

  protected onTitleInputClick_(e: Event) {
    // Clicking into the name shouldn't collapse the folder or activate the
    // tab.
    e.stopPropagation();
  }

  protected onTitleInputDblclick_(e: Event) {
    // Selecting a word in the name shouldn't start another rename.
    e.stopPropagation();
  }

  protected onTitleKeydown_(e: KeyboardEvent) {
    // Keys typed into the name aren't the list's.
    e.stopPropagation();
    if (e.key === 'Enter') {
      this.commitRename_(e.target as HTMLInputElement);
    } else if (e.key === 'Escape') {
      const id = this.editingId_;
      this.editingId_ = null;
      this.updateComplete.then(() => this.focusRow_(id));
    }
  }

  private focusRow_(id: string|null) {
    this.querySelector<HTMLElement>(
            `.folder-row[data-node-id="${id}"], ` +
            `.item-divider[data-node-id="${id}"], .tab[data-node-id="${id}"]`)
        ?.focus();
  }

  protected onTitleBlur_(e: Event) {
    this.commitRename_(e.target as HTMLInputElement);
  }

  // A folder needs a name; a tab without one goes back to its page's title.
  private commitRename_(input: HTMLInputElement) {
    const id = this.editingId_;
    const node = this.node?.id === id ?
        this.node :
        this.getChildren_().find(pane => pane.id === id);
    if (!id || !node) {
      return;
    }
    // Enter leaves the focus on the row; a blur leaves it where it went.
    const hadFocus = input.matches(':focus');
    this.editingId_ = null;
    if (hadFocus) {
      this.updateComplete.then(() => this.focusRow_(id));
    }
    const title = input.value.trim();
    const handler = SidebarBrowserProxy.getInstance().handler;
    if (node.type === NodeType.kFolder) {
      if (title && title !== node.title) {
        handler.renameFolder(id, title);
      }
    } else if (node.type === NodeType.kDivider) {
      // Without one it's a plain line.
      if (title !== node.title) {
        handler.renameFolder(id, title);
      }
    } else if (title !== this.getFullTitle_(node)) {
      handler.renameTab(id, title === node.title ? '' : title);
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-sidebar-node': CompassSidebarNodeElement;
  }
}

customElements.define(CompassSidebarNodeElement.is, CompassSidebarNodeElement);
