// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_SIDEBAR_SIDEBAR_HEADER_H_
#define COMPASS_BROWSER_UI_VIEWS_SIDEBAR_SIDEBAR_HEADER_H_

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/command_observer.h"
#include "chrome/browser/ui/content_settings/content_setting_image_view_delegate.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/bubble_anchor_util_views.h"
#include "chrome/browser/ui/views/location_bar/icon_label_bubble_view.h"
#include "chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_top_container.h"
#include "compass/browser/shortcuts/shortcut_settings.h"
#include "compass/browser/ui/views/site_actions/address_actions.h"
#include "components/prefs/pref_change_registrar.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"

class BackForwardButton;
class BrowserWindowInterface;
class ExpandOnHoverLock;
class ExtensionsToolbarDesktop;
class PinnedToolbarActionsContainer;
class ReloadButton;
class ToolbarView;
class WebAppContentSettingsContainer;

namespace actions {
class ActionItem;
}  // namespace actions

namespace tabs {
class VerticalTabStripStateController;
}  // namespace tabs

namespace views {
class Textfield;
class Background;
class BubbleAnchor;
class Button;
class ImageButton;
class LabelButton;
class WidgetDelegate;
}  // namespace views

namespace views {
class ContextMenuController;
}  // namespace views

namespace compass {

namespace downloads_bubble {
class DownloadsHoverOpener;
}  // namespace downloads_bubble

class CollapseButtonWatcher;
class CompassShieldButton;

class TranslateContextMenu;
class TranslatePillMenu;
struct SiteActionsBubble;

// The vertical tab strip region's top: upstream's row (traffic lights,
// collapse button, combo button) plus back, forward and reload at the row's
// right end and, under it, a pill with the active tab's host that opens the
// command bar, with a site info button at its left and the location bar's
// content setting icons (blocked pop-ups, a quiet permission prompt, ...) at
// its right. In vertical tab mode it also holds the toolbar's extensions,
// pinned actions and app menu, and the toolbar is hidden. Collapsed, only the
// app menu and the content setting icons show, and a bubble that
// anchors to the extensions or pinned actions expands the sidebar until it
// closes. See docs/design/command-bar.md, "Slice 2" and "Slice 3". With
// prefs::kToolbarActionsInSiteInfo, the extensions and pinned actions are
// held but not shown: the site information popup lists them ("Toolbar
// actions in site info").
class SidebarHeader : public VerticalTabStripTopContainer,
                      public gfx::AnimationDelegate,
                      public CommandObserver,
                      public TabStripModelObserver,
                      public IconLabelBubbleView::Delegate,
                      public ContentSettingImageViewDelegate,
                      public ShortcutSettings::Observer {
  METADATA_HEADER(SidebarHeader, VerticalTabStripTopContainer)

 public:
  DECLARE_USER_DATA(SidebarHeader);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kSiteInfoButtonElementId);

  SidebarHeader(tabs::VerticalTabStripStateController* state_controller,
                actions::ActionItem* root_action_item,
                BrowserWindowInterface* browser);
  SidebarHeader(const SidebarHeader&) = delete;
  SidebarHeader& operator=(const SidebarHeader&) = delete;
  ~SidebarHeader() override;

  static SidebarHeader* From(BrowserWindowInterface* browser);

  BrowserWindowInterface* browser() const { return browser_; }
  downloads_bubble::DownloadsHoverOpener* downloads_hover_for_testing() {
    return downloads_hover_.get();
  }

  // The text the pill shows for |url|.
  static std::u16string GetPillText(const GURL& url);

  // The window's toolbar is initialized (|toolbar|) or about to be destroyed
  // (null). Takes the toolbar's controls in vertical tab mode; gives them
  // back before the toolbar goes away.
  void SetToolbar(ToolbarView* toolbar);

  // Whether the toolbar's controls are here, so the toolbar is hidden.
  bool HoldsToolbarControls() const { return !moved_views_.empty(); }

  // Whether the window shows the toolbar in Compass's look
  // (prefs::kShowToolbar in vertical tab mode): the top of the page's card,
  // with the header's rounded hovers and pill, without the profile button.
  bool StylesToolbar() const;

