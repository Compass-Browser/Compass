// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {ColorChangeUpdater} from '//resources/cr_components/color_change_listener/colors_css_updater.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import {SidebarBrowserProxy} from './browser_proxy.js';
import {faviconChanged, getFaviconUrl} from './favicon.js';
import {i18n, i18nF, i18nPlural} from './i18n.js';
import './node.js';
import './now_playing.js';
import './update_notice.js';
import './whats_new_notice.js';
import type {CompassSidebarPreviewElement} from './preview.js';
import './preview.js';
import './compass_icon.js';
import type {SpaceGlyph} from './space_glyphs.js';
import {getShownPinned, isTabTree, WENT_BACK_MS} from './node.js';
import type {LiveNode} from './node.js';
import {findSpaceGlyph} from './space_icons.js';
import type {LiveFolder, LiveFolderState, Node, NowPlaying, RoomNotice, Space, SpaceIcon, Tree} from './sidebar.mojom-webui.js';
import {ActiveTabLook, AudioState, FolderStyle, NodeType, SwipePhase} from './sidebar.mojom-webui.js';

// The values of the page's active-tab attribute (app.css).
const ACTIVE_TAB_LOOKS = new Map<ActiveTabLook, string>([
  [ActiveTabLook.kAutomatic, 'automatic'],
  [ActiveTabLook.kSoft, 'soft'],
  [ActiveTabLook.kSolid, 'solid'],
]);

// The values of the page's folder-style attribute (app.css).
const FOLDER_STYLES = new Map<FolderStyle, string>([
  [FolderStyle.kPlain, 'plain'],
  [FolderStyle.kGuideLine, 'guide'],
  [FolderStyle.kCards, 'cards'],
]);

// Where a dragged entry, or a dropped link, would land: the slot |index| among |parent|'s
// current children. |target| shows the drop indicator, as its `drop`
// attribute.
// A split drop has the tab dropped on as |parent|.
interface DropTarget {
  parent: Node;
  index: number;
  target: HTMLElement;
  position: 'before'|'after'|'into'|'end'|'split-left'|'split-right'|
      'pane-before'|'pane-after';
}

// How long the pointer rests on a tab before its hover card shows. Once one
// shows, moving to another tab moves it there at once. Upstream's delay.
// The most tabs a split holds (kMaxSplitPanes, browser/sidebar/space_model.h).
const MAX_SPLIT_PANES = 4;

// The drag data type of an entry dragged in the sidebar: its id.
const SIDEBAR_ENTRY_TYPE = 'application/x-compass-sidebar-entry';

const HOVER_CARD_DELAY_MS = 500;

// Tidy Today (docs/design/ai-sidebar.md): fewer loose entries than this
// aren't worth tidying (TodayTidier::kMinEntries).
const TIDY_MIN_ENTRIES = 5;
// How long a toast stays.
const TOAST_MS = 8000;

// A message at the bottom of the sidebar, with Undo for a tidy or a deleted
// folder.
export interface Toast {
  text: string;
  undoTidyId: number;
  undoDeleteId: string|null;
}
// Crossing the gap between two rows doesn't hide the card.
const HOVER_CARD_HIDE_DELAY_MS = 100;

// The drag data of a space button dragged along the switcher.
const SPACE_DRAG_TYPE = 'application/x-compass-space';

// A drag that starts this soon after a wheel event is a press that landed
// mid-scroll, not a drag (startsDrag_()). Long enough to bridge the gap
// between the last scroll event and the press's first few pixels of movement.
const SCROLL_DRAG_GUARD_MS = 350;

// Entries glide to where they moved, and fade in and out
// (docs/design/sidebar.md, "Motion").
const FLIP_MS = 220;
const FADE_MS = 160;
// How long a click on the space's name waits for a second one (a double
// click renames the space) before it folds Pinned.
const FOLD_CLICK_DELAY_MS = 250;
const EASE_OUT = 'cubic-bezier(0.2, 0, 0, 1)';

// Switching spaces slides the old space's entries out and the new one's in,
// while the tint fades (SidebarTint's kFadeDuration). A two-finger swipe
// moves them with the fingers (docs/design/spaces.md, "Swiping").
const SLIDE_MS = 280;
// How long requests for other spaces' trees gather before they go, as one
// round (a switch sends SetSpaces and SetTree in turn).
const REFRESH_DELAY_MS = 30;
// Of the sidebar's width: the entries follow the fingers all the way, and
// letting go this far switches; letting go past the second switches too,
// unless the fingers were coming back. Short of it, they go back.
const SWIPE_SWITCH = 0.5;
const SWIPE_SETTLE = 0.25;
// Past the first or the last space, the entries only give a little.
const SWIPE_RESISTANCE = 0.2;
const SWIPE_RESISTANCE_MAX_PX = 32;
// A switch the browser hasn't confirmed by then didn't happen.
const SWITCH_TIMEOUT_MS = 2000;
// A swipe the browser sends nothing more about for this long has ended,
// though its end never came: the entries go back rather than stay stuck
// mid-swipe, unable to scroll. Long enough for fingers resting mid-swipe.
const SWIPE_IDLE_MS = 3000;

// Shows |fn| as a slice named |name| in a trace (blink.user_timing), for
// measuring space switches (compass-ops: "Sidebar space switch"). Cleared at
// once: the page lives as long as its window, and the timeline keeps every
// entry until cleared.
function timed<T>(name: string, fn: () => T): T {
  const start = performance.now();
  try {
    return fn();
  } finally {
    performance.measure(name, {start});
    performance.clearMeasures(name);
  }
}

// A two-finger swipe across the sidebar.
interface Swipe {
  // How far the fingers moved the entries, in pixels; negative pulls in the
  // next space.
  offset: number;
  // The space pulled in: the next (1), the previous (-1) or none yet (0).
  direction: number;
  // Null past the first or the last space.
  target: Space|null;
  // The last move took the entries back toward where they started.
  back: boolean;
}

// A switch to another space, as it slides.
interface Slide {
  // The space switched to.
  targetId: string;
  // Where the new space comes from: the right (1) or the left (-1).
  direction: number;
  // The page slid the new space's preview in before the browser switched (a
  // swipe, or a click on a space button).
  fromPreview: boolean;
  // The browser has switched; the tint is its own again.
  switched: boolean;
  // The tree for the new space has arrived.
  hasTree: boolean;
  animations: Animation[];
}

// A space next to the window's, built off to the side for a swipe to pull
// in.
export interface Preview {
  space: Space;
  // Null until it arrives: only the name shows.
  tree: Tree|null;
  side: 'previous'|'next';
  // How far its entries were scrolled when the window left it.
  scrollTop: number;
}

// A swipe's state: `x` while it moves the entries, `done` once it switched
// or couldn't start (the rest of the gesture is the browser's to swallow).
type WheelAxis = 'x'|'done';

// Where an animated element was before a change, and the element.
interface FlipFirst {
  rect: DOMRect;
  element: HTMLElement;
}

// The sidebar: the profile's favorites, as a grid of tiles, and the window's
// SpaceModel, as a pinned and a Today section. The
// browser sends the tree once, then diffs. Entries are rearranged by dragging,
// and links dragged in open where they're dropped, or onto another space's
// button to move there. A space's menu (right-click its button, or
// double-click the name) renames, colors and deletes it. Slices b, c and e of
// docs/design/sidebar.md, and docs/design/spaces.md. Today entries left
// unseen are archived; the archive button in Today's header lists them
// ("Today auto-archive").
export class CompassSidebarAppElement extends CrLitElement {
  // Lit's render and commit, which a new tree costs.
  override performUpdate() {
    timed('compass.render', () => super.performUpdate());
  }