  // Whether the extensions and pinned actions (downloads among them) are
  // held here but shown in the site information popup instead of a row under
  // the pill (prefs::kToolbarActionsInSiteInfo).
  bool ShowsToolbarActionsInSiteInfo() const;
  // Whether, with the toolbar actions in site info, the pinned extensions
  // still show in a row under the pill (Discord "UI Refresh", idea 1): site
  // info then lists only the others.
  bool ShowsPinnedExtensionsRow() const;
  // Whether Downloads is in that row too (prefs::kDownloadsInRow).
  bool ShowsDownloadsInRow() const;
  // Lays out again when extensions are pinned or unpinned (the row).
  void OnPinnedExtensionsChanged();
  // The extensions' row holds only the pinned ones while site info holds the
  // toolbar actions (its tiles open the extensions menu). It has no outline:
  // compass_color_mixers.cc.
  void UpdateExtensionsLook();
  // The toolbar's extensions and pinned actions while they're here, else
  // null.
  ExtensionsToolbarDesktop* GetExtensionsToolbar();
  PinnedToolbarActionsContainer* GetPinnedToolbarActions();
  // Whether |view| is in the extensions or pinned actions while they're in
  // site info, so a bubble anchored to it would point at nothing.
  bool IsInHiddenToolbarActions(const views::View* view) const;
  // Where those bubbles go (an extension's popup, the extensions menu, the
  // downloads bubble): the site info button, else the pill.
  views::View* GetSiteInfoAnchorView();

  // Address actions (docs/design/command-bar.md, "Address actions") that
  // site info's tiles run through the header, pointing at |anchor| when
  // their button isn't in the address: Translate (into the user's language,
  // or its menu once translated), and Compass Shield's panel.
  bool CanTranslate() const;
  void PressTranslate(views::View* anchor);
  bool CanUseShield() const;
  void ToggleShieldPanel(views::View* anchor);

  // Where bubbles go that upstream anchors to the hidden toolbar: the pill,
  // also while the sidebar is collapsed (see UpdateExpandLock()).
  views::View* GetBubbleAnchorView();
  // Where bubbles go that upstream aligns with the location bar's page info
  // icon (permission prompts): the site info button, else the pill. Nullopt
  // while neither is drawn, so upstream falls back to the app menu.
  std::optional<bubble_anchor_util::AnchorConfiguration>
  GetPageInfoAnchorConfiguration();

  // Updates the content setting icons from the active tab, as the location
  // bar updates its own.
  void UpdateContentSettingsIcons();

  // Shows the Reader button while the active tab is an article or in Reader
  // (docs/design/reader-mode.md), highlighted in Reader.
  void UpdateCopyLinkButton();
  void OnCopyLinkPressed();
  // Compass Shield (docs/design/ad-blocker.md, "Compass Shield"): follows
  // the active tab; OnShieldChanged() makes room for it as it shows, hides
  // or its count changes width.
  void UpdateShieldButton();
  void OnShieldChanged();
  void OnReaderButtonPrefChanged();
  void UpdateReaderButton();

  // Shows the translate button from the active tab's TranslationTabState
  // (docs/design/translation.md, "What the user sees"): offering, the
  // download's progress, translated, or failed.
  void UpdateTranslateButton();

  // Whether the header has its pill now: vertical tabs, not laid out
  // collapsed. Without it, upstream's translate bubble stays.
  bool HasPill() const;

  // After a switch to another profile's space (sidebar_swap.cc): this
  // window's header grows or shrinks from |old|'s height to its own, and
  // its extensions and pinned actions fade in, instead of the page under it
  // jumping.
  void ContinueFrom(const SidebarHeader& old);

  // Gives the sidebar pane focus, starting at the back button, as focusing
  // the toolbar does. False if it can't take focus.
  bool FocusToolbarControls();
  // Gives the sidebar pane focus on the app menu button, as focusing the
  // toolbar's app menu does. False if it can't take focus.
  bool FocusAppMenu();

  // The app menu's button (docs/design/command-bar.md, "The app menu's
  // button"): the sidebar's page draws it, before the spaces, and upstream's
  // is kept unseen where that is, for its menu, its bubbles and the
  // keyboard. Opens the menu, unless the toolbar has it.
  void ShowAppMenu();
  // Where the page drew it, in the page.
  void SetAppMenuBounds(const gfx::Rect& bounds_in_page);
  // Runs |callback| when upstream's button gains or loses focus, or opens
  // or closes its menu or a bubble.
  using AppMenuStateCallback =
      base::RepeatingCallback<void(bool focused, bool open)>;
  base::CallbackListSubscription AddAppMenuStateCallback(
      AppMenuStateCallback callback);

  BackForwardButton* back_button_for_testing() { return back_; }
  BackForwardButton* forward_button_for_testing() { return forward_; }
  ReloadButton* reload_button_for_testing() { return reload_; }
  views::LabelButton* pill_for_testing() { return pill_; }
  views::View* collapse_button_for_testing() { return collapse_button_; }

  // The toolbar's button that expands the collapsed sidebar, at its start:
  // shown while it's styled and the card covers the collapse button's
  // place, as the same button (its icon and tooltip are the collapse
  // action's, which say "expand" then: UpdateCollapseAction()).
  void UpdateToolbarExpandButton();
  // The toolbar's leading inset that puts it where the collapse button is
  // centered, while it shows; none otherwise.
  std::optional<int> GetToolbarExpandButtonInset() const;
  // UpdateToolbarExpandButton() from the toolbar's layout, which lays it
  // out next.
  void UpdateToolbarExpandButtonInLayout();
  views::LabelButton* toolbar_expand_button_for_testing() {
    return toolbar_expand_;
  }
  views::ImageButton* site_info_button_for_testing() { return site_info_; }
  views::ImageButton* reader_button_for_testing() { return reader_; }
  views::ImageButton* copy_link_button_for_testing() { return copy_link_; }
  CompassShieldButton* shield_button_for_testing() { return shield_; }
  views::LabelButton* translate_button_for_testing() { return translate_; }
  // Pin Tab, Screenshot or Share's button in the address.
  views::ImageButton* address_action_button_for_testing(AddressAction action) {
    for (const ExtraAction& extra : extra_actions_) {
      if (extra.action == action) {
        return extra.button;
      }
    }
    return nullptr;
  }
  WebAppContentSettingsContainer* content_settings_for_testing() {
    return content_settings_;
  }
  // The downloads' progress the site info button shows while the toolbar
  // actions are in site info: 0 to 1, -1 while the size isn't known, none
  // without downloads in progress.
  std::optional<double> download_progress_for_testing() const;

  // VerticalTabStripTopContainer:
  views::ProposedLayout CalculateProposedLayout(
      const views::SizeBounds& size_bounds) const override;
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;
  bool IsPositionInWindowCaption(const gfx::Point& point) override;
  void ViewHierarchyChanged(
      const views::ViewHierarchyChangedDetails& details) override;

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;

  // CommandObserver:
  void EnabledStateChangedForCommand(int id, bool enabled) override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;

  // IconLabelBubbleView::Delegate:
  SkColor GetIconLabelBubbleSurroundingForegroundColor() const override;
  SkColor GetIconLabelBubbleBackgroundColor() const override;

  // ShortcutSettings::Observer:
  void OnShortcutsChanged() override;

  // ContentSettingImageViewDelegate:
  bool ShouldHideContentSettingImage() override;
  content::WebContents* GetContentSettingWebContents() override;
  ContentSettingBubbleModelDelegate* GetContentSettingBubbleModelDelegate()
      override;

 private:
  // Where the caption buttons start over the header (with the sidebar on
  // the right, off macOS; GetSidebarTrailingCaptionWidth()), in its
  // coordinates; the int's maximum where there are none.
  int GetTrailingCaptionX() const;

  class DownloadProgress;
  class ProgressRing;

  // A toolbar view held here, and where it was in the toolbar.
  struct MovedView {
    raw_ptr<views::View> view;
    size_t toolbar_index;
  };

  // A button in the extensions or pinned actions slot, and whether a bubble
  // or menu anchors to it.
  struct WatchedButton {
    raw_ptr<views::Button> button;
    bool anchored = false;
    base::CallbackListSubscription subscription;
  };