  static get is() {
    return 'compass-sidebar-app';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      favorites_: {type: Object},
      dragActive_: {type: Boolean},
      linkDragging_: {type: Boolean},
      pinned_: {type: Object},
      hasPinned_: {type: Boolean},
      pinnedCollapsed_: {type: Boolean},
      today_: {type: Object},
      activeId_: {type: String},
      selectedIds_: {type: Object},
      spaces_: {type: Array},
      activeSpaceId_: {type: String},
      nowPlaying_: {type: Array},
      updateReady_: {type: Boolean},
      compactFavorites_: {type: Boolean},
      favoritesPerRow_: {type: Number},
      activeTabLook_: {
        type: String,
        attribute: 'active-tab',
        reflect: true,
      },
      folderStyle_: {
        type: String,
        attribute: 'folder-style',
        reflect: true,
      },
      compactMiniPlayers_: {type: Boolean},
      miniPlayersOnTop_: {type: Boolean},
      whatsNewLead_: {type: String},
      appMenuShown_: {type: Boolean},
      appMenuFocused_: {type: Boolean},
      appMenuOpen_: {type: Boolean},
      previews_: {type: Array},
      tidyAvailable_: {type: Boolean},
      tidyBusy_: {type: Boolean},
      toast_: {type: Object},
      roomNotices_: {type: Array},
    };
  }

  // Shared items this profile lost (docs/design/sync.md, "Rooms: clients").
  protected accessor roomNotices_: RoomNotice[] = [];

  // The profile's favorites, shared by its spaces (a root of tabs).
  protected accessor favorites_: Node|null = null;
  // An entry is being dragged: the empty favorites show a drop zone.
  protected accessor dragActive_: boolean = false;
  // A link from elsewhere is dragged over the page: an empty Today shows its
  // drop zone too.
  protected accessor linkDragging_: boolean = false;
  protected accessor pinned_: Node|null = null;
  // False in incognito, which has no Pinned section: Today takes its place.
  protected accessor hasPinned_: boolean = true;
  // Pinned is folded away (docs/design/sidebar.md, "Folding Pinned away"):
  // only the window's tab shows, if it's pinned.
  protected accessor pinnedCollapsed_: boolean = false;
  protected accessor today_: Node|null = null;
  protected accessor activeId_: string|null = null;
  // Entries selected together (docs/design/sidebar.md, "Selecting several
  // entries"): tabs and splits of Pinned and Today, never favorites. A new
  // set at each change, so the rows see it.
  protected accessor selectedIds_: Set<string> = new Set();
  // Where Shift+click's range starts: the last entry clicked to select, else
  // the active one.
  private selectionAnchor_: string|null = null;
  // What the browser was last told (setSelection()), so it hears changes
  // only.
  private sentSelection_: string = '';
  protected accessor spaces_: Space[] = [];
  protected accessor activeSpaceId_: string = '';
  // The now playing widgets above the spaces (docs/design/sidebar.md, "Now
  // playing").
  protected accessor nowPlaying_: NowPlaying[] = [];
  // The "update ready" card above them (docs/design/sidebar.md, "Update
  // ready").
  protected accessor updateReady_: boolean = false;
  // Smaller favorites (#35, prefs::kCompactFavorites).
  protected accessor compactFavorites_: boolean = false;
  // How many favorites share a row; 0 as many as fit (#50,
  // prefs::kFavoritesPerRow).
  protected accessor favoritesPerRow_: number = 0;
  // How the shown entry stands out (prefs::kActiveTabLook): 'automatic',
  // 'soft' or 'solid'.
  protected accessor activeTabLook_: string = 'automatic';
  // How folders look (prefs::kFolderStyle): 'plain', 'guide' or 'cards'.
  protected accessor folderStyle_: string = 'plain';
  // prefs::kCompactMiniPlayers and kMiniPlayersOnTop.
  protected accessor compactMiniPlayers_: boolean = false;
  protected accessor miniPlayersOnTop_: boolean = false;
  // The "Compass updated" card's line, or null when it doesn't show.
  protected accessor whatsNewLead_: string|null = null;
  // The menu button before the spaces: whether it shows, and the state of
  // upstream's button it stands for.
  protected accessor appMenuShown_: boolean = false;
  protected accessor appMenuFocused_: boolean = false;
  protected accessor appMenuOpen_: boolean = false;
  // Where the browser was last told it is.
  private appMenuBounds_: string = '';
  private appMenuObserver_: ResizeObserver =
      new ResizeObserver(() => this.reportAppMenuBounds_());
  // Tidy Today (docs/design/ai-sidebar.md): offered in Today's header, and
  // waiting for Claude.
  protected accessor tidyAvailable_: boolean = false;
  protected accessor tidyBusy_: boolean = false;
  protected accessor toast_: Toast|null = null;
  private toastTimer_: number|null = null;
  // The spaces before and after the window's, kept built so a swipe shows
  // them at once. They change only between slides.
  protected accessor previews_: Preview[] = [];

  private browserProxy_: SidebarBrowserProxy =
      SidebarBrowserProxy.getInstance();
  private listenerIds_: number[] = [];

  // Every node of the tree, by ID, with its parent.
  private nodes_: Map<string, Node> = new Map();
  private parents_: Map<string, Node> = new Map();

  private draggingId_: string|null = null;
  // Several selected entries being dragged together, in order; empty
  // otherwise.
  private draggingIds_: string[] = [];
  // A split dragged by one of its panes: that pane, which moves along the
  // split's own row (docs/design/sidebar.md, "Split layouts").
  private draggingPaneId_: string|null = null;
  private dropTarget_: DropTarget|null = null;
  // A space button dragged along the switcher, and the slot it would drop
  // in, counted with it in place.
  private draggingSpaceId_: string|null = null;
  private spaceDropIndex_: number|null = null;

  // The tab entry the last change added, until the next one
  // (onNodeLiveChanged_()).
  private addedTabId_: string|null = null;

  // The tab the pointer rests on, whose hover card shows or is about to.
  private hoverId_: string|null = null;
  private hoverCardShown_: boolean = false;
  private hoverShowTimer_: number|null = null;
  private hoverHideTimer_: number|null = null;
  // Pressing a tab hides its card until the pointer moves to another one.
  private hoverPressedId_: string|null = null;

  // Where the entries were before the change being rendered, by node ID or
  // `data-flip`, while their animation waits for the next frame.
  private flipFirst_: Map<string, FlipFirst>|null = null;
  private flipAnimations_: Animation[] = [];

  private wheelAxis_: WheelAxis|null = null;
  // When the last wheel event came (performance.now()), so a press that
  // lands mid-scroll doesn't start a drag (startsDrag_()).
  private lastWheelAt_ = -Infinity;
  private swipe_: Swipe|null = null;
  private swipeFrame_: number|null = null;
  private swipeIdleTimer_: number|null = null;
  // How far each space's entries were scrolled when the window left it, by
  // space ID: coming back finds them there, and its preview shows them so.
  private scrollTops_: Map<string, number> = new Map();
  // The switch whose space's scroll position waits for its entries.
  private pendingScroll_: Slide|null = null;
  // The favorite whose tile last went back to its favorite URL, and when.
  private tileWentBack_: {id: string, time: number}|null = null;
  // Other spaces' trees, for the previews, by space ID. Refetched whenever
  // the window's space or the spaces change.
  private spaceTrees_: Map<string, Tree> = new Map();
  // Those trees as fetched, serialized: a fetch that brings the same tree
  // renders nothing.
  private spaceTreeKeys_: Map<string, string> = new Map();
  // Fetches asked for within one moment go as one round (a switch sends
  // both SetSpaces and SetTree); |neighborsOnly| while every request was
  // for the neighbors only.
  private refreshQueued_: {neighborsOnly: boolean}|null = null;
  // A switch the browser was asked for, or told the page about.
  private slide_: Slide|null = null;
  // A click on the space's name, waiting to see if it's a double click's
  // first (onSpaceNameClick_()).
  private pendingFold_: ReturnType<typeof setTimeout>|null = null;
  private slideTimer_: number|null = null;
  // The old space's entries, as they slide out.
  private slideGhost_: HTMLElement|null = null;
  // A swipe that stopped short, going back.
  private settleAnimations_: Animation[] = [];
  // Other profiles' favorite icons, loaded ahead by URL, so a switch to one
  // of their spaces shows its tiles with their icons at once
  // (preloadFavoriteIcons_()).
  private favoriteIcons_: Map<string, HTMLImageElement> = new Map();

  // A key in the sidebar showed another tab, or closed the shown one: the
  // page about to be shown takes the keyboard, and the sidebar takes it back
  // (onActiveNodeChanged_()). A click leaves it to the page.
  private keepFocus_: boolean = false;

  override connectedCallback() {
    super.connectedCallback();
    this.addEventListener('pointerdown', () => this.keepFocus_ = false);
    // The window's theme follows its space (docs/design/spaces.md, "Window
    // theme"): reload colors.css when it changes.
    ColorChangeUpdater.forDocument().start();
    const router = this.browserProxy_.callbackRouter;
    this.listenerIds_ = [
      router.setSpaces.addListener(this.onSetSpaces_.bind(this)),
      router.setTree.addListener(this.onSetTree_.bind(this)),
      router.nodeAdded.addListener(this.onNodeAdded_.bind(this)),
      router.nodeMoved.addListener(this.onNodeMoved_.bind(this)),
      router.nodeChanged.addListener(this.onNodeChanged_.bind(this)),
      router.nodeRemoved.addListener(this.onNodeRemoved_.bind(this)),
      router.nodeLiveChanged.addListener(this.onNodeLiveChanged_.bind(this)),
      router.nodeAudioChanged.addListener(this.onNodeAudioChanged_.bind(this)),
      router.nodeHibernatedChanged.addListener(
          (id: string, hibernated: boolean) => {
            const node = this.nodes_.get(id);
            if (node && node.hibernated !== hibernated) {
              node.hibernated = hibernated;
              this.requestUpdate();
            }
          }),
      router.nodeFaviconChanged.addListener((id: string) => {
        const node = this.nodes_.get(id);
        if (node?.url) {
          faviconChanged(node.url);
          this.requestUpdate();
        }
      }),
      router.nodeClaudeChanged.addListener(
          this.onNodeClaudeChanged_.bind(this)),
      router.nodeBadgeChanged.addListener((id: string, count: number) => {
        const node = this.nodes_.get(id);
        if (node && node.badgeCount !== count) {
          node.badgeCount = count;
          this.requestUpdate();
        }
      }),
      router.nodeShortTitleChanged.addListener(
          (id: string, shortTitle: string) => {
            const node = this.nodes_.get(id);
            if (node) {
              node.shortTitle = shortTitle;
              this.requestUpdate();
            }
          }),
      router.nodeLiveItemChanged.addListener(
          (id: string, liveItem: boolean, unseen: boolean) => {
            const node = this.nodes_.get(id);
            if (node) {
              node.liveItem = liveItem;
              node.unseen = unseen;
              this.requestUpdate();
            }
          }),
      router.liveFolderChanged.addListener(
          (id: string, liveFolder: LiveFolder|null) => {
            const node = this.nodes_.get(id);
            if (node) {
              node.liveFolder = liveFolder;
              this.requestUpdate();
            }
          }),
      router.nodeLookChanged.addListener(
          (id: string, color: string, icon: SpaceIcon|null) => {
            const node = this.nodes_.get(id);
            if (node) {
              node.color = color;
              node.icon = icon;
              this.requestUpdate();
            }
          }),
      router.liveFolderStateChanged.addListener(
          (id: string, state: LiveFolderState) => {
            const node = this.nodes_.get(id) as LiveNode | undefined;
            if (node) {
              node.liveState = state;
              this.requestUpdate();
            }
          }),
      router.showLiveFolderEditor.addListener(
          (parentId: string|null, folderId: string|null) =>
              this.editLiveFolder_(
                  parentId, folderId, this.getRow_((folderId ?? parentId)!))),
      router.pinnedCollapsedChanged.addListener(
          (collapsed: boolean) => this.setPinnedCollapsed_(collapsed, false)),
      router.activeNodeChanged.addListener(
          (id: string|null) => this.onActiveNodeChanged_(id)),
      router.setNowPlaying.addListener(
          (items: NowPlaying[]) => this.nowPlaying_ = items),
      router.setUpdateReady.addListener(
          (ready: boolean) => this.updateReady_ = ready),
      router.setWhatsNew.addListener(
          (lead: string|null) => this.whatsNewLead_ = lead),
      router.setCompactFavorites.addListener(
          (compact: boolean) => this.compactFavorites_ = compact),
      router.setAppMenuShown.addListener(
          (shown: boolean) => {
            this.appMenuShown_ = shown;
            // Also what a page that moved to another window hears first: that
            // window doesn't know where the button is.
            this.appMenuBounds_ = '';
            this.requestUpdate();
          }),
      router.setAppMenuState.addListener((focused: boolean, open: boolean) => {
        this.appMenuFocused_ = focused;
        this.appMenuOpen_ = open;
      }),
      router.setFavoritesPerRow.addListener(
          (perRow: number) => this.favoritesPerRow_ = perRow),
      router.setActiveTabLook.addListener(
          (look: ActiveTabLook) => this.activeTabLook_ =
              ACTIVE_TAB_LOOKS.get(look) ?? 'automatic'),
      router.setFolderStyle.addListener(
          (style: FolderStyle) => this.folderStyle_ =
              FOLDER_STYLES.get(style) ?? 'plain'),
      router.setMiniPlayersLook.addListener(
          (compact: boolean, onTop: boolean) => {
            this.compactMiniPlayers_ = compact;
            this.miniPlayersOnTop_ = onTop;
          }),
      router.swipe.addListener(this.onSwipe_.bind(this)),
      router.startRename.addListener((id: string) => this.onStartRename_(id)),
      router.folderNamed.addListener((id: string) => this.onFolderNamed_(id)),
      router.tidyChanged.addListener((available: boolean, busy: boolean) => {
        this.tidyAvailable_ = available;
        this.tidyBusy_ = busy;
      }),
      router.showToast.addListener(
          (text: string, undoTidyId: number, undoDeleteId: string|null) =>
              this.showToast_({text, undoTidyId, undoDeleteId})),
    ];
    // Diffs that arrive before the tree are about nodes the page doesn't know
    // yet, and the lookups below drop them. The tree already has them.
    this.browserProxy_.handler.requestTree();
    this.appMenuObserver_.observe(document.documentElement);
    document.addEventListener('dragover', this.onDocumentDragover_);
    document.addEventListener('drop', this.onDocumentDrop_);
    document.addEventListener('dragleave', this.onDocumentDragleave_);
    document.addEventListener('contextmenu', this.onDocumentContextmenu_);
    // Passive: scrolling never waits for it (swipes come from the browser,
    // Page.Swipe()).
    this.addEventListener('wheel', this.onWheel_, {passive: true});
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    this.appMenuObserver_.disconnect();
    this.hideHoverCard_();
    this.hideToast_();
    document.removeEventListener('dragover', this.onDocumentDragover_);
    document.removeEventListener('drop', this.onDocumentDrop_);
    document.removeEventListener('dragleave', this.onDocumentDragleave_);
    document.removeEventListener('contextmenu', this.onDocumentContextmenu_);
    this.removeEventListener('wheel', this.onWheel_);
    this.wheelAxis_ = null;
    this.clearSwipeIdleTimer_();
    if (this.swipeFrame_ !== null) {
      cancelAnimationFrame(this.swipeFrame_);
      this.swipeFrame_ = null;
    }
    if (this.swipe_) {
      this.browserProxy_.handler.previewSpace(null, 0);
      this.swipe_ = null;
    }
    this.endSlide_();
    for (const id of this.listenerIds_) {
      this.browserProxy_.callbackRouter.removeListener(id);
    }
    this.listenerIds_ = [];
  }

  // Before each render: the selection keeps only entries still in the list.
  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    this.pruneSelection_();
  }

  // After each render: the spaces may wrap onto more or fewer rows.
  override updated(changed: PropertyValues<this>) {
    super.updated(changed);
    this.reportAppMenuBounds_();
  }

  protected getActiveSpaceName_(): string {
    return this.spaces_.find(space => this.isActiveSpace_(space))?.name ?? '';
  }

  protected onDismissRoomNoticeClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['roomId']!;
    this.browserProxy_.handler.dismissRoomNotice(id);
    this.roomNotices_ = this.roomNotices_.filter(n => n.roomId !== id);
  }

  // The space's editor opens in a bubble beside the sidebar, pointing at
  // what was clicked (docs/design/spaces.md, "UI").
  protected onSpaceContextmenu_(e: MouseEvent) {
    e.preventDefault();
    const button = e.currentTarget as HTMLElement;
    this.editSpace_(button.dataset['spaceId']!, button);
  }

  protected onSpaceNameDblclick_(e: MouseEvent) {
    this.cancelPendingFold_();
    this.editSpace_(this.activeSpaceId_, e.currentTarget as HTMLElement);
  }

  // A click on the space's name folds Pinned away or brings it back (Cra's
  // way, docs/design/sidebar.md, "Folding Pinned away"). It waits out a
  // double click's time first: a double click renames the space instead.
  protected onSpaceNameClick_(e: MouseEvent) {
    if (!this.canFoldPinned_() || e.detail !== 1) {
      return;
    }
    this.cancelPendingFold_();
    this.pendingFold_ = setTimeout(() => {
      this.pendingFold_ = null;
      this.setPinnedCollapsed_(!this.pinnedCollapsed_, true);
    }, FOLD_CLICK_DELAY_MS);
  }

  protected onSpaceNameKeydown_(e: KeyboardEvent) {
    if (this.canFoldPinned_() && (e.key === 'Enter' || e.key === ' ')) {
      e.preventDefault();
      this.setPinnedCollapsed_(!this.pinnedCollapsed_, true);
    }
  }

  private cancelPendingFold_() {
    if (this.pendingFold_ !== null) {
      clearTimeout(this.pendingFold_);
      this.pendingFold_ = null;
    }
  }

  // Whether the space's name folds Pinned: it has Pinned (not incognito)
  // with something in it, or it's folded already.
  protected canFoldPinned_(): boolean {
    return this.hasPinned_ &&
        (this.pinnedCollapsed_ || this.getPinned_().length > 0);
  }

  protected getSpaceNameTitle_(): string {
    if (!this.canFoldPinned_()) {
      return i18n('sidebarSpaceNameTooltip');
    }
    return i18n(this.pinnedCollapsed_ ? 'sidebarSpaceNameTooltipUnfold' :
                                        'sidebarSpaceNameTooltipFold');
  }

  // Folds Pinned away or brings it back, gliding; |save| when it's this
  // window's doing, not the browser telling it.
  private setPinnedCollapsed_(collapsed: boolean, save: boolean) {
    if (collapsed === this.pinnedCollapsed_) {
      return;
    }
    this.prepareFlip_();
    this.pinnedCollapsed_ = collapsed;
    if (save) {
      this.browserProxy_.handler.setPinnedCollapsed(collapsed);
    }
  }

  private editSpace_(id: string, anchor: HTMLElement) {
    const rect = anchor.getBoundingClientRect();
    this.browserProxy_.handler.editSpace(
        id, Math.round(rect.left), Math.round(rect.top),
        Math.round(rect.width), Math.round(rect.height));
  }

  // Today's archive button: the archive opens in a bubble beside the
  // sidebar, pointing at it (docs/design/sidebar.md, "Today auto-archive").
  // A second click closes it.
  protected onArchiveButtonClick_(e: Event) {
    const rect = (e.currentTarget as HTMLElement).getBoundingClientRect();
    this.browserProxy_.handler.toggleArchive(
        Math.round(rect.left), Math.round(rect.top), Math.round(rect.width),
        Math.round(rect.height));
  }

  // A favorite's name, the site it went to when that's another one than its
  // favorite URL's (its corner shows that site's icon), and, away from its
  // favorite URL, that a click goes back: two while another tab shows, as
  // the first one shows it.
  protected getTileTitle_(node: Node): string {
    const lines = [node.customTitle || node.title || node.url];
    if (node.offSavedSite) {
      let site = node.url;
      try {
        site = new URL(node.url).host || node.url;
      } catch {
        // Not a URL the page can parse: the whole of it.
      }
      lines.push(i18nF('tileOnAnotherSite', site));
    }
    if (this.isTileAway_(node)) {
      lines.push(
          this.isActive_(node) ? i18n('tileClickBackToFavoriteUrl') :
                                 i18n('tileBackToFavoriteUrl'));
    }
    return lines.join('\n');
  }

  protected getFaviconUrl_(url: string, size: number = 16): string {
    return getFaviconUrl(url, size, this.getProfileId_());
  }

  // The window's profile, whose entries the live pane shows: after a switch
  // to another profile's space, not the page's own.
  protected getProfileId_(): string|null {
    return this.spaces_.find(space => space.id === this.activeSpaceId_)
               ?.profileId ??
        null;
  }

  // A blank window's sidebar (docs/design/spaces.md, "Blank windows"): its
  // tabs, and the menu button while the toolbar doesn't have it.
  protected isBlankWindow_(): boolean {
    return this.spaces_.some(space => space.blankWindow);
  }

  // The spaces' row: a blank window's own isn't in it.
  protected getShownSpaces_(): Space[] {
    return this.isBlankWindow_() ? [] : this.spaces_;
  }

  // How many buttons share the spaces' row, "+" among them unless the menu
  // button is there, which puts both at the ends.
  protected getSpacesRowCount_(): number {
    return this.spaces_.length + (this.appMenuShown_ ? 0 : 1);
  }

  protected isActiveSpace_(space: Space): boolean {
    return space.id === this.activeSpaceId_;
  }

  // The switcher shows a space by its name's first letter.
  // Whether the switcher's spaces use more than one profile.
  protected hasOtherProfiles_(): boolean {
    return this.spaces_.some(space => !space.ownProfile);
  }

  protected getSpaceTitle_(space: Space): string {
    const name = this.hasOtherProfiles_() ?
        `${space.name} · ${space.profileName}` :
        space.name;
    return space.synced ? name : i18nF('sidebarSpaceLocalOnly', name);
  }

  protected getSpaceInitial_(space: Space): string {
    return Array.from(space.name.trim())[0]?.toUpperCase() ?? '•';
  }

  // A space shows its symbol, its emoji, or its name's first letter
  // (docs/design/spaces.md, "Space icons"). An unknown symbol (from a later
  // version) shows the letter.
  protected getSpaceSymbol_(space: Space): SpaceGlyph|null {
    return space.icon?.symbol ? findSpaceGlyph(space.icon.symbol) : null;
  }

  protected getSpaceIconText_(space: Space): string {
    return space.icon?.emoji ?? this.getSpaceInitial_(space);
  }

  protected getSpaceIconClass_(space: Space): string {
    return space.icon?.emoji ? 'space-emoji' : 'space-initial';
  }

  // Slides the space's preview in at once, as a swipe would, rather than
  // after the browser has switched.
  protected async onSpaceClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['spaceId']!;
    const target = this.spaces_.find(space => space.id === id);
    if (!target || id === this.activeSpaceId_) {
      return;
    }
    const from = this.spaces_.findIndex(space => this.isActiveSpace_(space));
    const direction = this.spaces_.indexOf(target) > from ? 1 : -1;
    if (this.swipe_ || this.slide_ || from === -1 || !this.motionAllowed_()) {
      this.browserProxy_.handler.switchSpace(id);
      return;
    }
    if (this.getNeighborSpace_(direction) !== target) {
      // Further away: its preview takes the neighbor's place.
      const side = direction > 0 ? 'next' : 'previous';
      this.previews_ = [
        ...this.previews_.filter(preview => preview.side !== side),
        {
          space: target,
          side,
          tree: this.spaceTrees_.get(id) ?? null,
          scrollTop: this.scrollTops_.get(id) ?? 0,
        },
      ];
      await this.updateComplete;
      await (this.getPreview_(direction) as CrLitElement | null)
          ?.updateComplete;
    }
    const preview = this.getPreview_(direction) as
        CompassSidebarPreviewElement | null;
    if (this.swipe_ || this.slide_ || id === this.activeSpaceId_ ||
        preview?.space?.id !== id) {
      this.browserProxy_.handler.switchSpace(id);
      return;
    }
    this.slideTo_(target, direction, preview, 0);
  }

  // The + menu (docs/design/sidebar.md, "The + menu"): New Space, and what
  // Pinned's header had. It opens from the button's corner.
  protected onAddSpaceClick_(e: Event) {
    const rect = (e.currentTarget as HTMLElement).getBoundingClientRect();
    this.browserProxy_.handler.showNewMenu(
        Math.round(rect.left), Math.round(rect.top));
  }

  protected onAppMenuClick_() {
    this.reportAppMenuBounds_();
    this.browserProxy_.handler.showAppMenu();
  }

  // The app menu opens from upstream's button, which the browser keeps,
  // unseen, where the page's is. As wide as the spaces' row: the menu ends
  // with it rather than with the button, which would put it off the window.
  private reportAppMenuBounds_() {
    const button = this.shadowRoot.querySelector('#appMenu');
    if (!button) {
      this.appMenuBounds_ = '';
      return;
    }
    const at = button.getBoundingClientRect();
    const row = this.shadowRoot.querySelector('#spaces')!
                    .getBoundingClientRect();
    if (!row.width || !at.height) {
      return;
    }
    const bounds = [
      Math.round(row.left),
      Math.round(at.top),
      Math.round(row.width),
      Math.round(at.height),
    ] as const;
    if (bounds.join() !== this.appMenuBounds_) {
      this.appMenuBounds_ = bounds.join();
      this.browserProxy_.handler.appMenuButtonMoved(...bounds);
    }
  }

  // Entries dragged onto another space's button move there. In another
  // profile's space their pages load again (docs/design/spaces.md, "Moving
  // entries to another profile"), which favorites and shared entries don't do.
  protected isDropSpace_(id: string): boolean {
    const space = this.spaces_.find(space => space.id === id);
    if (!space || id === this.activeSpaceId_) {
      return false;
    }
    if (space.ownProfile) {
      return true;
    }
    const node = this.nodes_.get(this.draggingId_ ?? '');
    return !!node && !node.shared && !space.viewOnly &&
        !this.getFavorites_().includes(node);
  }

  // A finger that presses the trackpad while two fingers scroll makes a
  // press that moves, which would pick up the row under the pointer. A drag
  // during a scroll, or right after one, is the scroll's: it's cancelled.
  private startsDrag_(e: DragEvent): boolean {
    if (this.swipe_ ||
        performance.now() - this.lastWheelAt_ < SCROLL_DRAG_GUARD_MS) {
      e.preventDefault();
      return false;
    }
    return true;
  }

  protected onSpaceDragstart_(e: DragEvent) {
    if (!this.startsDrag_(e)) {
      return;
    }
    this.hideHoverCard_();
    const button = e.currentTarget as HTMLElement;
    if (!e.dataTransfer) {
      return;
    }
    this.draggingSpaceId_ = button.dataset['spaceId']!;
    e.dataTransfer.effectAllowed = 'move';
    e.dataTransfer.setData(SPACE_DRAG_TYPE, this.draggingSpaceId_);
    button.setAttribute('dragging', '');
  }

  // A space dragged over a button goes before it (its leading half) or after
  // it. Its own slots show nothing.
  private showSpaceDrop_(e: DragEvent, button: HTMLElement) {
    const index =
        this.spaces_.findIndex(space => space.id === button.dataset['spaceId']);
    const from =
        this.spaces_.findIndex(space => space.id === this.draggingSpaceId_);
    const rect = button.getBoundingClientRect();
    const rtl = getComputedStyle(button).direction === 'rtl';
    const after = (e.clientX - rect.left >= rect.width / 2) !== rtl;
    const slot = index + (after ? 1 : 0);
    this.clearSpaceDrop_();
    if (index !== -1 && from !== -1 && slot !== from && slot !== from + 1) {
      button.setAttribute('reorder', after ? 'after' : 'before');
      this.spaceDropIndex_ = slot;
    }
  }

  private clearSpaceDrop_() {
    this.shadowRoot.querySelector('.space[reorder]')?.removeAttribute(
        'reorder');
    this.spaceDropIndex_ = null;
  }

  protected onSpaceDragover_(e: DragEvent) {
    const button = e.currentTarget as HTMLElement;
    if (this.draggingSpaceId_) {
      e.preventDefault();
      e.dataTransfer!.dropEffect = 'move';
      this.showSpaceDrop_(e, button);
      return;
    }
    if (!this.draggingId_ || !this.isDropSpace_(button.dataset['spaceId']!)) {
      return;
    }
    e.preventDefault();
    e.dataTransfer!.dropEffect = 'move';
    button.setAttribute('drop', '');
  }

  protected onSpaceDragleave_(e: DragEvent) {
    const button = e.currentTarget as HTMLElement;
    button.removeAttribute('drop');
    if (button.hasAttribute('reorder')) {
      this.clearSpaceDrop_();
    }
  }

  protected onSpaceDrop_(e: DragEvent) {
    e.preventDefault();
    const id = (e.currentTarget as HTMLElement).dataset['spaceId']!;
    if (this.draggingSpaceId_ && this.spaceDropIndex_ !== null) {
      this.browserProxy_.handler.moveSpace(
          this.draggingSpaceId_, this.spaceDropIndex_);
    } else if (this.draggingId_ && this.isDropSpace_(id)) {
      this.browserProxy_.handler.moveNodeToSpace(this.draggingId_, id);
    }
    this.endDrag_();
  }

  protected getFavorites_(): Node[] {
    return this.favorites_?.children ?? [];
  }

  protected isFavoritesEmpty_(): boolean {
    return this.getFavorites_().length === 0;
  }

  protected isActive_(node: Node): boolean {
    return node.id === this.activeId_;
  }

  // A tab or pane was clicked (node.ts): a plain click shows it and ends
  // the selection; Cmd (Ctrl) adds or removes its entry, Shift selects the
  // entries from the anchor to it. Neither shows it.
  protected onTabClick_(
      e: CustomEvent<{id: string, range: boolean, toggle: boolean}>) {
    const {id, range, toggle} = e.detail;
    const entry = this.entryIdOf_(id);
    if (!range && !toggle) {
      this.clearSelection_();
      this.selectionAnchor_ = entry;
      this.browserProxy_.handler.activateNode(id);
      return;
    }
    const active = this.activeId_ ? this.entryIdOf_(this.activeId_) : null;
    const activeSelectable =
        active && this.getSelectableEntries_().includes(active) ? active :
                                                                  null;
    if (range) {
      const order = this.getSelectableEntries_();
      const anchor = this.selectionAnchor_ && order.includes(this.selectionAnchor_) ?
          this.selectionAnchor_ :
          activeSelectable ?? entry;
      const from = order.indexOf(anchor);
      const to = order.indexOf(entry);
      if (from === -1 || to === -1) {
        return;
      }
      const ids = order.slice(Math.min(from, to), Math.max(from, to) + 1);
      // Cmd+Shift adds the range to what's selected.
      this.setSelection_(
          toggle ? [...this.getOrderedSelection_(), ...ids] : ids);
      return;
    }
    // Cmd: the active entry counts as selected when a selection starts, as
    // in Finder.
    const selection = new Set(this.selectedIds_.size > 0 ?
                                  this.selectedIds_ :
                                  activeSelectable ? [activeSelectable] : []);
    if (selection.has(entry)) {
      selection.delete(entry);
    } else {
      selection.add(entry);
    }
    this.selectionAnchor_ = entry;
    this.setSelection_([...selection]);
  }

  // |id|'s entry: a pane's split, else itself.
  private entryIdOf_(id: string): string {
    const parent = this.parents_.get(id);
    return parent?.type === NodeType.kSplit ? parent.id : id;
  }

  // The entries a selection can hold, as the list shows them (top to
  // bottom): tabs and splits of Pinned and Today, as far as they show.
  private getSelectableEntries_(): string[] {
    const ids: string[] = [];
    for (const row of this.shadowRoot.querySelectorAll<HTMLElement>(
             '#sections .tab[data-node-id]')) {
      const entry = this.entryIdOf_(row.dataset['nodeId']!);
      if (!ids.includes(entry)) {
        ids.push(entry);
      }
    }
    return ids;
  }

  // The selection in the list's order; entries hidden in a collapsed folder
  // come last.
  private getOrderedSelection_(): string[] {
    const order = this.getSelectableEntries_();
    const shown = order.filter(id => this.selectedIds_.has(id));
    return [...shown, ...[...this.selectedIds_].filter(id => !order.includes(id))];
  }

  // Selects |ids| (in order, once each). One shows as selected, so a
  // Cmd+click shows it took; the menu, Delete, a drag and Cmd+D act on the
  // selection from two.
  private setSelection_(ids: string[]) {
    this.selectedIds_ = new Set(ids);
    this.sendSelection_();
  }

  // Whether entry |id| is part of a selection of two or more.
  private inSelection_(id: string): boolean {
    return this.selectedIds_.size > 1 && this.selectedIds_.has(this.entryIdOf_(id));
  }

  private clearSelection_() {
    if (this.selectedIds_.size > 0) {
      this.setSelection_([]);
    }
  }

  // Tells the browser, for Cmd+D (sidebar.mojom SetSelection()).
  private sendSelection_() {
    const ids = this.selectedIds_.size > 1 ? this.getOrderedSelection_() : [];
    const key = ids.join(',');
    if (key !== this.sentSelection_) {
      this.sentSelection_ = key;
      this.browserProxy_.handler.setSelection(ids);
    }
  }

  // Entries that left (closed, moved to another space or the favorites, or
  // another space shown) leave the selection.
  private pruneSelection_() {
    if (this.selectedIds_.size === 0) {
      return;
    }
    const kept = [...this.selectedIds_].filter(id => {
      const node = this.nodes_.get(id);
      return node && !this.isUnder_(id, this.favorites_) &&
          (node.type === NodeType.kTab || node.type === NodeType.kSplit);
    });
    if (kept.length !== this.selectedIds_.size) {
      this.setSelection_(kept);
    }
  }

  // Whether node |id| is |root| or under it.
  private isUnder_(id: string, root: Node|null): boolean {
    if (!root) {
      return false;
    }
    for (let node = this.nodes_.get(id); node;
         node = this.parents_.get(node.id)) {
      if (node === root) {
        return true;
      }
    }
    return false;
  }

  // A click shows the favorite. As a pinned tab's favicon does (node.ts),
  // the shown one's goes back to its favorite URL when it's away from it
  // (#39); the tile is all icon.
  protected onTileClick_(e: Event) {
    this.clearSelection_();
    const id = (e.currentTarget as HTMLElement).dataset['nodeId']!;
    const node = this.nodes_.get(id);
    if (node && this.isActive_(node) && this.isTileAway_(node)) {
      this.tileWentBack_ = {id, time: e.timeStamp};
      this.browserProxy_.handler.backToSavedUrl(id);
      return;
    }
    this.browserProxy_.handler.activateNode(id);
  }

  // A favorite on another page than its favorite URL.
  protected isTileAway_(node: Node): boolean {
    return !!node.savedUrl && !!node.url && node.url !== node.savedUrl;
  }

  // Two clicks before the browser said that the first one showed the
  // favorite.
  protected onTileDblclick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['nodeId']!;
    const node = this.nodes_.get(id);
    const wentBack = this.tileWentBack_?.id === id &&
        e.timeStamp - this.tileWentBack_.time < WENT_BACK_MS;
    if (node && !wentBack && this.isTileAway_(node)) {
      this.browserProxy_.handler.backToSavedUrl(id);
    }
  }

  protected onTileAudioDblclick_(e: Event) {
    // Quick clicks on the speaker don't send the favorite back.
    e.stopPropagation();
  }

  // As on a tab's row (node.ts).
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

  // A favorite's badge: a site's unread count, or a dot (-1) for new
  // notifications it doesn't count.
  protected getBadgeLabel_(node: Node): string {
    return node.badgeCount < 0 ?
        i18n('sidebarNewNotifications') :
        i18nPlural('sidebarNotifications', node.badgeCount);
  }

  protected onTileAudioClick_(e: Event) {
    e.stopPropagation();
    const id = (e.currentTarget as HTMLElement).dataset['nodeId']!;
    const node = this.nodes_.get(id);
    if (node) {
      this.browserProxy_.handler.setNodeMuted(id, !this.isMuted_(node));
    }
  }

  protected getPinned_(): Node[] {
    return this.pinned_?.children ?? [];
  }

  protected getToday_(): Node[] {
    return this.today_?.children ?? [];
  }

  // What Pinned shows: everything, or folded away, the window's tab.
  protected getShownPinned_(): Node[] {
    return getShownPinned(this.pinned_, this.pinnedCollapsed_, this.activeId_);
  }

  protected isTodayEmpty_(): boolean {
    return this.getToday_().length === 0;
  }

  protected onClearTodayClick_() {
    this.browserProxy_.handler.clearToday();
  }

  // Tidy Today: Today's tabs and splits, not its folders.
  protected getLooseTodayCount_(): number {
    return this.getToday_()
        .filter(
            node => node.type === NodeType.kTab ||
                node.type === NodeType.kSplit)
        .length;
  }

  protected canTidy_(): boolean {
    return !this.tidyBusy_ && this.getLooseTodayCount_() >= TIDY_MIN_ENTRIES;
  }

  protected onTidyClick_() {
    if (this.canTidy_()) {
      this.browserProxy_.handler.tidyToday();
    }
  }

  private showToast_(toast: Toast) {
    this.hideToast_();
    this.toast_ = toast;
    this.toastTimer_ = setTimeout(() => this.hideToast_(), TOAST_MS);
  }

  private hideToast_() {
    if (this.toastTimer_ !== null) {
      clearTimeout(this.toastTimer_);
      this.toastTimer_ = null;
    }
    this.toast_ = null;
  }

  protected onToastUndoClick_() {
    const toast = this.toast_;
    this.hideToast_();
    if (toast?.undoTidyId) {
      this.browserProxy_.handler.undoTidy(toast.undoTidyId);
    } else if (toast?.undoDeleteId) {
      this.browserProxy_.handler.undoDelete(toast.undoDeleteId);
    }
  }

  protected onToastCloseClick_() {
    this.hideToast_();
  }

  protected onNewTabClick_() {
    this.browserProxy_.handler.newTab();
  }

  // The live folder editor opens in a bubble beside the sidebar, pointing
  // at the row (or button) it's for (docs/design/live-folders.md, "UI").
  private editLiveFolder_(
      parentId: string|null, folderId: string|null, anchor: HTMLElement|null) {
    // A root (Pinned) has no row: the + its menu came from stands for it.
    const target = anchor ??
        this.shadowRoot.querySelector<HTMLElement>('#addSpace') ??
        this.shadowRoot.querySelector<HTMLElement>('#sections');
    const rect = target?.getBoundingClientRect() ?? new DOMRect();
    this.browserProxy_.handler.editLiveFolder(
        parentId, folderId, Math.round(rect.left), Math.round(rect.top),
        Math.round(rect.width), Math.round(rect.height));
  }

  // At the top of Today, where new entries go. Pinned's is in the + menu.
  protected onNewTodayFolderClick_() {
    if (this.today_) {
      this.browserProxy_.handler.addFolder(
          this.today_.id, 0, i18n('sidebarNewFolderName'));
    }
  }

  protected onFolderToggle_(e: CustomEvent<string>) {
    this.toggleFolder_(e.detail);
  }

  // Shown at once, then saved by the browser, which tells the other windows.
  private toggleFolder_(id: string) {
    const node = this.nodes_.get(id);
    if (!node || node.type !== NodeType.kFolder) {
      return;
    }
    this.prepareFlip_();
    node.collapsed = !node.collapsed;
    this.requestUpdate();
    this.browserProxy_.handler.setFolderCollapsed(id, node.collapsed);
  }

  // The rows the keyboard moves between, top to bottom: favorites' tiles,
  // then tabs (panes too) and folders, as far as they show.
  private getFocusableRows_(): HTMLElement[] {
    return Array.from(this.shadowRoot.querySelectorAll<HTMLElement>(
        '#favorites .tile, #sections .tab, #sections .folder-row, ' +
        '#sections .item-divider'));
  }

  // Also for an entry that was just added (a divider, from the + menu): its
  // row may not have rendered yet.
  private async onStartRename_(id: string) {
    if (!this.getRow_(id)) {
      await this.updateComplete;
      await new Promise(resolve => requestAnimationFrame(resolve));
    }
    this.getRow_(id)?.closest('compass-sidebar-node')?.startRename(id);
  }

  // Claude just named folder |id| (docs/design/ai-sidebar.md): its icon
  // sparkles and the new name fades in, once the name is shown.
  private async onFolderNamed_(id: string) {
    await this.updateComplete;
    const row = this.getRow_(id);
    if (!row) {
      return;
    }
    row.classList.remove('claude-named');
    // Restarts the animation if it's still running.
    void row.offsetWidth;
    row.classList.add('claude-named');
    setTimeout(() => row.classList.remove('claude-named'), 1000);
  }

  // Whether the page draws |node| as a tab tree: one in Today (node.ts
  // draws one in Pinned, which another client may leave there, as a folder).
  private isDrawnTree_(node: Node|undefined): boolean {
    if (!isTabTree(node)) {
      return false;
    }
    for (let parent = this.parents_.get(node!.id); parent;
         parent = this.parents_.get(parent.id)) {
      if (parent === this.pinned_) {
        return false;
      }
    }
    return true;
  }

  // The tab tree whose head's row |id| is (a pane's: its split's), or null
  // (docs/design/sidebar.md, "Tree-style tabs").
  private getTreeHeadedBy_(id: string): Node|null {
    let entry = this.nodes_.get(id);
    let parent = entry && this.parents_.get(entry.id);
    if (entry && parent?.type === NodeType.kSplit) {
      entry = parent;
      parent = this.parents_.get(parent.id);
    }
    if (!parent || !this.isDrawnTree_(parent)) {
      return null;
    }
    return parent.children[0] === entry ? parent : null;
  }

  // The ID of the row that stands for |node|: a tab tree's is its head's
  // (a split head's first pane's).
  private getRowId_(node: Node): string {
    if (!this.isDrawnTree_(node)) {
      return node.id;
    }
    const head = node.children[0]!;
    return head.type === NodeType.kSplit && head.children[0] ?
        head.children[0].id :
        head.id;
  }

  private getRow_(id: string): HTMLElement|null {
    return this.shadowRoot.querySelector<HTMLElement>(
        `#favorites .tile[data-node-id="${id}"], ` +
        `#sections .tab[data-node-id="${id}"], ` +
        `#sections .folder-row[data-node-id="${id}"], ` +
        `#sections .item-divider[data-node-id="${id}"]`);
  }

  private getSections_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#sections')!;
  }

  // A tab opened or switched to off the list's edges, a new tab most of all,
  // scrolls into sight. After the frame's FLIP has measured where the rows
  // went, so the scroll doesn't play as every row gliding.
  private onActiveNodeChanged_(id: string|null) {
    if (id === this.activeId_) {
      return;
    }
    if (this.keepFocus_) {
      this.keepFocus_ = false;
      this.browserProxy_.handler.focusSidebar();
    }
    this.activeId_ = id;
    if (!id) {
      return;
    }
    this.revealRowSoon_(id, () => this.activeId_ === id);
  }

  // A tab just opened in the background scrolls into sight too, but the
  // entries don't move under the pointer or a drag.
  private onBackgroundTabOpened_(id: string) {
    this.revealRowSoon_(
        id,
        () => this.nodes_.has(id) && !this.matches(':hover') &&
            this.draggingId_ === null);
  }

  private revealRowSoon_(id: string, wanted: () => boolean) {
    this.updateComplete.then(() => requestAnimationFrame(() => {
      if (!this.slide_ && !this.swipe_ && !this.pendingScroll_ && wanted()) {
        this.revealRow_(id);
      }
    }));
  }

  // Scrolls the entries just enough to show |id|'s row, if it's among them.
  private revealRow_(id: string) {
    const sections = this.getSections_();
    const row = sections.querySelector<HTMLElement>(
        `.tab[data-node-id="${id}"], .folder-row[data-node-id="${id}"]`);
    if (!row) {
      return;
    }
    const rect = row.getBoundingClientRect();
    if (rect.height === 0) {
      return;
    }
    // Where the row ends up, not where its fade-in or glide (FLIP) has it
    // this frame.
    let shift = 0;
    for (let el: HTMLElement|null = row; el && el !== sections;
         el = el.parentElement) {
      const transform = getComputedStyle(el).transform;
      if (transform !== 'none') {
        shift += new DOMMatrixReadOnly(transform).m42;
      }
    }
    const top = rect.top - shift;
    const bottom = rect.bottom - shift;
    const view = sections.getBoundingClientRect();
    let delta = 0;
    if (top < view.top) {
      delta = top - view.top;
    } else if (bottom > view.bottom) {
      delta = Math.min(bottom - view.bottom, top - view.top);
    }
    if (Math.abs(delta) < 1) {
      return;
    }
    sections.scrollBy({
      top: delta,
      behavior: this.motionAllowed_() ? 'smooth' : 'instant',
    });
  }

  // Tabbing into the sidebar lands on the active entry. While a row or a
  // tile has the focus, the list itself leaves the tab order, so Shift+Tab
  // leaves too.
  protected onSectionsFocusin_(e: FocusEvent) {
    const sections = e.currentTarget as HTMLElement;
    if (e.target !== sections) {
      sections.tabIndex = -1;
      return;
    }
    const rows = this.getFocusableRows_();
    (this.activeId_ && this.getRow_(this.activeId_) || rows[0])?.focus();
  }

  protected onFavoritesFocusin_() {
    this.getSections_().tabIndex = -1;
  }

  // Shared by the grid and the list: the focus left both.
  protected onSectionsFocusout_(e: FocusEvent) {
    const next = e.relatedTarget as globalThis.Node | null;
    const favorites = this.shadowRoot.querySelector('#favorites')!;
    if (!this.getSections_().contains(next) && !favorites.contains(next)) {
      this.getSections_().tabIndex = 0;
    }
  }

  // Arrows move in the grid, and Down from its last row on into the list.
  // Enter or Space activates a favorite, and Delete acts as its ×.
  protected onFavoritesKeydown_(e: KeyboardEvent) {
    const target = e.target as HTMLElement;
    if (!target.classList.contains('tile')) {
      return;
    }
    const rows = this.getFocusableRows_();
    const tiles = rows.filter(row => row.classList.contains('tile'));
    const index = tiles.indexOf(target);
    const id = target.dataset['nodeId'];
    if (index === -1 || !id) {
      return;
    }
    // The first row's tiles share its top.
    const columns =
        tiles.filter(tile => tile.offsetTop === tiles[0]!.offsetTop).length;
    const lastRow = Math.floor((tiles.length - 1) / columns);
    switch (e.key) {
      case 'ArrowLeft':
        tiles[Math.max(index - 1, 0)]!.focus();
        break;
      case 'ArrowRight':
        tiles[Math.min(index + 1, tiles.length - 1)]!.focus();
        break;
      case 'ArrowUp':
        tiles[index - columns]?.focus();
        break;
      case 'ArrowDown':
        if (index + columns < tiles.length) {
          tiles[index + columns]!.focus();
        } else if (Math.floor(index / columns) < lastRow) {
          // Nothing below in a shorter last row.
          tiles[tiles.length - 1]!.focus();
        } else {
          rows[tiles.length]?.focus();
        }
        break;
      case 'Home':
        rows[0]!.focus();
        break;
      case 'End':
        rows[rows.length - 1]!.focus();
        break;
      case 'Enter':
      case ' ':
        this.keepFocus_ = id !== this.activeId_;
        this.browserProxy_.handler.activateNode(id);
        break;
      case 'Delete':
      case 'Backspace':
        // A live favorite only unloads; an unloaded one goes away.
        if (!this.nodes_.get(id)?.live) {
          (tiles[index + 1] ?? tiles[index - 1] ?? rows[tiles.length])
              ?.focus();
        }
        this.keepFocus_ = id === this.activeId_;
        this.browserProxy_.handler.closeNode(id);
        break;
      default:
        return;
    }
    e.preventDefault();
  }

  // Arrows move between rows; Left and Right also collapse, expand and go to
  // the parent folder. Enter or Space activates a tab or toggles a folder,
  // Delete closes a tab, and F2 renames a tab or folder.
  protected onSectionsKeydown_(e: KeyboardEvent) {
    const target = e.target as HTMLElement;
    if (target.tagName === 'INPUT') {
      return;
    }
    if (e.key === 'Escape' && this.selectedIds_.size > 0) {
      this.clearSelection_();
      e.preventDefault();
      return;
    }
    const rows = this.getFocusableRows_();
    if (target === e.currentTarget && e.key.startsWith('Arrow')) {
      // The list itself has the focus: go to the active entry.
      (this.activeId_ && this.getRow_(this.activeId_) || rows[0])?.focus();
      e.preventDefault();
      return;
    }
    const index = rows.indexOf(target);
    const id = target.dataset['nodeId'];
    const node = id ? this.nodes_.get(id) : undefined;
    if (index === -1 || !id || !node) {
      return;
    }
    const isFolder = node.type === NodeType.kFolder;
    const isDivider = node.type === NodeType.kDivider;
    const collapsed = node.collapsed;
    // The tab tree this row heads, with entries under its head.
    const headed = this.getTreeHeadedBy_(id);
    const tree = headed && headed.children.length > 1 ? headed : null;
    switch (e.key) {
      case 'ArrowDown':
        rows[Math.min(index + 1, rows.length - 1)]!.focus();
        break;
      case 'ArrowUp':
        rows[Math.max(index - 1, 0)]!.focus();
        break;
      case 'Home':
        rows[0]!.focus();
        break;
      case 'End':
        rows[rows.length - 1]!.focus();
        break;
      case 'ArrowRight':
        if (isFolder && collapsed) {
          this.toggleFolder_(id);
        } else if (isFolder && node.children.length > 0) {
          rows[index + 1]?.focus();
        } else if (tree && tree.collapsed) {
          this.toggleFolder_(tree.id);
        } else if (tree) {
          rows[index + 1]?.focus();
        }
        break;
      case 'ArrowLeft': {
        if (isFolder && !collapsed) {
          this.toggleFolder_(id);
          break;
        }
        if (tree && !tree.collapsed) {
          this.toggleFolder_(tree.id);
          break;
        }
        // A pane's split isn't a folder, nor is the tree a head heads; go on
        // up.
        let parent = this.parents_.get(id);
        while (parent &&
               (parent.type === NodeType.kSplit ||
                parent === this.getTreeHeadedBy_(id))) {
          parent = this.parents_.get(parent.id);
        }
        if (parent?.type === NodeType.kFolder) {
          this.getRow_(this.getRowId_(parent))?.focus();
        }
        break;
      }
      case 'Enter':
      case ' ':
        if (isFolder) {
          this.toggleFolder_(id);
        } else if (!isDivider) {
          this.keepFocus_ = id !== this.activeId_;
          this.browserProxy_.handler.activateNode(id);
        }
        break;
      case 'Delete':
      case 'Backspace':
        // On a selected entry: the whole selection, as one step for Cmd+Z.
        if (this.inSelection_(id)) {
          const ids = this.getOrderedSelection_();
          this.clearSelection_();
          this.keepFocus_ = ids.includes(this.activeId_ ?? '');
          this.browserProxy_.handler.closeNodes(ids);
          break;
        }
        if (isFolder) {
          return;
        }
        // The row goes away; keep the focus in the list.
        (rows[index + 1] ?? rows[index - 1])?.focus();
        if (isDivider) {
          this.browserProxy_.handler.deleteNode(id);
          break;
        }
        this.keepFocus_ = id === this.activeId_;
        this.browserProxy_.handler.closeNode(id);
        break;
      case 'F2':
        target.closest('compass-sidebar-node')?.startRename(id);
        break;
      default:
        return;
    }
    e.preventDefault();
  }

  protected onSectionsPointerover_(e: PointerEvent) {
    if (e.pointerType !== 'mouse' || this.draggingId_) {
      return;
    }
    const row = (e.target as Element).closest<HTMLElement>('.tab, .tile');
    const id = row?.dataset['nodeId'] ?? null;
    if (!row || !id) {
      this.hoverId_ = null;
      this.clearHoverTimers_();
      this.hoverHideTimer_ = setTimeout(
          () => this.releaseHoverCard_(), HOVER_CARD_HIDE_DELAY_MS);
      return;
    }
    if (id === this.hoverId_) {
      return;
    }
    this.hoverId_ = id;
    this.clearHoverTimers_();
    if (id === this.hoverPressedId_) {
      return;
    }
    this.hoverPressedId_ = null;
    if (this.hoverCardShown_) {
      this.showHoverCard_(row);
    } else {
      // A plugin's preview of the tab starts now, so the card opens with it.
      this.browserProxy_.handler.prefetchHoverPreview(id);
      this.hoverShowTimer_ =
          setTimeout(() => this.showHoverCard_(row), HOVER_CARD_DELAY_MS);
    }
  }

  // Off to the card, maybe: one with a plugin's rows stays while the
  // pointer is on its way to it or on it, to take a click.
  protected onSectionsPointerleave_() {
    this.releaseHoverCard_();
  }

  // Right-clicking an entry (or the context menu key on one) opens its menu,
  // a native one the browser builds.
  protected onEntriesContextmenu_(e: MouseEvent) {
    const target = e.target as HTMLElement;
    const row = target.closest<HTMLElement>('[data-node-id]');
    if (!row || target instanceof HTMLInputElement) {
      return;
    }
    e.preventDefault();
    this.hideHoverCard_();
    // From the keyboard, the event's point needn't be on the row: open the
    // menu under it.
    const rect = row.getBoundingClientRect();
    const onRow = e.clientX >= rect.left && e.clientX <= rect.right &&
        e.clientY >= rect.top && e.clientY <= rect.bottom;
    const x = Math.round(onRow ? e.clientX : rect.left);
    const y = Math.round(onRow ? e.clientY : rect.bottom);
    // On a selected entry, the selection's menu; on another, that entry's,
    // and the selection ends.
    const id = row.dataset['nodeId']!;
    if (this.inSelection_(id)) {
      this.browserProxy_.handler.showSelectionMenu(
          this.getOrderedSelection_(), x, y);
      return;
    }
    this.clearSelection_();
    this.browserProxy_.handler.showContextMenu(id, x, y);
  }

  // The page's own menu (Back, Reload, Inspect) doesn't belong in the
  // sidebar. Text fields keep theirs.
  private onDocumentContextmenu_ = (e: MouseEvent) => {
    if (!(e.composedPath()[0] instanceof HTMLInputElement)) {
      e.preventDefault();
    }
  };

  // Clicking, dragging and scrolling hide the card.
  protected onSectionsPointerdown_() {
    this.hoverPressedId_ = this.hoverId_;
    this.hideHoverCard_();
  }

  protected onSectionsScroll_() {
    this.hideHoverCard_();
  }

  private showHoverCard_(row: HTMLElement) {
    this.hoverShowTimer_ = null;
    if (!row.isConnected) {
      return;
    }
    const rect = row.getBoundingClientRect();
    this.browserProxy_.handler.showHoverCard(
        row.dataset['nodeId']!, Math.round(rect.top), Math.round(rect.height));
    this.hoverCardShown_ = true;
  }

  private hideHoverCard_() {
    this.clearHoverTimers_();
    this.hoverId_ = null;
    if (this.hoverCardShown_) {
      this.hoverCardShown_ = false;
      this.browserProxy_.handler.hideHoverCard();
    }
  }

  // The pointer left the rows: the browser hides the card, unless it's on
  // its way to the card's clickable rows.
  private releaseHoverCard_() {
    this.clearHoverTimers_();
    this.hoverId_ = null;
    if (this.hoverCardShown_) {
      this.hoverCardShown_ = false;
      this.browserProxy_.handler.releaseHoverCard();
    }
  }

  private clearHoverTimers_() {
    if (this.hoverShowTimer_ !== null) {
      clearTimeout(this.hoverShowTimer_);
      this.hoverShowTimer_ = null;
    }
    if (this.hoverHideTimer_ !== null) {
      clearTimeout(this.hoverHideTimer_);
      this.hoverHideTimer_ = null;
    }
  }

  private motionAllowed_(): boolean {
    return !window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }

  private getStage_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#stage')!;
  }

  private getSpacePane_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#spacePane')!;
  }

  // The preview of the space |direction| (1 or -1) away, if any.
  private getPreview_(direction: number): HTMLElement|null {
    return direction ? this.shadowRoot.querySelector<HTMLElement>(
                           `compass-sidebar-preview[side="${
                               direction > 0 ? 'next' : 'previous'}"]`) :
                       null;
  }

  // Shows the neighbors' trees as far as they're known. Not mid-slide: the
  // preview sliding in must stay until the live pane takes its place.
  private updatePreviews_() {
    if (this.slide_) {
      return;
    }
    const previews: Preview[] = [];
    for (const [direction, side] of [[-1, 'previous'], [1, 'next']] as const) {
      const space = this.getNeighborSpace_(direction);
      if (space) {
        previews.push({
          space,
          side,
          tree: this.spaceTrees_.get(space.id) ?? null,
          scrollTop: this.scrollTops_.get(space.id) ?? 0,
        });
      }
    }
    // The same previews: no render, which would redo both previews' rows.
    if (previews.length === this.previews_.length &&
        previews.every((preview, i) => {
          const shown = this.previews_[i]!;
          return preview.space === shown.space && preview.side === shown.side &&
              preview.tree === shown.tree &&
              preview.scrollTop === shown.scrollTop;
        })) {
      return;
    }
    this.previews_ = previews;
  }

  // Fetches the other spaces' trees again, for entries that changed there.
  // The neighbors show theirs; a click further away shows its own. With
  // |neighborsOnly| (a swipe starting), only the neighbors': the swipe shows
  // nothing else, and every fetch makes the browser serialize a whole tree
  // on the frames the swipe starts on. Requests within a moment go as one
  // round, and a tree that didn't change doesn't render again.
  private refreshPreviews_(neighborsOnly = false) {
    this.updatePreviews_();
    if (this.refreshQueued_) {
      this.refreshQueued_.neighborsOnly &&= neighborsOnly;
      return;
    }
    this.refreshQueued_ = {neighborsOnly};
    setTimeout(() => {
      const {neighborsOnly} = this.refreshQueued_!;
      this.refreshQueued_ = null;
      const neighbors =
          [this.getNeighborSpace_(-1), this.getNeighborSpace_(1)];
      for (const space of this.spaces_) {
        if (this.isActiveSpace_(space) ||
            (neighborsOnly && !neighbors.includes(space))) {
          continue;
        }
        this.browserProxy_.handler.getSpaceTree(space.id).then(({tree}) => {
          const key = tree ? JSON.stringify(tree) : '';
          if (key === (this.spaceTreeKeys_.get(space.id) ?? '') &&
              this.spaceTrees_.has(space.id) === !!tree) {
            return;
          }
          this.spaceTreeKeys_.set(space.id, key);
          if (tree) {
            this.spaceTrees_.set(space.id, tree);
          } else {
            this.spaceTrees_.delete(space.id);
          }
          this.updatePreviews_();
          this.preloadFavoriteIcons_();
        });
      }
    }, REFRESH_DELAY_MS);
  }

  // Back to where the swipe found them.
  private clearSwipeStyles_() {
    for (const element of [
           this.getSpacePane_(),
           ...this.shadowRoot.querySelectorAll<HTMLElement>(
               'compass-sidebar-preview'),
         ]) {
      element.style.removeProperty('transform');
      element.style.removeProperty('opacity');
    }
  }

  // A copy of |source| to animate in its place, appended to |container|. It
  // lives in a shadow root of its own, with the app's styles, so the app's
  // queries (and tests') don't find its rows. Returns its host and the copy.
  private makeGhost_(source: HTMLElement, container: HTMLElement):
      {host: HTMLElement, copy: HTMLElement} {
    return timed(
        'compass.makeGhost', () => this.makeGhostUntimed_(source, container));
  }

  private makeGhostUntimed_(source: HTMLElement, container: HTMLElement):
      {host: HTMLElement, copy: HTMLElement} {
    const host = document.createElement('div');
    host.inert = true;
    const root = host.attachShadow({mode: 'open'});
    root.adoptedStyleSheets = this.shadowRoot.adoptedStyleSheets;
    for (const style of this.shadowRoot.querySelectorAll('style')) {
      root.append(style.cloneNode(true));
    }
    const copy = source.cloneNode(true) as HTMLElement;
    // Copies of entries would render again, empty: keep what they show, in
    // plain elements.
    for (const node of copy.querySelectorAll('compass-sidebar-node')) {
      const element = document.createElement('div');
      element.append(...node.childNodes);
      node.replaceWith(element);
    }
    root.append(copy);
    container.append(host);
    return {host, copy};
  }

  // Call before a change to the entries: once it's rendered, those that
  // moved glide from where they were (FLIP), new ones fade in and gone ones
  // fade out. Changes within a frame animate together.
  private prepareFlip_() {
    if (this.flipFirst_ || this.slide_ || this.swipe_ ||
        !this.motionAllowed_()) {
      return;
    }
    const first = new Map<string, FlipFirst>();
    for (const [key, element] of this.getFlipElements_()) {
      first.set(key, {rect: element.getBoundingClientRect(), element});
    }
    this.flipFirst_ = first;
    // The entries render in microtasks, before the frame.
    requestAnimationFrame(() => this.playFlip_());
  }

  // Tiles and rows by node ID, and the sections' other parts by `data-flip`.
  private getFlipElements_(): Map<string, HTMLElement> {
    const elements = new Map<string, HTMLElement>();
    for (const element of this.shadowRoot.querySelectorAll<HTMLElement>(
             '#favorites .tile, #spacePane .row, [data-flip]')) {
      const key = element.dataset['flip'] ?? element.dataset['nodeId'];
      if (key) {
        elements.set(key, element);
      }
    }
    return elements;
  }

  private playFlip_() {
    const first = this.flipFirst_;
    this.flipFirst_ = null;
    if (!first) {
      return;
    }
    // Moving again mid-glide starts from where it got to: |first| was
    // measured with the transforms.
    for (const animation of this.flipAnimations_) {
      animation.cancel();
    }
    this.flipAnimations_ = [];
    const last = this.getFlipElements_();
    for (const [key, element] of last) {
      const from = first.get(key)?.rect;
      const to = element.getBoundingClientRect();
      if (!from) {
        this.flipAnimations_.push(element.animate(
            [
              {opacity: 0, transform: 'translateY(-4px)'},
              {opacity: 1, transform: 'none'},
            ],
            {duration: FADE_MS, easing: EASE_OUT}));
        continue;
      }
      if (to.width === 0 || from.width === 0) {
        continue;
      }
      if (Math.abs(from.width - to.width) > to.width / 2 ||
          Math.abs(from.height - to.height) > to.height / 2) {
        // A row that became a tile, or the other way: it grows out of where
        // it was.
        const dx = from.left + from.width / 2 - (to.left + to.width / 2);
        const dy = from.top + from.height / 2 - (to.top + to.height / 2);
        this.flipAnimations_.push(element.animate(
            [
              {opacity: 0, transform: `translate(${dx}px, ${dy}px) scale(0.6)`},
              {opacity: 1, transform: 'none'},
            ],
            {duration: FLIP_MS, easing: EASE_OUT}));
        continue;
      }
      const dx = from.left - to.left;
      const dy = from.top - to.top;
      if (Math.abs(dx) < 0.5 && Math.abs(dy) < 0.5) {
        continue;
      }
      this.flipAnimations_.push(element.animate(
          [{transform: `translate(${dx}px, ${dy}px)`}, {transform: 'none'}],
          {duration: FLIP_MS, easing: EASE_OUT}));
    }
    for (const [key, {rect, element}] of first) {
      if (!last.has(key) && rect.width > 0) {
        this.fadeOut_(element, rect);
      }
    }
  }

  // A copy of |element|, gone, fades where it was, at |rect|.
  private fadeOut_(element: HTMLElement, rect: DOMRect) {
    const origin = this.getBoundingClientRect();
    const {host} = this.makeGhost_(
        element, this.shadowRoot.querySelector<HTMLElement>('#ghosts')!);
    Object.assign(host.style, {
      display: 'block',
      height: `${rect.height}px`,
      left: `${rect.left - origin.left}px`,
      padding: '0',
      position: 'absolute',
      top: `${rect.top - origin.top}px`,
      width: `${rect.width}px`,
    });
    host.animate([{opacity: 1}, {opacity: 0, transform: 'scale(0.96)'}],
                 {duration: FADE_MS, easing: EASE_OUT})
        .finished.then(() => host.remove(), () => host.remove());
  }

  // Two fingers across the sidebar pull in the next or the previous space.
  // The browser decides a gesture is a swipe (CompassSidebarView), so
  // vertical scrolls stay on the compositor.
  private onSwipe_(phase: SwipePhase, deltaX: number) {
    this.clearSwipeIdleTimer_();
    if (phase !== SwipePhase.kEnd) {
      this.swipeIdleTimer_ = setTimeout(() => {
        this.swipeIdleTimer_ = null;
        this.wheelAxis_ = null;
        this.endSwipe_(/*commit=*/ false);
      }, SWIPE_IDLE_MS);
    }
    switch (phase) {
      case SwipePhase.kBegin:
        // A slide whose switch is done is only finishing its animation: a
        // quick second swipe goes on from where it leads, rather than being
        // lost (about a third of quick swipes were).
        if (this.slide_?.switched && this.slide_.hasTree) {
          this.endSlide_();
        }
        if (this.slide_ || this.draggingId_) {
          this.wheelAxis_ = 'done';
        } else {
          this.wheelAxis_ = 'x';
          this.startSwipe_();
        }
        return;
      case SwipePhase.kUpdate:
        if (this.wheelAxis_ === 'x' && this.swipe_) {
          if (deltaX) {
            this.swipe_.back = deltaX * this.swipe_.offset < 0;
          }
          this.swipe_.offset += deltaX;
          this.updateSwipe_();
        }
        return;
      case SwipePhase.kEnd:
        this.wheelAxis_ = null;
        this.onSwipeEnd_();
        return;
    }
  }

  private clearSwipeIdleTimer_() {
    if (this.swipeIdleTimer_ !== null) {
      clearTimeout(this.swipeIdleTimer_);
      this.swipeIdleTimer_ = null;
    }
  }

  // Keeps how far the window's entries are scrolled, for when it comes back.
  private rememberScroll_() {
    if (this.activeSpaceId_) {
      this.scrollTops_.set(this.activeSpaceId_, this.getSections_().scrollTop);
    }
  }

  // Over the parts of the sidebar that don't scroll (favorites, the space's
  // name, now playing), the wheel scrolls the entries.
  private onWheel_ = (e: WheelEvent) => {
    this.lastWheelAt_ = performance.now();
    if (e.ctrlKey || this.swipe_ || !e.deltaY ||
        Math.abs(e.deltaX) > Math.abs(e.deltaY)) {
      return;
    }
    const sections = this.getSections_();
    for (let el = e.target instanceof Element ? e.target : null;
         el && el !== this; el = el.parentElement) {
      if (el === sections) {
        return;
      }
      const overflow = getComputedStyle(el).overflowY;
      if ((overflow === 'auto' || overflow === 'scroll') &&
          el.scrollHeight > el.clientHeight) {
        return;
      }
    }
    const scale = e.deltaMode === WheelEvent.DOM_DELTA_LINE ? 16 : 1;
    sections.scrollBy({top: e.deltaY * scale, behavior: 'instant'});
  };

  // The fingers lifted: a swipe past SWIPE_SWITCH switches, and one past
  // SWIPE_SETTLE unless the fingers were bringing it back. Others go back.
  private onSwipeEnd_() {
    const swipe = this.swipe_;
    if (swipe) {
      const shift = Math.abs(this.getSwipeShift_(swipe));
      const width = this.getStage_().clientWidth;
      this.endSwipe_(
          !!swipe.target &&
          (shift >= SWIPE_SWITCH * width ||
           (shift >= SWIPE_SETTLE * width && !swipe.back)));
    }
  }

  // While the entries slide, the lists don't scroll: their scrollbars would
  // flash.
  private setSliding_(sliding: boolean) {
    this.getStage_().toggleAttribute('sliding', sliding);
  }

  private startSwipe_() {
    this.hideHoverCard_();
    this.setSliding_(true);
    for (const animation of this.settleAnimations_) {
      animation.cancel();
    }
    this.settleAnimations_ = [];
    this.swipe_ = {offset: 0, direction: 0, target: null, back: false};
    // Usually there already; this catches up on what changed there.
    this.refreshPreviews_(/*neighborsOnly=*/ true);
  }

  // The space |direction| (1 or -1) away from the window's, if any.
  private getNeighborSpace_(direction: number): Space|null {
    const index = this.spaces_.findIndex(space => this.isActiveSpace_(space));
    return direction && index !== -1 ?
        this.spaces_[index + direction] ?? null :
        null;
  }

  // How far the entries moved: with the fingers, up to the sidebar's width,
  // or only a little past the first and the last space.
  private getSwipeShift_(swipe: Swipe): number {
    if (!swipe.target) {
      return Math.sign(swipe.offset) *
          Math.min(Math.abs(swipe.offset) * SWIPE_RESISTANCE,
                   SWIPE_RESISTANCE_MAX_PX);
    }
    const width = this.getStage_().clientWidth;
    return Math.max(-width, Math.min(width, swipe.offset));
  }

  private updateSwipe_() {
    const swipe = this.swipe_!;
    const direction = Math.sign(-swipe.offset);
    if (direction !== swipe.direction) {
      swipe.direction = direction;
      swipe.target = this.getNeighborSpace_(direction);
      this.clearSwipeStyles_();
    }
    if (this.swipeFrame_ === null) {
      this.swipeFrame_ = requestAnimationFrame(() => {
        this.swipeFrame_ = null;
        this.applySwipe_();
      });
    }
  }

  private applySwipe_() {
    timed('compass.applySwipe', () => this.applySwipeUntimed_());
  }

  private applySwipeUntimed_() {
    const swipe = this.swipe_;
    if (!swipe) {
      return;
    }
    const shift = this.getSwipeShift_(swipe);
    const width = this.getStage_().clientWidth;
    const progress = swipe.target ? Math.abs(shift) / width : 0;
    const pane = this.getSpacePane_();
    pane.style.transform = `translateX(${shift}px)`;
    pane.style.opacity = `${1 - progress / 2}`;
    const preview = this.getPreview_(swipe.direction);
    if (preview) {
      preview.style.transform =
          `translateX(${shift + swipe.direction * width}px)`;
      preview.style.opacity = `${0.5 + progress / 2}`;
    }
    // The tint follows.
    this.browserProxy_.handler.previewSpace(swipe.target?.id ?? null, progress);
  }

  // Lets go of the swipe: switches to the space it pulled in, the rest of the
  // way, or goes back.
  private endSwipe_(commit: boolean) {
    const swipe = this.swipe_;
    if (!swipe) {
      return;
    }
    this.swipe_ = null;
    if (this.swipeFrame_ !== null) {
      cancelAnimationFrame(this.swipeFrame_);
      this.swipeFrame_ = null;
    }
    const width = this.getStage_().clientWidth;
    const shift = this.getSwipeShift_(swipe);
    const progress = swipe.target ? Math.abs(shift) / width : 0;
    const direction = swipe.direction;
    const pane = this.getSpacePane_();
    const preview = swipe.target ? this.getPreview_(direction) : null;
    // The animations take over from where the frames left them.
    this.clearSwipeStyles_();
    const paneFrom = {
      opacity: 1 - progress / 2,
      transform: `translateX(${shift}px)`,
    };
    const previewFrom = {
      opacity: 0.5 + progress / 2,
      transform: `translateX(${shift + direction * width}px)`,
    };
    const options: KeyframeAnimationOptions = {
      duration: this.motionAllowed_() ? SLIDE_MS : 0,
      easing: EASE_OUT,
      fill: 'forwards',
    };
    if (commit && swipe.target) {
      this.slideTo_(swipe.target, direction, preview, shift);
      return;
    }
    this.browserProxy_.handler.previewSpace(null, 0);
    this.settleAnimations_ = [pane.animate(
        [paneFrom, {opacity: 1, transform: 'none'}],
        {...options, fill: 'none'})];
    if (!preview) {
      this.settleAnimations_[0]!.finished.then(() => {
        if (!this.swipe_ && !this.slide_) {
          this.setSliding_(false);
        }
      }, () => {});
      return;
    }
    const back = preview.animate(
        [
          previewFrom,
          {opacity: 0.5, transform: `translateX(${direction * width}px)`},
        ],
        options);
    this.settleAnimations_.push(back);
    back.finished.then(() => {
      if (!this.swipe_ && !this.slide_) {
        // Off to the side again.
        back.cancel();
        this.setSliding_(false);
      }
    }, () => {});
  }

  // Switches to |target|: slides its preview (null without one) in from
  // |shift| pixels along, the window's entries out, and the tint along,
  // then asks the browser. The live pane takes the preview's place once the
  // new tree is there (playSlide_()).
  private slideTo_(
      target: Space, direction: number, preview: HTMLElement|null,
      shift: number) {
    timed(
        'compass.slideTo',
        () => this.slideToUntimed_(target, direction, preview, shift));
  }

  private slideToUntimed_(
      target: Space, direction: number, preview: HTMLElement|null,
      shift: number) {
    this.rememberScroll_();
    const width = this.getStage_().clientWidth;
    const progress = Math.abs(shift) / width;
    const options: KeyframeAnimationOptions = {
      duration: this.motionAllowed_() ? SLIDE_MS : 0,
      easing: EASE_OUT,
      fill: 'forwards',
    };
    // The old space leaves as a frozen copy: the browser switches mid-slide
    // and the live pane renders the new space's entries as they arrive,
    // which flashed in the half sliding out. The live pane stays out of sight
    // until the new space's preview has slid in, and takes its place then.
    const pane = this.getSpacePane_();
    const {host, copy} = this.makeGhost_(pane, this.getStage_());
    Object.assign(host.style, {
      height: `${pane.offsetHeight}px`,
      left: '0',
      padding: '0',
      position: 'absolute',
      top: '0',
      width: '100%',
    });
    // The swipe moved the live pane; the copy moves by its animation only.
    copy.style.removeProperty('transform');
    copy.style.removeProperty('opacity');
    const sections = copy.querySelector<HTMLElement>('#sections')!;
    sections.style.overflow = 'hidden';
    sections.scrollTop = this.getSections_().scrollTop;
    const animations = [
      host.animate(
          [
            {opacity: 1 - progress / 2, transform: `translateX(${shift}px)`},
            {opacity: 0.5, transform: `translateX(${-direction * width}px)`},
          ],
          options),
      pane.animate([{opacity: 0}, {opacity: 0}], options),
    ];
    if (preview) {
      animations.push(preview.animate(
          [
            {
              opacity: 0.5 + progress / 2,
              transform: `translateX(${shift + direction * width}px)`,
            },
            {opacity: 1, transform: 'none'},
          ],
          options));
    }
    this.endSlide_();
    // After endSlide_(), which removes the last slide's copy.
    this.slideGhost_ = host;
    this.setSliding_(true);
    const slide: Slide = {
      targetId: target.id,
      direction,
      fromPreview: true,
      switched: false,
      hasTree: false,
      animations,
    };
    this.slide_ = slide;
    this.slideTimer_ = setTimeout(() => this.endSlide_(), SWITCH_TIMEOUT_MS);
    // The tint goes with the slide, frame by frame, until the browser has
    // switched and fades it itself.
    const tint = () => {
      if (this.slide_ !== slide || slide.switched) {
        return;
      }
      const timing = animations[0]!.effect?.getComputedTiming();
      this.browserProxy_.handler.previewSpace(
          target.id, progress + (1 - progress) * (timing?.progress ?? 1));
      if (animations[0]!.playState === 'running') {
        requestAnimationFrame(tint);
      }
    };
    requestAnimationFrame(tint);
    let switched = false;
    const doSwitch = () => {
      if (!switched) {
        switched = true;
        // Another profile's swaps the window, which keeps this page: the
        // new window's tree comes as within a profile.
        this.browserProxy_.handler.switchSpace(target.id);
      }
    };
    // Switching keeps the browser busy for a moment: once the slide has
    // started. A hidden page gets no frames; it switches anyway.
    requestAnimationFrame(() => setTimeout(doSwitch));
    setTimeout(doSwitch, 50);
  }

  // The profiles a space can be assigned to, which come too, are the space
  // editor's (space_editor/).
  private onSetSpaces_(spaces: Space[], activeId: string) {
    this.browserProxy_.handler.getRoomNotices().then(
        ({notices}) => this.roomNotices_ = notices);
    const previousId = this.activeSpaceId_;
    if (previousId && activeId !== previousId) {
      this.onActiveSpaceChanged_(previousId, activeId, spaces);
    }
    // Reordered: the buttons glide to their places.
    const ids = (list: Space[]) => list.map(space => space.id);
    if (ids(spaces).join() !== ids(this.spaces_).join() &&
        ids(spaces).sort().join() === ids(this.spaces_).sort().join()) {
      this.prepareFlip_();
    }
    this.spaces_ = spaces;
    this.activeSpaceId_ = activeId;
    this.refreshPreviews_();
    // The window's profile may have changed: which profiles are other ones.
    this.preloadFavoriteIcons_();
  }

  // The window switched spaces. Unless a swipe slid the new space in
  // already, it slides in when its tree arrives: from the right if it comes
  // after the old one, else from the left.
  private onActiveSpaceChanged_(
      previousId: string, activeId: string, spaces: Space[]) {
    // The space left is a neighbor now, or soon: keep what it showed.
    if (this.favorites_ && this.pinned_ && this.today_) {
      // Not as fetched: the next fetch renders it again.
      this.spaceTreeKeys_.delete(previousId);
      this.spaceTrees_.set(previousId, {
        favorites: this.favorites_,
        pinned: this.pinned_,
        today: this.today_,
        hasPinned: this.hasPinned_,
        pinnedCollapsed: this.pinnedCollapsed_,
        // What it shows when the window comes back to it.
        activeId: this.activeId_,
      });
    }
    if (this.slide_?.fromPreview && !this.slide_.hasTree) {
      // slideTo_() kept its scroll position.
      this.slide_.switched = true;
      return;
    }
    this.rememberScroll_();
    if (this.swipe_) {
      // Ctrl+1–9 mid-swipe.
      this.swipe_ = null;
      this.wheelAxis_ = 'done';
      this.clearSwipeStyles_();
    }
    this.endSlide_();
    this.setSliding_(true);
    const oldIndex = this.spaces_.findIndex(space => space.id === previousId);
    const newIndex = spaces.findIndex(space => space.id === activeId);
    this.slide_ = {
      targetId: activeId,
      direction: newIndex >= oldIndex ? 1 : -1,
      fromPreview: false,
      switched: true,
      hasTree: false,
      animations: [],
    };
    this.slideTimer_ = setTimeout(() => this.endSlide_(), SWITCH_TIMEOUT_MS);
  }

  // The new space's tree is about to replace the old one's.
  private playSlide_(slide: Slide) {
    slide.hasTree = true;
    if (slide.fromPreview) {
      // Its preview is where its entries go: they take its place once it's
      // there.
      Promise.all(slide.animations.map(animation => animation.finished))
          .then(() => {
            if (this.slide_ === slide) {
              this.endSlide_();
            }
          }, () => {});
      return;
    }
    if (!this.motionAllowed_()) {
      this.endSlide_();
      return;
    }
    const stage = this.getStage_();
    const pane = this.getSpacePane_();
    const {host, copy} = this.makeGhost_(pane, stage);
    Object.assign(host.style, {
      height: `${pane.offsetHeight}px`,
      left: '0',
      padding: '0',
      position: 'absolute',
      top: '0',
      width: '100%',
    });
    const sections = copy.querySelector<HTMLElement>('#sections')!;
    sections.style.overflow = 'hidden';
    sections.scrollTop = this.getSections_().scrollTop;
    this.slideGhost_ = host;
    const shift = slide.direction * stage.clientWidth;
    const options = {duration: SLIDE_MS, easing: EASE_OUT};
    slide.animations = [
      host.animate(
          [
            {opacity: 1, transform: 'none'},
            {opacity: 0.5, transform: `translateX(${-shift}px)`},
          ],
          {...options, fill: 'forwards'}),
      pane.animate(
          [
            {opacity: 0.5, transform: `translateX(${shift}px)`},
            {opacity: 1, transform: 'none'},
          ],
          options),
    ];
    Promise.all(slide.animations.map(animation => animation.finished))
        .then(() => {
          if (this.slide_ === slide) {
            this.endSlide_();
          }
        }, () => {});
  }

  // Puts the entries where the switch leaves them, at once: the new space's
  // in place. A swipe's switch that never came leaves the old space's.
  private endSlide_() {
    if (this.slideTimer_ !== null) {
      clearTimeout(this.slideTimer_);
      this.slideTimer_ = null;
    }
    const slide = this.slide_;
    this.slide_ = null;
    if (!slide) {
      return;
    }
    if (!this.swipe_) {
      this.setSliding_(false);
    }
    for (const animation of slide.animations) {
      animation.cancel();
    }
    this.slideGhost_?.remove();
    this.slideGhost_ = null;
    if (slide.fromPreview && !slide.hasTree) {
      this.browserProxy_.handler.previewSpace(null, 0);
    }
    // The previews slid in or out go back to the side, for the new
    // neighbors.
    this.updatePreviews_();
  }

  protected onDragstart_(e: DragEvent) {
    if (!this.startsDrag_(e)) {
      return;
    }
    this.hideHoverCard_();
    const row = (e.target as Element).closest<HTMLElement>('.row, .tile');
    if (!row || !e.dataTransfer) {
      return;
    }
    // A tab tree's head drags its tree.
    this.draggingId_ = row.dataset['dragId'] ?? row.dataset['nodeId']!;
    // A split drags whole, by the pane it's picked up by, which can move
    // along the split instead; with Alt (Option), that pane alone.
    if (row.classList.contains('split')) {
      const pane = this.shadowRoot.elementFromPoint(e.clientX, e.clientY)
                       ?.closest<HTMLElement>('.pane');
      const paneId = pane?.dataset['nodeId'] ?? null;
      if (paneId && e.altKey) {
        this.draggingId_ = paneId;
      } else {
        this.draggingPaneId_ = paneId;
      }
    }
    // A selected entry drags the selection with it, in order.
    const nodeId = row.dataset['nodeId'];
    this.draggingIds_ = nodeId && this.inSelection_(nodeId) ?
        this.getOrderedSelection_() :
        [];
    this.dragActive_ = true;
    e.dataTransfer.effectAllowed = 'move';
    // A type of Compass's own, not text: an app taking text (a text editor,
    // a chat) would take the drop and keep the entry from opening in a
    // little window where it's dropped (onDragend_).
    e.dataTransfer.setData(SIDEBAR_ENTRY_TYPE, this.draggingId_);
    row.setAttribute('dragging', '');
  }

  protected onDragover_(e: DragEvent) {
    const drop = this.findDropTarget_(e);
    this.showDropTarget_(drop);
    if (drop) {
      e.preventDefault();
      e.dataTransfer!.dropEffect = this.draggingId_ ? 'move' : 'copy';
    }
  }

  // A drop the page doesn't take would navigate the sidebar to it, so the
  // document takes every drag; only drop targets accept one.
  private onDocumentDragover_ = (e: DragEvent) => {
    if (!this.draggingId_ && e.dataTransfer?.types.includes('text/uri-list')) {
      this.linkDragging_ = true;
    }
    if (!e.defaultPrevented) {
      e.preventDefault();
      e.dataTransfer!.dropEffect = 'none';
    }
  };

  private onDocumentDrop_ = (e: DragEvent) => {
    e.preventDefault();
    this.linkDragging_ = false;
  };

  // A link dragged out of the page again.
  private onDocumentDragleave_ = (e: DragEvent) => {
    if (!e.relatedTarget) {
      this.linkDragging_ = false;
    }
  };

  protected onDragleave_(e: DragEvent) {
    const sections = e.currentTarget as HTMLElement;
    if (!sections.contains(e.relatedTarget as globalThis.Node | null)) {
      this.showDropTarget_(null);
    }
  }

  protected onDrop_(e: DragEvent) {
    e.preventDefault();
    const drop = this.dropTarget_;
    if (drop && this.draggingIds_.length > 1) {
      // Several go into the list (not into a split, which findDropTarget_
      // doesn't offer them).
      if (!drop.position.startsWith('split-')) {
        this.browserProxy_.handler.moveNodes(
            this.draggingIds_, drop.parent.id, drop.index);
      }
    } else if (drop && drop.position.startsWith('pane-')) {
      const pane = this.movingPane_();
      if (pane) {
        this.browserProxy_.handler.moveNode(pane.id, drop.parent.id, drop.index);
      }
    } else if (drop && this.draggingId_ && drop.position.startsWith('split-')) {
      this.browserProxy_.handler.splitNode(
          this.draggingId_, drop.parent.id, drop.position === 'split-left');
    } else if (drop && this.draggingId_) {
      this.browserProxy_.handler.moveNode(
          this.draggingId_, drop.parent.id, drop.index);
    } else if (drop) {
      // The first URL of the list; lines starting with # are comments.
      const url = e.dataTransfer!.getData('text/uri-list')
                      .split(/\r?\n/)
                      .find(line => line && !line.startsWith('#'));
      if (url) {
        this.browserProxy_.handler.openLink(url, drop.parent.id, drop.index);
      }
    }
    // What's dropped into a folded Pinned shows: it unfolds.
    if (drop && this.pinnedCollapsed_ && this.isInPinned_(drop.parent)) {
      this.setPinnedCollapsed_(false, true);
    }
    this.endDrag_();
  }

  private isInPinned_(node: Node): boolean {
    for (let n: Node|undefined = node; n; n = this.parents_.get(n.id)) {
      if (n === this.pinned_) {
        return true;
      }
    }
    return false;
  }

  // An entry that nothing took (a drop in the sidebar ends the drag first)
  // may have been dropped outside every window: the browser checks where the
  // pointer is and opens it in a little window there.
  protected onDragend_(e: DragEvent) {
    if (this.draggingId_ && this.draggingIds_.length < 2 &&
        e.dataTransfer?.dropEffect === 'none') {
      this.browserProxy_.handler.dropNodeOutside(
          this.draggingId_, Math.round(e.clientX), Math.round(e.clientY));
    }
    this.endDrag_();
  }

  private endDrag_() {
    this.showDropTarget_(null);
    this.shadowRoot.querySelector('[dragging]')?.removeAttribute('dragging');
    this.shadowRoot.querySelector('.space[drop]')?.removeAttribute('drop');
    this.clearSpaceDrop_();
    this.draggingId_ = null;
    this.draggingIds_ = [];
    this.draggingPaneId_ = null;
    this.draggingSpaceId_ = null;
    this.dragActive_ = false;
  }

  private showDropTarget_(drop: DropTarget|null) {
    if (this.dropTarget_?.target !== drop?.target ||
        this.dropTarget_?.position !== drop?.position) {
      this.dropTarget_?.target.removeAttribute('drop');
      drop?.target.setAttribute('drop', drop.position);
    }
    this.dropTarget_ = drop;
  }

  // Tab rows take drops before (top half) or after (bottom half) them; folder
  // rows also take drops into them (middle third). Anywhere else in a section
  // drops at its end. Favorites' tiles take drops before (left half) or after
  // (right half) them, and the rest of the grid at its end. Returns null where the dragged entry (or link) can't
  // go; the browser checks again.
  private findDropTarget_(e: DragEvent): DropTarget|null {
    const dragged =
        this.draggingId_ ? this.nodes_.get(this.draggingId_) ?? null : null;
    const isLink = !this.draggingId_ &&
        !!e.dataTransfer?.types.includes('text/uri-list');
    if (!dragged && !isLink) {
      return null;
    }
    const element = e.target as Element;
    let drop: DropTarget|null = null;
    const row = element.closest<HTMLElement>('.row');
    const tile = element.closest<HTMLElement>('.tile');
    const grid = element.closest<HTMLElement>('#favorites');
    if (tile && this.favorites_) {
      const node = this.nodes_.get(tile.dataset['nodeId']!);
      if (!node) {
        return null;
      }
      const rect = tile.getBoundingClientRect();
      const after = e.clientX - rect.left >= rect.width / 2;
      drop = {
        parent: this.favorites_,
        index: this.favorites_.children.indexOf(node) + (after ? 1 : 0),
        target: tile,
        position: after ? 'after' : 'before',
      };
    } else if (grid && this.favorites_) {
      drop = {
        parent: this.favorites_,
        index: this.favorites_.children.length,
        target: grid,
        position: 'end',
      };
    } else if (row) {
      const node = this.nodes_.get(row.dataset['nodeId']!);
      const parent = node && this.parents_.get(node.id);
      if (!node || !parent) {
        return null;
      }
      const rect = row.getBoundingClientRect();
      const y = (e.clientY - rect.top) / rect.height;
      // A tab on a split's pane, in its middle half: it joins the split
      // (up to four panes), next to that pane on the side it's dropped on.
      const paneElement = element.closest<HTMLElement>('.pane');
      const pane =
          paneElement && this.nodes_.get(paneElement.dataset['nodeId']!);
      // Several selected entries don't split: they go before or after.
      const several = this.draggingIds_.length > 1;
      // A pane along its own split: before or after another of its panes.
      const moving = several ? null : this.movingPane_();
      if (moving && pane && paneElement && pane !== moving &&
          this.parents_.get(moving.id) === node) {
        const paneRect = paneElement.getBoundingClientRect();
        const rtl = getComputedStyle(row).direction === 'rtl';
        const before =
            (e.clientX - paneRect.left < paneRect.width / 2) !== rtl;
        return {
          parent: node,
          index: node.children.indexOf(pane) + (before ? 0 : 1),
          target: paneElement,
          position: before ? 'pane-before' : 'pane-after',
        };
      }
      if (dragged && !several && pane && paneElement &&
          this.canJoinSplit_(dragged, node) && y > 1 / 4 && y < 3 / 4) {
        const paneRect = paneElement.getBoundingClientRect();
        const rtl = getComputedStyle(row).direction === 'rtl';
        const left =
            (e.clientX - paneRect.left < paneRect.width / 2) !== rtl;
        return {
          parent: pane,
          index: 0,
          target: paneElement,
          position: left ? 'split-left' : 'split-right',
        };
      }
      // A tab on another tab's middle half: side by side, on the side it's
      // dropped on.
      if (dragged && !several && this.canSplit_(dragged, node) && y > 1 / 4 &&
          y < 3 / 4) {
        const rtl = getComputedStyle(row).direction === 'rtl';
        const left = (e.clientX - rect.left < rect.width / 2) !== rtl;
        return {
          parent: node,
          index: 0,
          target: row,
          position: left ? 'split-left' : 'split-right',
        };
      }
      if (node.type === NodeType.kFolder && y > 1 / 3 && y < 2 / 3) {
        drop = {
          parent: node,
          index: node.children.length,
          target: row,
          position: 'into',
        };
      } else if (this.isDrawnTree_(parent) && parent.children[0] === node) {
        // A tab tree's head: before it is before the tree, and after it the
        // first entry under it (or after the tree, collapsed).
        const after = y >= 0.5;
        const outer = this.parents_.get(parent.id);
        if (after && !parent.collapsed) {
          drop = {parent, index: 1, target: row, position: 'after'};
        } else {
          if (!outer) {
            return null;
          }
          drop = {
            parent: outer,
            index: outer.children.indexOf(parent) + (after ? 1 : 0),
            target: row,
            position: after ? 'after' : 'before',
          };
        }
      } else {
        const after = y >= 0.5;
        drop = {
          parent,
          index: parent.children.indexOf(node) + (after ? 1 : 0),
          target: row,
          position: after ? 'after' : 'before',
        };
      }
    } else {
      const section = element.closest<HTMLElement>('.section');
      const root = section?.id === 'pinned' ? this.pinned_ : this.today_;
      if (!section || !root) {
        return null;
      }
      drop = {
        parent: root,
        index: root.children.length,
        target: section,
        position: 'end',
      };
    }
    return this.canDrop_(dragged, drop.parent) ? drop : null;
  }

  // The pane a drag moves along its split: the one a split was picked up
  // by, or a pane dragged alone (with Alt).
  private movingPane_(): Node|null {
    const id = this.draggingPaneId_ ?? this.draggingId_;
    const pane = id ? this.nodes_.get(id) : undefined;
    const split = pane && this.parents_.get(pane.id);
    return pane && split?.type === NodeType.kSplit ? pane : null;
  }

  // Mirrors SpaceModel::CanSplit() for a tab entry dragged onto a tab entry,
  // outside the favorites.
  // Mirrors SpaceModel::CanSplit() for a split: kMaxSplitPanes.
  private canJoinSplit_(dragged: Node, split: Node): boolean {
    return split.type === NodeType.kSplit && dragged.type === NodeType.kTab &&
        split.children.length < MAX_SPLIT_PANES &&
        !split.children.includes(dragged) &&
        this.parents_.get(dragged.id) !== this.favorites_;
  }

  private canSplit_(dragged: Node, target: Node): boolean {
    return dragged !== target && dragged.type === NodeType.kTab &&
        target.type === NodeType.kTab &&
        this.parents_.get(dragged.id) !== this.favorites_ &&
        this.parents_.get(target.id) !== this.favorites_;
  }

  // Mirrors SpaceModel::CanMove() for the cases the page can see. A link
  // (|dragged| null) goes wherever a new tab can. Favorites only take tabs.
  private canDrop_(dragged: Node|null, parent: Node): boolean {
    if (parent === this.favorites_) {
      return !dragged || dragged.type === NodeType.kTab;
    }
    // Incognito has no Pinned (its root stays empty, so it's the only node).
    if (!this.hasPinned_ && parent === this.pinned_) {
      return false;
    }
    for (let node: Node|undefined = parent; node;
         node = this.parents_.get(node.id)) {
      if (node === dragged) {
        return false;
      }
    }
    if (parent.type === NodeType.kSplit) {
      return false;
    }
    // Dividers are Pinned's: none in Today, but in a folder there, nor in a
    // tab tree.
    if (dragged?.type === NodeType.kDivider &&
        (parent === this.today_ || parent.tabTree)) {
      return false;
    }
    return true;
  }

  private index_(node: Node, parent: Node|null) {
    this.nodes_.set(node.id, node);
    if (parent) {
      this.parents_.set(node.id, parent);
    }
    for (const child of node.children) {
      this.index_(child, node);
    }
  }

  private unindex_(node: Node) {
    this.nodes_.delete(node.id);
    this.parents_.delete(node.id);
    for (const child of node.children) {
      this.unindex_(child);
    }
  }

  private onSetTree_(tree: Tree) {
    timed('compass.onSetTree', () => this.onSetTreeUntimed_(tree));
  }

  private onSetTreeUntimed_(tree: Tree) {
    if (this.slide_ && !this.slide_.hasTree) {
      // The entries replacing the old space's go where that space's were
      // left, or to the top: they kept the old space's scroll position, and
      // jumped there once its preview made way. Before the frame, with the
      // entries' own rows rendered; out of sight or about to slide in.
      const slide = this.slide_;
      this.pendingScroll_ = slide;
      this.updateComplete.then(() => requestAnimationFrame(() => {
        if (this.pendingScroll_ === slide) {
          this.pendingScroll_ = null;
          this.getSections_().scrollTop =
              this.scrollTops_.get(slide.targetId) ?? 0;
        }
      }));
      this.playSlide_(this.slide_);
    }
    this.refreshPreviews_();
    // Another profile's favorites (a switch to its space): its tiles fade in
    // and the space under them glides to its new place, rather than jumping.
    const ids = (root: Node|null) =>
        root?.children.map(node => node.id).join() ?? '';
    const stageTop = this.favorites_ && this.motionAllowed_() &&
            ids(this.favorites_) !== ids(tree.favorites) ?
        this.getStage_().getBoundingClientRect().top :
        null;
    this.nodes_.clear();
    this.parents_.clear();
    this.index_(tree.favorites, null);
    this.index_(tree.pinned, null);
    this.index_(tree.today, null);
    this.favorites_ = tree.favorites;
    this.pinned_ = tree.pinned;
    this.hasPinned_ = tree.hasPinned;
    this.pinnedCollapsed_ = tree.pinnedCollapsed;
    this.today_ = tree.today;
    this.activeId_ = tree.activeId;
    if (stageTop !== null) {
      this.updateComplete.then(() => this.glideFavorites_(stageTop));
    }
    // Lit renders it in microtasks, before the renderer paints or answers the
    // browser's next request.
    this.browserProxy_.handler.treeShown();
  }

  // Another profile's favorites (a switch to its space) take the old ones'
  // place at once, their icons loaded ahead (preloadFavoriteIcons_()), and
  // the space under them glides to its new place rather than jumping. They
  // faded in from nothing, with blank icons until those loaded: the row went
  // empty on every switch across profiles; crossfading two rows of tiles
  // that stretch to fill them looked like tiles resizing.
  private glideFavorites_(oldStageTop: number) {
    const stage = this.getStage_();
    const shift = oldStageTop - stage.getBoundingClientRect().top;
    if (Math.abs(shift) >= 0.5) {
      stage.animate(
          [{transform: `translateY(${shift}px)`}, {transform: 'none'}],
          {duration: SLIDE_MS, easing: EASE_OUT});
    }
  }

  // Loads the icons of other profiles' favorites, as the tiles will ask for
  // them once the window shows one of their spaces, and keeps them, so they
  // come from the page's memory cache, decoded. Only those of the spaces'
  // trees fetched last.
  private preloadFavoriteIcons_() {
    const ownProfile = this.getProfileId_();
    const wanted = new Set<string>();
    for (const space of this.spaces_) {
      const tree = this.spaceTrees_.get(space.id);
      if (!tree || space.profileId === ownProfile) {
        continue;
      }
      for (const node of tree.favorites.children) {
        if (node.url) {
          wanted.add(getFaviconUrl(node.url, 32, space.profileId));
        }
      }
    }
    for (const url of this.favoriteIcons_.keys()) {
      if (!wanted.has(url)) {
        this.favoriteIcons_.delete(url);
      }
    }
    for (const url of wanted) {
      if (!this.favoriteIcons_.has(url)) {
        const icon = new Image();
        icon.src = url;
        icon.decode().catch(() => {});
        this.favoriteIcons_.set(url, icon);
      }
    }
  }

  private onNodeAdded_(parentId: string, index: number, node: Node) {
    const parent = this.nodes_.get(parentId);
    if (!parent || this.nodes_.has(node.id)) {
      return;
    }
    this.prepareFlip_();
    parent.children.splice(index, 0, node);
    this.index_(node, parent);
    this.requestUpdate();
    this.addedTabId_ = node.type === NodeType.kTab ? node.id : null;
    if (this.activeId_ !== null && this.nodes_.get(this.activeId_) === node) {
      // Active before it had a row (onActiveNodeChanged_()).
      const id = node.id;
      this.revealRowSoon_(id, () => this.activeId_ === id);
    }
  }

  private onNodeMoved_(id: string, newParentId: string, index: number) {
    const node = this.nodes_.get(id);
    const oldParent = this.parents_.get(id);
    const newParent = this.nodes_.get(newParentId);
    if (!node || !oldParent || !newParent) {
      return;
    }
    this.prepareFlip_();
    oldParent.children.splice(oldParent.children.indexOf(node), 1);
    newParent.children.splice(index, 0, node);
    this.parents_.set(id, newParent);
    this.requestUpdate();
  }

  private onNodeChanged_(
      id: string, title: string, customTitle: string, url: string,
      collapsed: boolean, tabTree: boolean, savedUrl: string,
      offSavedSite: boolean) {
    const node = this.nodes_.get(id);
    if (!node) {
      return;
    }
    if (node.collapsed !== collapsed || node.tabTree !== tabTree) {
      // Another window collapsed or expanded it, or it became a tab tree
      // (Cmd+Z brought one back) or a plain folder.
      this.prepareFlip_();
    }
    node.title = title;
    node.customTitle = customTitle;
    node.url = url;
    node.collapsed = collapsed;
    node.tabTree = tabTree;
    node.savedUrl = savedUrl;
    node.offSavedSite = offSavedSite;
    this.requestUpdate();
  }

  private onNodeLiveChanged_(id: string, live: boolean) {
    const node = this.nodes_.get(id);
    if (node) {
      node.live = live;
      this.requestUpdate();
    }
    // A tab opened in this window adds its entry, then goes live. Entries
    // from other windows, sync or a live folder don't.
    if (live && id === this.addedTabId_ && id !== this.activeId_) {
      this.onBackgroundTabOpened_(id);
    }
    this.addedTabId_ = null;
  }

  private onNodeAudioChanged_(id: string, audio: AudioState) {
    const node = this.nodes_.get(id);
    if (node) {
      node.audio = audio;
      this.requestUpdate();
    }
  }

  // Claude is acting in the tab, or stopped (docs/design/claude.md).
  private onNodeClaudeChanged_(id: string, claude: boolean) {
    const node = this.nodes_.get(id);
    if (node) {
      node.claude = claude;
      this.requestUpdate();
    }
  }

  private onNodeRemoved_(id: string) {
    if (id === this.hoverId_) {
      this.hideHoverCard_();
    }
    const node = this.nodes_.get(id);
    const parent = this.parents_.get(id);
    if (!node || !parent) {
      return;
    }
    this.prepareFlip_();
    parent.children.splice(parent.children.indexOf(node), 1);
    this.unindex_(node);
    // Maybe to a neighbor (Move to Space).
    this.refreshPreviews_();
    this.requestUpdate();
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-sidebar-app': CompassSidebarAppElement;
  }
}

customElements.define(CompassSidebarAppElement.is, CompassSidebarAppElement);