  // Moves the toolbar's extensions, pinned actions and app menu into their
  // slots, or back to the toolbar.
  void TakeToolbarControls();
  // The divider after the pinned actions: |size| and |margins|.
  void SetPinnedDividerLook(const gfx::Size& size, const gfx::Insets& margins);
  void ReturnToolbarControls();
  void OnModeChanged(tabs::VerticalTabStripStateController* controller);
  // prefs::kToolbarActionsInSiteInfo changed.
  void OnToolbarActionsPlacementChanged();
  // Whether the header should hold the toolbar's controls: in vertical tab
  // mode, unless the user keeps the toolbar (prefs::kShowToolbar).
  bool ShouldHoldToolbarControls() const;
  // Takes or returns the toolbar's controls as ShouldHoldToolbarControls()
  // says.
  void UpdateToolbarControls();
  // prefs::kShowToolbar changed.
  void OnShowToolbarChanged();
  // Gives the toolbar Compass's look, or upstream's back, as StylesToolbar()
  // says: the profile button and the divider before it, the address field's
  // focus ring, and a theme change so the address field and the buttons'
  // hovers repaint (GetToolbarLocationBarBackground(),
  // GetSidebarHeaderButtonCornerRadius()).
  void UpdateToolbarStyle();
  // The toolbar's button that expands the collapsed sidebar, at its start:
  // shown while it's styled and the sidebar is collapsed, with the collapse
  // button's icon and tooltip (they say "expand" then).
  void OnToolbarExpandPressed();
  // Whether the card's edge has passed under the collapse button's place.
  bool ToolbarExpandButtonFits() const;
  // The collapse button's center as the toolbar's expand button takes over
  // (toggle_center_x_), no further left than the collapsed toolbar allows.
  std::optional<int> GetToolbarToggleCenterX() const;
  // The toolbar's x in the window, as the layout under way puts it.
  int GetToolbarXInWidget() const;
  // |x| of the toolbar's browser view, in the widget. Null outside one.
  std::optional<int> BrowserViewXToWidget(int x) const;
  // Notes where the collapse button is (toggle_center_x_), open.
  void RecordToggleCenter();
  // Shows the downloads' progress around the site info button while the
  // toolbar actions are in site info (the downloads button isn't drawn).
  void UpdateDownloadRing();

  // Watches the header's buttons, minus those under |removed| (a subtree
  // about to leave it).
  void WatchButtons(const views::View* removed);
  void OnAnchorCountChanged(WatchedButton* watched, size_t count);
  // Keeps the sidebar expanded while a watched button is anchored: collapsed,
  // the header isn't drawn and the bubble would point at nothing.
  void UpdateExpandLock();

  // Whether the header lays out as collapsed at |width|: only the app menu
  // and the content setting icons show, in a column.
  bool IsLaidOutCollapsed(int width) const;
  // Stacks the content setting icons in a column while laid out collapsed,
  // and in a row in the pill otherwise.
  void UpdateContentSettingsOrientation();
  // Gives the region pane focus, starting at |view|.
  bool SetPaneFocus(views::View* view);

  // Shows the active tab's URL in the pill, its security icon on the site
  // info button and its loading state on reload.
  void UpdateForActiveTab();
  // Makes room in the pill for the site info button and the content setting
  // icons that show.
  void UpdatePillInsets();
  // Whether the address has room for the buttons pinned to it: a wide
  // enough sidebar, or Compass's toolbar.
  bool HasAddressRoom() const;
  // The buttons pinned to the address, left to right: Pin Tab, Screenshot,
  // Share, Translate, Reader, Compass Shield, Copy Link.
  std::vector<views::View*> GetAddressButtons() const;
  int AddressButtonWidth(const views::View* button) const;
  // Moves the address buttons into the toolbar's address field while
  // Compass's toolbar shows (StylesToolbar()), and back into the pill.
  void UpdateAddressButtonsPlace();
  // prefs::kCompactToolbar or kToolbarColor changed.
  void OnToolbarLookPrefChanged();
  void OnPillPressed();
  void OnSiteInfoPressed();
  void OnReaderPressed();
  void OnTranslatePressed();
  // The translate button's menu (TranslatePillMenu), from its press or a
  // right-click, pointing at |anchor| (the button, or site info).
  void ShowTranslateMenu(views::View* anchor);
  // prefs::kAddressActions changed: the buttons in the address follow.
  void OnAddressActionsChanged();
  // Pin Tab, Screenshot and Share's buttons, at the pill's left of the
  // others, while the user pinned them and the page has them.
  void UpdateExtraActionButtons();
  void OnExtraActionPressed(AddressAction action);
  // Its width in the pill, when it shows.
  int TranslateButtonWidth() const;
  // The same for Compass Shield's.
  int ShieldButtonWidth() const;

  const raw_ptr<tabs::VerticalTabStripStateController> state_controller_;
  const raw_ptr<BrowserWindowInterface> browser_;
  // Upstream's, in the top row.
  const raw_ptr<views::View> collapse_button_;
  const raw_ptr<views::View> combo_button_;
  raw_ptr<BackForwardButton> back_ = nullptr;
  raw_ptr<BackForwardButton> forward_ = nullptr;
  raw_ptr<ReloadButton> reload_ = nullptr;
  raw_ptr<views::LabelButton> pill_ = nullptr;
  raw_ptr<views::ImageButton> site_info_ = nullptr;
  // Inside the pill, at its right: the content setting icons, then Reader.
  raw_ptr<WebAppContentSettingsContainer> content_settings_ = nullptr;
  raw_ptr<views::ImageButton> reader_ = nullptr;
  // At the pill's right end: copies the page's address (#35).
  raw_ptr<views::ImageButton> copy_link_ = nullptr;
  bool show_copy_link_ = false;
  // Before Copy Link: Compass Shield, the ad blocker's, and its width when
  // the layout last made room for it.
  raw_ptr<CompassShieldButton> shield_ = nullptr;
  bool show_shield_ = false;
  int shield_width_ = 0;
  // prefs::kShowReaderButton: off, Reader is a tile in site info instead.
  bool reader_button_enabled_ = true;
  // Follows the profile's pinned extensions (ShowsPinnedExtensionsRow()).
  class PinnedExtensionsObserver;
  std::unique_ptr<PinnedExtensionsObserver> pinned_extensions_observer_;
  // Before Reader: page translation.
  raw_ptr<views::LabelButton> translate_ = nullptr;
  bool show_translate_ = false;
  std::unique_ptr<TranslatePillMenu> translate_menu_;
  std::unique_ptr<TranslateContextMenu> translate_context_menu_;
  // Address actions pinned to the address (prefs::kAddressActions), each
  // button's right-click menu (Unpin from Address Bar), and Pin Tab,
  // Screenshot and Share's buttons, before Translate.
  struct ExtraAction {
    AddressAction action;
    raw_ptr<views::ImageButton> button = nullptr;
    bool show = false;
  };
  std::vector<ExtraAction> extra_actions_;
  // The toolbar's address field's slot (CreateAddressButtonsSlot()), while
  // the address buttons are in it.
  raw_ptr<views::View> address_buttons_slot_ = nullptr;
  // Follows the window's space, so Pin Tab's button shows Pin or Unpin
  // however the tab moves in or out of Pinned (a drag, the command bar).
  class PinStateObserver;
  std::unique_ptr<PinStateObserver> pin_state_observer_;
  bool window_closing_ = false;
  // Downloads' right-click menu in the row under the pill, and upstream's,
  // put back in the toolbar.
  std::unique_ptr<DownloadsRowMenu> downloads_row_menu_;
  raw_ptr<views::ContextMenuController> downloads_upstream_menu_ = nullptr;
  std::vector<std::unique_ptr<AddressActionMenu>> address_action_menus_;
  std::unique_ptr<SharePopup> share_popup_;
  // Whether the Reader button shows, and whether the tab is in Reader.
  bool show_reader_ = false;
  bool reader_showing_ = false;
  // Whether the active tab has page info to show, and whether the site
  // info button shows: also without page info while it holds the
  // extensions and downloads.
  bool has_page_info_ = false;
  bool show_site_info_ = false;
  // Hold the toolbar's views while they are here. The layout shows and hides
  // the slots, so upstream keeps control of the views' own visibility.
  raw_ptr<views::View> extensions_slot_ = nullptr;
  raw_ptr<views::View> pinned_actions_slot_ = nullptr;
  raw_ptr<views::View> app_menu_slot_ = nullptr;
  // Where the app menu's slot goes, over the sidebar's page: outside the
  // header (SetAppMenuBounds()).
  gfx::Rect app_menu_bounds_;
  // The same in the page, and what follows the page as it moves.
  gfx::Rect app_menu_bounds_in_page_;
  std::unique_ptr<CollapseButtonWatcher> sidebar_page_watcher_;
  void PlaceAppMenu();
  class AppMenuFocusWatcher;
  std::unique_ptr<AppMenuFocusWatcher> app_menu_focus_watcher_;
  base::CallbackListSubscription app_menu_pressed_subscription_;
  void NotifyAppMenuState();
  bool app_menu_focused_ = false;
  bool app_menu_open_ = false;
  base::RepeatingCallbackList<void(bool, bool)> app_menu_state_callbacks_;

  // ContinueFrom(): the height it grows from, while |continue_animation_|
  // runs.
  int continue_from_height_ = 0;
  gfx::SlideAnimation continue_animation_{this};

  raw_ptr<ToolbarView> toolbar_ = nullptr;
  std::vector<MovedView> moved_views_;
  // The pinned actions' divider, squeezed to nothing while they're here (no
  // separator before the app menu), and its size and margins in the toolbar.
  raw_ptr<views::View> pinned_divider_ = nullptr;
  gfx::Size pinned_divider_size_;
  gfx::Insets pinned_divider_margins_;
  std::vector<std::unique_ptr<WatchedButton>> watched_buttons_;
  std::unique_ptr<ExpandOnHoverLock> expand_lock_;
  base::CallbackListSubscription mode_subscription_;
  PrefChangeRegistrar pref_change_registrar_;
  // prefs::kToolbarActionsInSiteInfo.
  bool toolbar_actions_in_site_info_ = false;
  // prefs::kShowToolbar: the toolbar keeps its controls, and the header only
  // its top row (no back, forward, reload or pill).
  bool show_toolbar_ = false;
  // Whether UpdateToolbarStyle() last gave the toolbar Compass's look, and
  // what it changed: the dividers after the extensions and after the pinned
  // actions, as they were.
  bool toolbar_styled_ = false;
  // Paints the toolbar in the space's look while styled (ToolbarLook).
  raw_ptr<views::View> toolbar_look_ = nullptr;
  // Expands the collapsed sidebar, in the styled toolbar
  // (UpdateToolbarExpandButton()).
  raw_ptr<views::LabelButton> toolbar_expand_ = nullptr;
  base::CallbackListSubscription collapse_subscription_;
  base::CallbackListSubscription collapse_action_subscription_;
  // The collapse action changed: Compass's text goes over upstream's, and
  // the toolbar's button follows.
  void OnCollapseActionChanged();
  // Names the collapse action for the sidebar ("Collapse sidebar (Ctrl+S)")
  // with the shortcut in force, Compass's or the user's: upstream's says
  // "tabs" and its own Ctrl+Shift+L.
  void UpdateCollapseAction();
  bool updating_collapse_action_ = false;
  base::ScopedObservation<ShortcutSettings, ShortcutSettings::Observer>
      shortcuts_observation_{this};
  // The collapse button's center from the window's leading edge, laid out
  // open with the toolbar (RecordToggleCenter()).
  std::optional<int> toggle_center_x_;
  bool in_toolbar_layout_ = false;
  std::unique_ptr<CollapseButtonWatcher> collapse_button_watcher_;
  class CollapseIconFitter;
  std::unique_ptr<CollapseIconFitter> collapse_icon_fitter_;
  // Upstream's actions, for the expand button's.
  raw_ptr<actions::ActionItem> actions_root_ = nullptr;
  std::array<gfx::Size, 2> toolbar_divider_sizes_;
  std::array<gfx::Insets, 2> toolbar_divider_margins_;
  // Downloads in progress, watched while the toolbar actions are in site
  // info; the ring is site info's background.
  std::unique_ptr<DownloadProgress> download_progress_;
  // Opens the downloads bubble on hover (downloads-bubble.md, "On hover").
  std::unique_ptr<downloads_bubble::DownloadsHoverOpener> downloads_hover_;
  raw_ptr<ProgressRing> progress_ring_ = nullptr;
  // Site info's popup without page info (ShowSiteActionsBubble()), while
  // open.
  std::unique_ptr<SiteActionsBubble> site_actions_bubble_;
  ui::ScopedUnownedUserData<SidebarHeader> scoped_data_holder_;
  base::WeakPtrFactory<SidebarHeader> weak_factory_{this};
};

// For LocationBarView::Init() (see patches/): a slot at the address field's
// trailing end that holds the sidebar header's address buttons (Copy Link,
// Reader, Compass Shield, Translate and the other pinned site actions) while
// Compass's toolbar shows; empty and hidden otherwise.
std::unique_ptr<views::View> CreateAddressButtonsSlot();
// The slot CreateAddressButtonsSlot() made among |location_bar|'s children,
// or null.
views::View* FindAddressButtonsSlot(views::View* location_bar);

// The compact toolbar (prefs::kCompactToolbar), in Compass's toolbar: for
// ToolbarButton::GetTargetInsets() (see patches/), how much less each inset
// of |button| is (none elsewhere); for LocationBarView's sizes, the address
// field's height (nullopt elsewhere); for ToolbarView::LayoutCommon(), the
// toolbar's margins, from upstream's |margin|.
gfx::Insets GetCompactToolbarButtonInsetReduction(const views::View* button);
// The size of the pinned extensions' buttons in |toolbar|, |size| unless it's
// compact: as tall as its others, or their container is taller than those and
// has them at its top (GitHub #108).
int GetToolbarActionSize(const views::View* toolbar, int size);
std::optional<int> GetCompactLocationBarHeight(
    const views::View* location_bar);
gfx::Insets GetToolbarInteriorMargin(const views::View* toolbar,
                                     const gfx::Insets& margin);

// Creates the region's top container: a SidebarHeader. Called from
// VerticalTabStripRegionView (see patches/).
std::unique_ptr<VerticalTabStripTopContainer> CreateSidebarHeader(
    tabs::VerticalTabStripStateController* state_controller,
    actions::ActionItem* root_action_item,
    BrowserWindowInterface* browser);

// For ToolbarButton::GetRoundedCornerRadius() (see patches/): the corner
// radius of a toolbar button the header holds (the nav buttons, the app
// menu, extensions and pinned actions), which hover as rounded rectangles,
// as the sidebar's rows do; nullopt for upstream's own.
std::optional<int> GetSidebarHeaderButtonCornerRadius(
    const views::View* button);
// For GetToolbarInkDropInsets() (see patches/): the height of the hover of
// a toolbar button the header holds, the pill's and the sidebar's rows', so
// they line up; nullopt for upstream's own.
// For LocationBarView::RefreshBackground() (see patches/): the address
// field's background in Compass's toolbar (SidebarHeader::StylesToolbar()), a
// rounded rectangle as the header's pill, or null for upstream's.
// The middle of |toolbar|'s height, in its widget: where the sidebar
// header's row and the caption buttons go while it shows ("Show the
// toolbar").
int GetToolbarCenterYInWidget(const views::View* toolbar);

// For OmniboxViewViews::OnMousePressed() (see patches/): in Compass's
// toolbar, a press on the address field opens the command bar over it, as
// Ctrl+L does (docs/design/command-bar.md, "Toolbar on top"). Returns
// whether it did; upstream's field takes the press otherwise.
bool OpenCommandBarForAddressField(const views::View* field);
// For LocationBarView::UpdateFocusBehavior() (see patches/): whether the
// address field opens the command bar instead of taking focus, so it never
// takes focus (and never opens upstream's suggestions over the bar).
bool AddressFieldOpensCommandBar(const views::View* field);

// The toolbar's color with "Toolbar color" set to Page, under icons and text
// of |foreground|: the page's theme color, or its background color if it has
// none or if only the background is readable under them. Sites with one dark
// theme color for both schemes (GitHub, Reddit) would otherwise get a gray
// that matches nothing in light mode (#62). Blended to be readable if neither
// is; nullopt without a color.
std::optional<SkColor> PickPageToolbarColor(
    std::optional<SkColor> theme_color,
    std::optional<SkColor> background_color,
    SkColor foreground);

// For LocationBarView::RefreshBackground() (see patches/): the address
// field's color in Compass's toolbar, the space's card color as in its
// bubbles (bubble_look.h); nullopt for upstream's.
std::optional<SkColor> GetToolbarLocationBarColor(
    const views::View* location_bar);

// For LocationBarView::Layout() (see patches/): where |field|, the address,
// goes in |location_bar|, given |bounds|, the room between its buttons, and
// aligns it. In Compass's toolbar with prefs::kToolbarCenterAddress, an
// address |text_width| wide that fits is in the middle of |location_bar|;
// |bounds| otherwise.
gfx::Rect PlaceToolbarAddress(const views::View* location_bar,
                              views::Textfield* field,
                              int text_width,
                              const gfx::Rect& bounds);

std::unique_ptr<views::Background> GetToolbarLocationBarBackground(
    const views::View* location_bar,
    SkColor background_color,
    SkColor border_color);

std::optional<int> GetSidebarHeaderButtonHighlightSize(
    const views::View* button);

// How far the header reaches past the region's padding on its trailing
// side, to end where the sidebar's tabs do: its menu and the row under it
// line up with them. Called from VerticalTabStripRegionView (see patches/).
int GetSidebarHeaderTrailingOutset();
// The same on its leading side: the pill starts where the sidebar's rows do.
int GetSidebarHeaderLeadingOutset();

// Hooks for BrowserView (see patches/): whether the toolbar is hidden because
// the sidebar holds its controls; the toolbar has been initialized; the
// toolbar is about to be destroyed.
bool ShouldHideToolbar(BrowserWindowInterface* browser);
void AttachToolbar(BrowserWindowInterface* browser, ToolbarView* toolbar);
void DetachToolbar(BrowserWindowInterface* browser);

// Hooks for bubbles (see patches/). |anchor| as upstream picked it, or the
// header's bubble anchor if |anchor| is in a toolbar the header has hidden
// (a location bar icon, say) or is that window's top container (upstream's
// fallback when the location bar isn't drawn). The arrow goes with it: one
// on the pill's left, since the pill is at the window's left.
views::BubbleAnchor GetToolbarBubbleAnchor(const views::BubbleAnchor& anchor);
views::BubbleBorder::Arrow GetToolbarBubbleArrow(
    const views::BubbleAnchor& anchor,
    views::BubbleBorder::Arrow arrow);
// For ChromeViewsDelegate::OnBeforeWidgetInit(), so it covers every bubble,
// however it picked its anchor: a bubble still anchored in a toolbar the
// header has hidden (or its top container) moves to the header's bubble
// anchor, and one anchored in the header opens toward the page, with its
// arrow on the leading side. No-op for other widgets.
void AdjustBubbleForSidebar(views::WidgetDelegate* delegate);
// For bubble_anchor_util::GetPageInfoAnchorConfiguration(): see
// SidebarHeader::GetPageInfoAnchorConfiguration().
std::optional<bubble_anchor_util::AnchorConfiguration>
GetPageInfoAnchorConfiguration(BrowserWindowInterface* browser);
// For LocationBarView::RefreshContentSettingViews(): see
// SidebarHeader::UpdateContentSettingsIcons().
void UpdateContentSettingsIcons(BrowserWindowInterface* browser);
// For ToolbarView::FocusToolbar() (IDC_FOCUS_TOOLBAR, macOS's "Move focus to
// the window toolbar"): focuses the header if it holds the toolbar's
// controls. False to let the toolbar take focus.
bool FocusToolbarControls(BrowserWindowInterface* browser);
// For ToolbarView::SetPaneFocusAndFocusAppMenu() (IDC_FOCUS_MENU_BAR: Alt+F,
// F10; not on macOS): focuses the header's app menu if it holds the
// toolbar's controls. False to let the toolbar take focus.
bool FocusAppMenu(BrowserWindowInterface* browser);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_SIDEBAR_SIDEBAR_HEADER_H_
