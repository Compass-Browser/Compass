// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/sidebar/sidebar_header.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/number_formatting.h"
#include "base/i18n/rtl.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/auto_reset.h"
#include "base/trace_event/trace_event.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/translate/chrome_translate_client.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_content_setting_bubble_model_delegate.h"
#include "chrome/browser/ui/browser_element_identifiers.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/tab_change_type.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/toolbar/toolbar_actions_model.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/frame/app_menu_button.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_button.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "compass/browser/ui/views/corner_radius.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/views/view_observer.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "base/scoped_observation.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/adblock/compass_shield.h"
#include "compass/browser/ui/views/bubble_look.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/location_bar/location_icon_view.h"
#include "chrome/browser/ui/views/profiles/avatar_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_divider.h"
#include "chrome/browser/ui/views/page_info/page_info_bubble_specification.h"
#include "chrome/browser/ui/views/page_info/page_info_bubble_view.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_combo_button.h"
#include "chrome/browser/ui/views/toolbar/back_forward_button.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions_container.h"
#include "compass/browser/ui/views/downloads_bubble/downloads_hover.h"
#include "chrome/browser/ui/views/toolbar/reload_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/browser/ui/views/animations/tab_strip_animations.h"
#include "chrome/browser/ui/animation/browser_animation_controller.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "ui/base/class_property.h"
#include "base/functional/callback_helpers.h"
#include "ui/actions/actions.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_icon_container_view.h"
#include "chrome/browser/ui/views/web_apps/frame_toolbar/web_app_content_settings_container.h"
#include "chrome/common/webui_url_constants.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/views/command_bar/command_bar.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/ui/views/frame/sidebar_side.h"
#include "compass/browser/ui/views/frame/window_frame.h"
#include "compass/browser/translate/translation_tab_state.h"
#include "compass/browser/ui/views/reader/reader_mode.h"
#include "compass/browser/ui/views/sidebar/compass_sidebar_view.h"
#include "compass/browser/ui/views/sidebar/toolbar_address.h"
#include "compass/browser/ui/views/site_actions/site_actions_view.h"
#include "compass/browser/ui/views/toolbar/icon_container_layout.h"
#include "compass/browser/ui/views/translate/translate_pill_menu.h"
#include "compass/browser/window_sync/empty_tab.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/common/compass_url.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/download/content/public/all_download_item_notifier.h"
#include "components/download/public/common/download_item.h"
#include "components/omnibox/browser/location_bar_model.h"
#include "components/prefs/pref_service.h"
#include "components/security_state/core/security_state.h"
#include "components/tabs/public/tab_interface.h"
#include "components/translate/core/browser/translate_manager.h"
#include "components/url_formatter/url_formatter.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/common/url_constants.h"
#include "third_party/skia/include/core/SkRect.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/window_open_disposition_utils.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/scoped_layer_animation_settings.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_palette.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/accessible_pane_view.h"
#include "ui/views/background.h"
#include "ui/views/painter.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/animating_layout_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "url/url_constants.h"

#if BUILDFLAG(IS_MAC)
#include "compass/browser/ui/cocoa/shortcuts_mac.h"
#elif BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
#include "compass/browser/shortcuts/shortcuts_table.h"
#endif

// patches/chrome-browser-ui-tabs-vertical_tab_strip_state.h.patch sets the
// collapsed width to this, without depending on //compass.
static_assert(tabs::kVerticalTabStripCollapsedWidth ==
              compass::kCollapsedSidebarWidth);

namespace compass {

namespace {

// The toolbar's extra leading inset (SetToolbarLeadingInset()).
DEFINE_UI_CLASS_PROPERTY_KEY(int, kToolbarLeadingInsetKey, 0)
// The toolbar's x in the browser view, as upstream's layout lays it out
// (SetToolbarLayoutX()); -1 before.
DEFINE_UI_CLASS_PROPERTY_KEY(int, kToolbarLayoutXKey, -1)

// How long the header takes to settle after a switch to another profile's
// space: the sidebar's slide (SLIDE_MS in the page).
constexpr base::TimeDelta kContinueDuration = base::Milliseconds(280);

// Space between the nav buttons, and between them and their neighbors.
constexpr int kButtonGap = 2;
// The top row's buttons (the sidebar's toggle, back, forward, reload) shrink
// to stay on one row in a narrow sidebar, down to this width; then reload
// goes (docs/design/command-bar.md, "Layout").
constexpr int kMinRowButtonWidth = 19;
// Narrower than this they are less tall as well, and their icons smaller.
constexpr int kFullIconRowButtonWidth = 30;
constexpr int kSmallRowButtonHeight = 28;
// Rounded rectangles, as the sidebar's rows (resources/sidebar/app.css):
// the pill, and the hover of the toolbar buttons the header holds
// (GetSidebarHeaderButtonCornerRadius()). The buttons inside the pill are
// smaller, with smaller corners.
constexpr int kHeaderCornerRadius = radius::kSm;
constexpr int kPillButtonCornerRadius = radius::kXs;
constexpr int kPillHeight = 32;
// The header's width under which the pill has no copy-link button
// (a sidebar of about 186 DIP).
constexpr int kMinWidthForCopyLink = 170;
// Space above and below the pill.
constexpr int kPillMargin = 6;
// Text without site info starts where the section labels do
// (.section-header's padding in resources/sidebar/app.css).
constexpr int kPillHorizontalPadding = 10;
// The site info button sits inside the pill, at its left.
constexpr int kSiteInfoSize = 24;
// Centers site info's icon where the rows' favicons are, 18 from their
// start (resources/sidebar/app.css: .tab's padding, 10, and a 16 icon), and
// starts the text where their titles do, 34 (the 8 gap after it).
constexpr int kSiteInfoInset = 6;
// Between site info and the text: 34 in all.
constexpr int kSiteInfoTextGap = 4;
constexpr int kSiteInfoIconSize = 16;
// Between the translate icon and the download's progress beside it.
constexpr int kTranslateLabelSpacing = 4;

// Arc's URL pill: a faint wash over the sidebar's tint, so the space's
// color shows through it, darker in light mode and lighter in dark
// (measured 2026-11-02: about 4.5% black over the tint, #75aec4 to #70a6bc).
SkColor GetPillWash(const ui::ColorProvider* provider) {
  return color_utils::IsDark(provider->GetColor(ui::kColorFrameActive))
             ? SkColorSetA(SK_ColorWHITE, 0x14)
             : SkColorSetA(SK_ColorBLACK, 0x0c);
}

class PillBackground : public views::Background {
 public:
  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const ui::ColorProvider* provider = view->GetColorProvider();
    if (!provider) {
      return;
    }
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(GetPillWash(provider));
    canvas->DrawRoundRect(gfx::RectF(view->GetLocalBounds()),
                          kHeaderCornerRadius, flags);
  }
};

void ExecuteNavCommand(BrowserWindowInterface* browser,
                       int command,
                       const ui::Event& event) {
  chrome::ExecuteCommandWithDisposition(
      browser, command, ui::DispositionFromEventFlags(event.flags()));
}

bool IsNewTabPage(const GURL& url) {
  // Shown as compass:// while a typed compass:// URL loads.
  const GURL chrome_url = ToChromeURL(url);
  return url.is_empty() || url == GURL(url::kAboutBlankURL) ||
         IsEmptyTabURL(chrome_url);
}

// |parent|'s child with |id| as its element identifier, or null.
views::View* FindChildWithElementId(views::View* parent,
                                    ui::ElementIdentifier id) {
  for (views::View* child : parent->children()) {
    if (child->GetProperty(views::kElementIdentifierKey) == id) {
      return child;
    }
  }
  return nullptr;
}

// The buttons inside the pill hover as rounded rectangles, as the rest of
// the header, not upstream's circles.
void InstallPillButtonHighlight(views::View* button) {
  views::HighlightPathGenerator::Install(
      button, std::make_unique<views::RoundRectHighlightPathGenerator>(
                  gfx::Insets(), kPillButtonCornerRadius));
}

// Paints Compass's toolbar ("Show the toolbar") in the space's look, as its
// bubbles (bubble_look.h): the look's background with the card's top
// corners, and a hairline under it, between the toolbar and the page. The
// toolbar's first child, ignored by its layout, the size of the toolbar;
// upstream's background is off meanwhile. A space switch reseeds the
// window's theme, which repaints it.
// With "Toolbar color" set to Page (prefs::kToolbarColor), the toolbar's
// color: the active page's theme color, else its background, made to keep
// the toolbar's icons and text readable (they follow the space's theme);
// nullopt for the space's look.
std::optional<SkColor> GetPageToolbarColor(BrowserWindowInterface* browser,
                                           const ui::ColorProvider* provider) {
  if (browser->GetProfile()->GetPrefs()->GetInteger(prefs::kToolbarColor) !=
      1) {
    return std::nullopt;
  }
  content::WebContents* contents =
      browser->GetTabStripModel()->GetActiveWebContents();
  if (!contents) {
    return std::nullopt;
  }
  return PickPageToolbarColor(contents->GetThemeColor(),
                              contents->GetBackgroundColor(),
                              provider->GetColor(kColorToolbarButtonIcon));
}

class ToolbarLook : public views::View,
                    public views::ViewObserver,
                    public TabStripModelObserver,
                    public content::WebContentsObserver {
  METADATA_HEADER(ToolbarLook, views::View)

 public:
  ToolbarLook(BrowserWindowInterface* browser, views::View* toolbar)
      : browser_(browser) {
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    SetCanProcessEventsWithinSubtree(false);
    observation_.Observe(toolbar);
    SetBoundsRect(toolbar->GetLocalBounds());
    // The page's color, with "Toolbar color" set to Page: the active tab's.
    browser_->GetTabStripModel()->AddObserver(this);
    content::WebContentsObserver::Observe(
        browser_->GetTabStripModel()->GetActiveWebContents());
  }
  ~ToolbarLook() override {
    browser_->GetTabStripModel()->RemoveObserver(this);
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    if (selection.active_tab_changed()) {
      content::WebContentsObserver::Observe(selection.new_contents);
      SchedulePaint();
    }
  }

  // content::WebContentsObserver:
  void DidChangeThemeColor() override { SchedulePaint(); }
  void OnBackgroundColorChanged() override { SchedulePaint(); }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    const ui::ColorProvider* provider = GetColorProvider();
    if (!provider) {
      return;
    }
    const BubbleLook look =
        ComputeBubbleLook(provider, GetBubbleTint(browser_));
    const SkColor background =
        GetPageToolbarColor(browser_, provider).value_or(look.background);
    const gfx::RectF bounds(GetLocalBounds());
    const SkScalar r = GetContentCornerRadius(this);
    const SkVector radii[4] = {{r, r}, {r, r}, {0, 0}, {0, 0}};
    SkRRect rrect;
    rrect.setRectRadii(gfx::RectFToSkRect(bounds), radii);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(background);
    canvas->sk_canvas()->drawRRect(rrect, flags);
    flags.setAntiAlias(false);
    flags.setColor(look.hairline);
    canvas->FillRect(gfx::Rect(0, height() - 1, width(), 1), look.hairline);
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    SchedulePaint();
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    SetBoundsRect(observed_view->GetLocalBounds());
    // The card moves as the sidebar collapses or expands: the expand
    // button shows once it's over the collapse button's place.
    if (SidebarHeader* header = SidebarHeader::From(browser_)) {
      header->UpdateToolbarExpandButton();
    }
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    observation_.Reset();
  }

 private:
  raw_ptr<BrowserWindowInterface> browser_;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{
      this};
};

BEGIN_METADATA(ToolbarLook)
END_METADATA

// The address buttons' place in the toolbar's address field: a row, as the
// pill has them, each as wide as the header says.
class AddressButtonsSlot : public views::View {
  METADATA_HEADER(AddressButtonsSlot, views::View)

 public:
  using WidthCallback = base::RepeatingCallback<int(const views::View*)>;

  AddressButtonsSlot() { SetVisible(false); }
  AddressButtonsSlot(const AddressButtonsSlot&) = delete;
  AddressButtonsSlot& operator=(const AddressButtonsSlot&) = delete;
  ~AddressButtonsSlot() override = default;

  void SetWidthCallback(WidthCallback width) {
    width_ = std::move(width);
    Refresh();
  }

  // Shown while one of its buttons is; the location bar lays out again.
  void Refresh() {
    bool any = false;
    for (const views::View* child : children()) {
      any |= child->GetVisible();
    }
    SetVisible(any);
    PreferredSizeChanged();
    InvalidateLayout();
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    int width = 0;
    for (const views::View* child : children()) {
      if (child->GetVisible()) {
        width += (width > 0 ? kButtonGap : 0) + WidthOf(child);
      }
    }
    return gfx::Size(width, kSiteInfoSize);
  }

  void Layout(PassKey) override {
    int x = 0;
    const int y = (height() - kSiteInfoSize) / 2;
    for (views::View* child : children()) {
      if (!child->GetVisible()) {
        continue;
      }
      const int width = WidthOf(child);
      child->SetBounds(x, y, width, kSiteInfoSize);
      x += width + kButtonGap;
    }
  }

 private:
  int WidthOf(const views::View* child) const {
    return width_ ? width_.Run(child) : kSiteInfoSize;
  }

  WidthCallback width_;
};

BEGIN_METADATA(AddressButtonsSlot)
END_METADATA

CompassSidebarView* FindSidebarPage(views::View* view) {
  if (auto* page = views::AsViewClass<CompassSidebarView>(view)) {
    return page;
  }
  for (views::View* child : view->children()) {
    if (CompassSidebarView* page = FindSidebarPage(child)) {
      return page;
    }
  }
  return nullptr;
}

std::unique_ptr<views::View> CreateSlot() {
  auto slot = std::make_unique<views::View>();
  slot->SetLayoutManager(std::make_unique<views::FillLayout>());
  return slot;
}

// The size of |slot|'s view, empty while upstream hides it (FillLayout
// would still count it).
gfx::Size GetSlotSize(const views::View* slot) {
  if (slot->children().empty() || !slot->children().front()->GetVisible()) {
    return gfx::Size();
  }
  return slot->GetPreferredSize();
}

// The size of |slot|'s icon container in a row |width| wide: with
// kWrapsIconsKey, its wrapped size, which its target layout gives for that
// width (IconContainerLayout). Its own preferred size is the last one it
// laid out at, and it lays out at the slot's size: without this, it would
// never learn that it doesn't fit.
gfx::Size GetRowSlotSize(const views::View* slot, int width) {
  const gfx::Size size = GetSlotSize(slot);
  if (size.IsEmpty()) {
    return size;
  }
  const auto* container =
      views::AsViewClass<ToolbarIconContainerView>(slot->children().front());
  if (!container || !container->GetProperty(kWrapsIconsKey)) {
    return size;
  }
  return container->GetAnimatingLayoutManager()
      ->target_layout_manager()
      ->GetPreferredSize(container, views::SizeBounds(width, {}));
}

void CollectButtons(views::View* view, std::vector<views::Button*>& buttons) {
  if (auto* button = views::Button::AsButton(view)) {
    buttons.push_back(button);
  }
  for (views::View* child : view->children()) {
    CollectButtons(child, buttons);
  }
}

// The header of the window |anchor| is in, if it holds that window's toolbar
// controls and |anchor| is in the hidden toolbar or is the top container.
SidebarHeader* GetHeaderForToolbarAnchor(const views::BubbleAnchor& anchor) {
  const views::View* view = anchor.GetIfView();
  if (!view || !view->GetWidget()) {
    return nullptr;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForNativeWindow(
      view->GetWidget()->GetNativeWindow());
  if (!browser_view) {
    return nullptr;
  }
  SidebarHeader* header = SidebarHeader::From(browser_view->browser());
  if (!header || !header->HoldsToolbarControls()) {
    return nullptr;
  }
  const bool in_toolbar =
      browser_view->toolbar() && browser_view->toolbar()->Contains(view);
  if (!in_toolbar && view != browser_view->top_container()) {
    return nullptr;
  }
  return header->GetBubbleAnchorView() ? header : nullptr;
}

// The header of the window |view| is in, if it holds the toolbar controls
// and contains |view|.
SidebarHeader* GetHeaderContaining(const views::View* view) {
  if (!view || !view->GetWidget()) {
    return nullptr;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForNativeWindow(
      view->GetWidget()->GetNativeWindow());
  SidebarHeader* header =
      browser_view ? SidebarHeader::From(browser_view->browser()) : nullptr;
  return header && header->HoldsToolbarControls() && header->Contains(view)
             ? header
             : nullptr;
}

// |arrow| with the bubble opening toward the window's trailing side, where
// the page is: the arrow on the leading side.
views::BubbleBorder::Arrow GetLeadingArrow(views::BubbleBorder::Arrow arrow) {
  using views::BubbleBorder;
  if (!BubbleBorder::has_arrow(arrow) || BubbleBorder::is_arrow_on_left(arrow)) {
    return arrow;
  }
  switch (arrow) {
    case BubbleBorder::TOP_CENTER:
      return BubbleBorder::TOP_LEFT;
    case BubbleBorder::BOTTOM_CENTER:
      return BubbleBorder::BOTTOM_LEFT;
    default:
      return BubbleBorder::horizontal_mirror(arrow);
  }
}

// The child layout of |view| in |layout|, or null.
const views::ChildLayout* FindChildLayout(const views::ProposedLayout& layout,
                                          const views::View* view) {
  auto it = std::ranges::find(layout.child_layouts, view,
                              &views::ChildLayout::child_view);
  return it == layout.child_layouts.end() ? nullptr : &*it;
}

// The header of the window `web_contents` is a tab of, if any.
SidebarHeader* HeaderForContents(content::WebContents* web_contents) {
  tabs::TabInterface* tab =
      tabs::TabInterface::MaybeGetFromContents(web_contents);
  BrowserWindowInterface* browser =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  return browser ? SidebarHeader::From(browser) : nullptr;
}

// Once for the browser: TranslationTabState is in //compass/browser, below
// the UI.
void RegisterTranslationCallbacks() {
  static bool registered = false;
  if (registered) {
    return;
  }
  registered = true;
  translate::TranslationTabState::SetChangedCallback(
      base::BindRepeating([](content::WebContents* web_contents) {
        tabs::TabInterface* tab =
            tabs::TabInterface::MaybeGetFromContents(web_contents);
        SidebarHeader* header = HeaderForContents(web_contents);
        if (header && tab && tab->IsActivated()) {
          header->UpdateTranslateButton();
        }
      }));
  translate::TranslationTabState::SetCanShowCallback(
      base::BindRepeating([](content::WebContents* web_contents) {
        SidebarHeader* header = HeaderForContents(web_contents);
        return header && header->HasPill();
      }));
}

}  // namespace

// The icon of a button of the top row |width| wide.
int GetRowIconSize(int width) {
  return width >= kFullIconRowButtonWidth ? 20 : width >= 24 ? 18 : 16;
}

// Back, forward or reload, whose icon and padding fit the size the header
// gives them. |Button| is a ToolbarButton.
template <typename Button>
class RowButton : public Button {
 public:
  using Button::Button;

  // Button:
  int GetIconSize() const override {
    return icon_size_.value_or(Button::GetIconSize());
  }
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override {
    const gfx::Size size = this->size();
    if (size != previous_bounds.size() && !size.IsEmpty()) {
      const bool full = size.width() >= kFullIconRowButtonWidth;
      const std::optional<int> icon_size =
          full ? std::nullopt : std::optional(GetRowIconSize(size.width()));
      if (icon_size != icon_size_) {
        icon_size_ = icon_size;
        this->UpdateIcon();
      }
      // Centered; upstream's own padding at the full size.
      std::optional<gfx::Insets> insets;
      const int full_size =
          GetLayoutConstant(LayoutConstant::kToolbarButtonHeight);
      if (size != gfx::Size(full_size, full_size)) {
        const int icon = GetIconSize();
        const int x = std::max(0, size.width() - icon);
        const int y = std::max(0, size.height() - icon);
        insets = gfx::Insets::TLBR(y / 2, x / 2, y - y / 2, x - x / 2);
      }
      this->SetLayoutInsets(insets);
    }
    Button::OnBoundsChanged(previous_bounds);
  }

 private:
  // None at the full size: upstream's.
  std::optional<int> icon_size_;
};

// The same for the sidebar's toggle, upstream's button, which puts its icon
// back at the full size whenever it updates it.
class SidebarHeader::CollapseIconFitter : public views::ViewObserver {
 public:
  explicit CollapseIconFitter(views::LabelButton* button) : button_(button) {
    // The icon is centered, and the button's size its own.
    button_->SetBorder(nullptr);
    button_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    observation_.Observe(button);
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override { Fit(); }
  void OnViewPreferredSizeChanged(views::View* observed_view) override {
    Fit();
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    observation_.Reset();
    button_ = nullptr;
  }

 private:
  void Fit() {
    if (fitting_ || button_->size().IsEmpty()) {
      return;
    }
    base::AutoReset<bool> fitting(&fitting_, true);
    const int size = GetRowIconSize(button_->width());
    for (views::Button::ButtonState state :
         {views::Button::STATE_NORMAL, views::Button::STATE_HOVERED,
          views::Button::STATE_PRESSED, views::Button::STATE_DISABLED}) {
      const std::optional<ui::ImageModel> image = button_->GetImageModel(state);
      if (!image || !image->IsVectorIcon()) {
        continue;
      }
      const ui::VectorIconModel icon = image->GetVectorIcon();
      if (icon.icon_size() != size) {
        button_->SetImageModel(
            state, ui::ImageModel::FromVectorIcon(*icon.vector_icon(),
                                                  icon.color(), size));
      }
    }
  }

  raw_ptr<views::LabelButton> button_;
  bool fitting_ = false;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{
      this};
};

// Tells the header where its collapse button is laid out, for the
// toolbar's expand button (SidebarHeader::RecordToggleCenter()).
class CollapseButtonWatcher : public views::ViewObserver {
 public:
  CollapseButtonWatcher(views::View* button,
                        base::RepeatingClosure on_bounds_changed)
      : on_bounds_changed_(std::move(on_bounds_changed)) {
    observation_.Observe(button);
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    on_bounds_changed_.Run();
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    observation_.Reset();
  }

 private:
  base::RepeatingClosure on_bounds_changed_;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{
      this};
};

// Tells the header when upstream's app menu button gains or loses focus.
class SidebarHeader::AppMenuFocusWatcher : public views::ViewObserver {
 public:
  AppMenuFocusWatcher(views::View* button, base::RepeatingClosure changed)
      : changed_(std::move(changed)) {
    observation_.Observe(button);
  }

  // views::ViewObserver:
  void OnViewFocused(views::View* observed_view) override { changed_.Run(); }
  void OnViewBlurred(views::View* observed_view) override { changed_.Run(); }
  void OnViewIsDeleting(views::View* observed_view) override {
    observation_.Reset();
  }

 private:
  base::RepeatingClosure changed_;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{
      this};
};

// The downloads in progress in the window's profile, for the ring around
// site info while the downloads button isn't drawn.
class SidebarHeader::DownloadProgress
    : public download::AllDownloadItemNotifier::Observer {
 public:
  DownloadProgress(content::DownloadManager* manager,
                   base::RepeatingClosure changed)
      : notifier_(manager, this), changed_(std::move(changed)) {}
  DownloadProgress(const DownloadProgress&) = delete;
  DownloadProgress& operator=(const DownloadProgress&) = delete;
  ~DownloadProgress() override = default;

  // 0 to 1 over every download in progress, -1 while any one's size isn't
  // known, none without any.
  std::optional<double> Get() const {
    content::DownloadManager* manager = notifier_.GetManager();
    if (!manager) {
      return std::nullopt;
    }
    content::DownloadManager::DownloadVector items;
    manager->GetAllDownloads(&items);
    int64_t received = 0;
    int64_t total = 0;
    bool any = false;
    bool unknown = false;
    for (download::DownloadItem* item : items) {
      if (item->GetState() != download::DownloadItem::IN_PROGRESS ||
          item->IsPaused() || item->IsDangerous()) {
        continue;
      }
      any = true;
      if (item->GetTotalBytes() <= 0) {
        unknown = true;
      }
      received += item->GetReceivedBytes();
      total += item->GetTotalBytes();
    }
    if (!any) {
      return std::nullopt;
    }
    if (unknown || total <= 0) {
      return -1;
    }
    return std::clamp(static_cast<double>(received) / total, 0.0, 1.0);
  }

  // download::AllDownloadItemNotifier::Observer:
  void OnDownloadCreated(content::DownloadManager* manager,
                         download::DownloadItem* item) override {
    changed_.Run();
  }
  void OnDownloadUpdated(content::DownloadManager* manager,
                         download::DownloadItem* item) override {
    changed_.Run();
  }
  void OnDownloadRemoved(content::DownloadManager* manager,
                         download::DownloadItem* item) override {
    changed_.Run();
  }
  void OnManagerGoingDown(content::DownloadManager* manager) override {
    changed_.Run();
  }

 private:
  download::AllDownloadItemNotifier notifier_;
  base::RepeatingClosure changed_;
};

// Site info's background while downloads are in progress: a ring around the
// icon, filled as far as they've come (a quarter of it while their size
// isn't known), as the downloads button's own.
class SidebarHeader::ProgressRing : public views::Background {
 public:
  void SetProgress(std::optional<double> progress) { progress_ = progress; }
  std::optional<double> progress() const { return progress_; }

  // views::Background:
  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const ui::ColorProvider* provider = view->GetColorProvider();
    if (!progress_ || !provider) {
      return;
    }
    gfx::RectF bounds(view->GetLocalBounds());
    bounds.Inset(kRingStroke / 2.f);
    const float radius = std::min(bounds.width(), bounds.height()) / 2.f;
    const gfx::PointF center = bounds.CenterPoint();
    const SkRect oval = SkRect::MakeLTRB(center.x() - radius,
                                         center.y() - radius,
                                         center.x() + radius,
                                         center.y() + radius);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(kRingStroke);
    flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
    flags.setColor(
        SkColorSetA(provider->GetColor(kColorOmniboxText), 0x33));
    canvas->sk_canvas()->drawOval(oval, flags);
    const double fraction = *progress_ < 0 ? 0.25 : *progress_;
    if (fraction <= 0) {
      return;
    }
    flags.setColor(provider->GetColor(ui::kColorSysPrimary));
    canvas->sk_canvas()->drawArc(oval, -90, 360 * fraction, flags);
  }

 private:
  static constexpr float kRingStroke = 2.f;
  std::optional<double> progress_;
};

// The translate button's right-click: its menu.
class TranslateContextMenu : public views::ContextMenuController {
 public:
  explicit TranslateContextMenu(base::RepeatingClosure show)
      : show_(std::move(show)) {}

 private:
  void ShowContextMenuForViewImpl(views::View* source,
                                  const gfx::Point& point,
                                  ui::mojom::MenuSourceType source_type) override {
    show_.Run();
  }

  base::RepeatingClosure show_;
};

// Watches the window's space for entries moving in or out of Pinned (and
// the space the window shows), and has the header update Pin Tab's button,
// after the change is done.
class SidebarHeader::PinStateObserver : public WindowFeatures::Observer,
                                        public SpaceModel::Observer {
 public:
  PinStateObserver(WindowFeatures* features, SidebarHeader* header)
      : features_(features), header_(header) {
    features_observation_.Observe(features_);
    ObserveSpace();
  }
  PinStateObserver(const PinStateObserver&) = delete;
  PinStateObserver& operator=(const PinStateObserver&) = delete;
  ~PinStateObserver() override = default;

  // WindowFeatures::Observer:
  void OnSpaceSwitched() override {
    ObserveSpace();
    Update();
  }
  void OnSwappedAway() override { space_observation_.Reset(); }

  // SpaceModel::Observer:
  void OnNodeAdded(const SidebarNode& node) override { Update(); }
  void OnNodeMoved(const SidebarNode& node,
                   const SidebarNode& old_parent,
                   size_t old_index) override {
    Update();
  }
  void OnNodeWillBeRemoved(const SidebarNode& node) override { Update(); }
  void OnSpaceChanged(const SpaceModel& space) override { Update(); }

 private:
  void ObserveSpace() {
    space_observation_.Reset();
    if (!features_->swapped_away() && !features_->is_parking_window() &&
        features_->has_tab_strip_bridge()) {
      space_observation_.Observe(&features_->space_model());
    }
  }
  // Posted: a removal isn't done yet, and a move may be one of several.
  void Update() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SidebarHeader::UpdateExtraActionButtons,
                                  header_->weak_factory_.GetWeakPtr()));
  }

  const raw_ptr<WindowFeatures> features_;
  const raw_ptr<SidebarHeader> header_;
  base::ScopedObservation<WindowFeatures, WindowFeatures::Observer>
      features_observation_{this};
  base::ScopedObservation<SpaceModel, SpaceModel::Observer>
      space_observation_{this};
};

DEFINE_USER_DATA(SidebarHeader);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SidebarHeader, kSiteInfoButtonElementId);

class SidebarHeader::PinnedExtensionsObserver
    : public ToolbarActionsModel::Observer {
 public:
  PinnedExtensionsObserver(ToolbarActionsModel* model, SidebarHeader* header)
      : header_(header) {
    observation_.Observe(model);
  }

  // ToolbarActionsModel::Observer:
  void OnToolbarActionAdded(const ToolbarActionsModel::ActionId&) override {}
  void OnToolbarActionRemoved(const ToolbarActionsModel::ActionId&) override {
    header_->OnPinnedExtensionsChanged();
  }
  void OnToolbarActionUpdated(const ToolbarActionsModel::ActionId&) override {}
  void OnToolbarModelInitialized() override {
    header_->OnPinnedExtensionsChanged();
  }
  void OnToolbarPinnedActionsChanged() override {
    header_->OnPinnedExtensionsChanged();
  }
  void OnToolbarActionsModelShutdown() override { observation_.Reset(); }

 private:
  const raw_ptr<SidebarHeader> header_;
  base::ScopedObservation<ToolbarActionsModel, ToolbarActionsModel::Observer>
      observation_{this};
};

SidebarHeader::SidebarHeader(
    tabs::VerticalTabStripStateController* state_controller,
    actions::ActionItem* root_action_item,
    BrowserWindowInterface* browser)
    : VerticalTabStripTopContainer(state_controller, root_action_item, browser),
      state_controller_(state_controller),
      browser_(browser),
      collapse_button_(GetCollapseButton()),
      combo_button_(GetComboButton()),
      actions_root_(root_action_item),
      scoped_data_holder_(browser->GetUnownedUserDataHost(), *this) {
  // In reading order, after upstream's buttons.
  back_ = AddChildView<BackForwardButton>(std::make_unique<RowButton<BackForwardButton>>(
      BackForwardButton::Direction::kBack,
      base::BindRepeating(&ExecuteNavCommand, browser_, IDC_BACK), browser_));
  forward_ = AddChildView<BackForwardButton>(std::make_unique<RowButton<BackForwardButton>>(
      BackForwardButton::Direction::kForward,
      base::BindRepeating(&ExecuteNavCommand, browser_, IDC_FORWARD),
      browser_));
  // Upstream's reload button (stop while loading, its menu and modifiers)
  // after forward. No window metrics manager: the toolbar's reload button
  // reports those.
  reload_ = AddChildView<ReloadButton>(std::make_unique<RowButton<ReloadButton>>(
      browser_->GetProfile(), chrome::BrowserCommandController::From(browser_),
      /*window_metrics_manager=*/nullptr));

  auto pill = std::make_unique<views::LabelButton>(base::BindRepeating(
      &SidebarHeader::OnPillPressed, base::Unretained(this)));
  pill->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  pill->SetBackground(std::make_unique<PillBackground>());
  pill->SetEnabledTextColors(kColorOmniboxText);
  pill->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_COMPASS_SIDEBAR_HEADER_PILL_TOOLTIP));
  views::HighlightPathGenerator::Install(
      pill.get(), std::make_unique<views::RoundRectHighlightPathGenerator>(
                      gfx::Insets(), kHeaderCornerRadius));
  pill_ = AddChildView(std::move(pill));

  // After the pill, so it gets events over it.
  auto site_info = views::CreateVectorImageButton(base::BindRepeating(
      &SidebarHeader::OnSiteInfoPressed, base::Unretained(this)));
  site_info->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_COMPASS_SIDEBAR_HEADER_SITE_INFO));
  site_info->SetProperty(views::kElementIdentifierKey,
                         kSiteInfoButtonElementId);
  site_info_ = AddChildView(std::move(site_info));
  InstallPillButtonHighlight(site_info_);
  auto ring = std::make_unique<ProgressRing>();
  progress_ring_ = ring.get();
  site_info_->SetBackground(std::move(ring));
  // Hidden until an icon shows: an empty container still lays out.
  content_settings_ =
      AddChildView(std::make_unique<WebAppContentSettingsContainer>(
          browser_, this, this));
  // Hidden until the active tab is an article.
  auto reader = views::CreateVectorImageButton(base::BindRepeating(
      &SidebarHeader::OnReaderPressed, base::Unretained(this)));
  reader->SetVisible(false);
  reader_ = AddChildView(std::move(reader));
  InstallPillButtonHighlight(reader_);
  // Shown on web pages.
  auto copy_link = views::CreateVectorImageButton(base::BindRepeating(
      &SidebarHeader::OnCopyLinkPressed, base::Unretained(this)));
  copy_link->SetVisible(false);
  views::SetImageFromVectorIconWithColor(
      copy_link.get(), vector_icons::kLinkIcon, kSiteInfoIconSize,
      views::IconColors(kColorOmniboxText, kColorOmniboxText));
  const std::u16string copy_link_name =
      l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_COPY_LINK);
  copy_link->SetTooltipText(copy_link_name);
  copy_link->GetViewAccessibility().SetName(copy_link_name);
  copy_link_ = AddChildView(std::move(copy_link));
  InstallPillButtonHighlight(copy_link_);
  PrefService* prefs = browser_->GetProfile()->GetPrefs();
  auto address_menu = [&](views::View* button, AddressAction action) {
    address_action_menus_.push_back(
        std::make_unique<AddressActionMenu>(prefs, action));
    button->set_context_menu_controller(address_action_menus_.back().get());
  };
  address_menu(copy_link_, AddressAction::kCopyLink);
  address_menu(reader_, AddressAction::kReader);
  // Compass Shield, the ad blocker's: shown on web pages while it's on.
  shield_ = AddChildView(std::make_unique<CompassShieldButton>(
      browser_, base::BindRepeating(&SidebarHeader::OnShieldChanged,
                                    base::Unretained(this))));
  InstallPillButtonHighlight(shield_);
  address_menu(shield_, AddressAction::kShield);
  // Hidden until the active tab is in a language to translate.
  auto translate = std::make_unique<views::LabelButton>(base::BindRepeating(
      &SidebarHeader::OnTranslatePressed, base::Unretained(this)));
  translate->SetVisible(false);
  translate->SetBorder(views::CreateEmptyBorder(0));
  translate->SetImageLabelSpacing(kTranslateLabelSpacing);
  translate->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  translate->SetEnabledTextColors(kColorOmniboxText);
  translate_context_menu_ = std::make_unique<TranslateContextMenu>(
      base::BindRepeating(
          [](SidebarHeader* header) {
            header->ShowTranslateMenu(header->translate_);
          },
          base::Unretained(this)));
  translate->set_context_menu_controller(translate_context_menu_.get());
  translate_ = AddChildView(std::move(translate));
  InstallPillButtonHighlight(translate_);
  // Before Translate, when the user pinned them: Pin Tab, Screenshot, Share.
  for (AddressAction action : {AddressAction::kPinTab,
                               AddressAction::kScreenshot,
                               AddressAction::kShare}) {
    auto button = views::CreateVectorImageButton(
        base::BindRepeating(&SidebarHeader::OnExtraActionPressed,
                            base::Unretained(this), action));
    button->SetVisible(false);
    views::ImageButton* added = AddChildView(std::move(button));
    InstallPillButtonHighlight(added);
    address_menu(added, action);
    extra_actions_.push_back({action, added, false});
  }
  RegisterTranslationCallbacks();

  extensions_slot_ = AddChildView(CreateSlot());
  pinned_actions_slot_ = AddChildView(CreateSlot());
  downloads_hover_ = std::make_unique<downloads_bubble::DownloadsHoverOpener>(
      browser_, browser_->GetProfile()->GetPrefs(), pinned_actions_slot_,
      base::BindRepeating(
          [](SidebarHeader* header) -> views::View* {
            PinnedToolbarActionsContainer* actions =
                header->GetPinnedToolbarActions();
            return actions ? actions->GetButtonFor(kActionShowDownloads)
                           : nullptr;
          },
          base::Unretained(this)));
  // Unseen, and out of the pointer's way: the page's button stands for it.
  app_menu_slot_ = AddChildView(CreateSlot());
  app_menu_slot_->SetPaintToLayer();
  app_menu_slot_->layer()->SetFillsBoundsOpaquely(false);
  app_menu_slot_->layer()->SetOpacity(0.f);
  app_menu_slot_->SetCanProcessEventsWithinSubtree(false);
  WatchButtons(nullptr);

  mode_subscription_ = state_controller_->RegisterOnModeChanged(
      base::BindRepeating(&SidebarHeader::OnModeChanged,
                          base::Unretained(this)));
  if (auto* collapse =
          views::AsViewClass<views::LabelButton>(collapse_button_.get())) {
    collapse_icon_fitter_ = std::make_unique<CollapseIconFitter>(collapse);
  }
  if (collapse_button_) {
    collapse_button_watcher_ = std::make_unique<CollapseButtonWatcher>(
        collapse_button_,
        base::BindRepeating(&SidebarHeader::RecordToggleCenter,
                            base::Unretained(this)));
  }
  collapse_subscription_ = state_controller_->RegisterOnCollapseChanged(
      base::IgnoreArgs<tabs::VerticalTabStripCollapseState>(
          base::BindRepeating(&SidebarHeader::UpdateToolbarExpandButton,
                              base::Unretained(this))));
  if (actions::ActionItem* action = actions::ActionManager::Get().FindAction(
          kActionToggleCollapseVertical, actions_root_)) {
    collapse_action_subscription_ =
        action->AddActionChangedCallback(base::BindRepeating(
            &SidebarHeader::OnCollapseActionChanged, base::Unretained(this)));
  }
  shortcuts_observation_.Observe(&ShortcutSettings::Get());
  UpdateCollapseAction();
  pref_change_registrar_.Init(browser_->GetProfile()->GetPrefs());
  pref_change_registrar_.Add(
      prefs::kToolbarActionsInSiteInfo,
      base::BindRepeating(&SidebarHeader::OnToolbarActionsPlacementChanged,
                          base::Unretained(this)));
  toolbar_actions_in_site_info_ =
      browser_->GetProfile()->GetPrefs()->GetBoolean(
          prefs::kToolbarActionsInSiteInfo);
  pref_change_registrar_.Add(
      prefs::kShowReaderButton,
      base::BindRepeating(&SidebarHeader::OnReaderButtonPrefChanged,
                          base::Unretained(this)));
  reader_button_enabled_ = browser_->GetProfile()->GetPrefs()->GetBoolean(
      prefs::kShowReaderButton);
  pref_change_registrar_.Add(
      prefs::kDownloadsInRow,
      base::BindRepeating(&SidebarHeader::OnPinnedExtensionsChanged,
                          base::Unretained(this)));
  pref_change_registrar_.Add(
      prefs::kAddressActions,
      base::BindRepeating(&SidebarHeader::OnAddressActionsChanged,
                          base::Unretained(this)));
  if (ToolbarActionsModel* model =
          ToolbarActionsModel::Get(browser_->GetProfile())) {
    pinned_extensions_observer_ =
        std::make_unique<PinnedExtensionsObserver>(model, this);
  }
  pref_change_registrar_.Add(
      prefs::kShowToolbar,
      base::BindRepeating(&SidebarHeader::OnShowToolbarChanged,
                          base::Unretained(this)));
  for (const char* pref :
       {prefs::kCompactToolbar, prefs::kToolbarColor,
        prefs::kToolbarSiteNameOnly, prefs::kToolbarCenterAddress}) {
    pref_change_registrar_.Add(
        pref, base::BindRepeating(&SidebarHeader::OnToolbarLookPrefChanged,
                                  base::Unretained(this)));
  }
  show_toolbar_ =
      browser_->GetProfile()->GetPrefs()->GetBoolean(prefs::kShowToolbar);

  for (int command : {IDC_BACK, IDC_FORWARD, IDC_RELOAD}) {
    chrome::AddCommandObserver(browser_, command, this);
    EnabledStateChangedForCommand(command,
                                  chrome::IsCommandEnabled(browser_, command));
  }
  browser_->GetTabStripModel()->AddObserver(this);
  UpdateForActiveTab();
}

SidebarHeader::~SidebarHeader() {
  // BrowserView gives the controls back first (DetachToolbar()): the toolbar
  // uses them until it is destroyed.
  CHECK(moved_views_.empty());
  // The address buttons come back with the controls (SetToolbar(nullptr)).
  CHECK(!address_buttons_slot_);
  site_actions_bubble_.reset();
  pref_change_registrar_.RemoveAll();
  download_progress_.reset();
  downloads_hover_.reset();
  watched_buttons_.clear();
  expand_lock_.reset();
  browser_->GetTabStripModel()->RemoveObserver(this);
  for (int command : {IDC_BACK, IDC_FORWARD, IDC_RELOAD}) {
    chrome::RemoveCommandObserver(browser_, command, this);
  }
}

// static
SidebarHeader* SidebarHeader::From(BrowserWindowInterface* browser) {
  return Get(browser->GetUnownedUserDataHost());
}

// static
std::u16string SidebarHeader::GetPillText(const GURL& url) {
  if (IsNewTabPage(url)) {
    return l10n_util::GetStringUTF16(IDS_COMPASS_SIDEBAR_HEADER_NEW_TAB_PILL);
  }
  if (url.SchemeIsHTTPOrHTTPS() && url.has_host()) {
    return base::UTF8ToUTF16(url_formatter::StripWWW(std::string(url.host())));
  }
  return base::UTF8ToUTF16(ToCompassURL(url).spec());
}

int SidebarHeader::GetTrailingCaptionX() const {
  const views::View* region = parent();
  while (region && !views::IsViewClass<VerticalTabStripRegionView>(region)) {
    region = region->parent();
  }
  const int caption_width = GetSidebarTrailingCaptionWidth(region);
  if (!region || caption_width <= 0) {
    return std::numeric_limits<int>::max();
  }
  // From the region's outer edge, its right: a view's own coordinates go
  // left to right whether its parent mirrors it or not.
  gfx::Point point(region->width() - caption_width, 0);
  views::View::ConvertPointToTarget(region, this, &point);
  return point.x();
}

views::ProposedLayout SidebarHeader::CalculateProposedLayout(
    const views::SizeBounds& size_bounds) const {
  views::ProposedLayout layout =
      VerticalTabStripTopContainer::CalculateProposedLayout(size_bounds);
  // Tab search and the tab groups menu aren't in Compass (compass_prefs.cc
  // unpins them as the profile loads). Whatever pins them later, their
  // button never shows, cut off at the header's edge (GitHub #57, #108).
  for (views::ChildLayout& child : layout.child_layouts) {
    if (child.child_view == combo_button_) {
      child.visible = false;
      child.bounds = gfx::Rect();
    }
  }
  const std::array<views::View*, 3> buttons = {back_.get(), forward_.get(),
                                               reload_.get()};
  const int width = layout.host_size.width();
  int bottom = layout.host_size.height();

  if (IsLaidOutCollapsed(width)) {
    for (views::View* view : {static_cast<views::View*>(back_.get()),
                              static_cast<views::View*>(forward_.get()),
                              static_cast<views::View*>(reload_.get()),
                              static_cast<views::View*>(pill_.get()),
                              static_cast<views::View*>(site_info_.get()),
                              static_cast<views::View*>(reader_.get()),
                              static_cast<views::View*>(copy_link_.get()),
                              static_cast<views::View*>(shield_.get()),
                              static_cast<views::View*>(translate_.get()),
                              extensions_slot_.get(),
                              pinned_actions_slot_.get()}) {
      layout.child_layouts.emplace_back(view, false, gfx::Rect());
    }
    layout.child_layouts.emplace_back(app_menu_slot_.get(), true,
                                      app_menu_bounds_);
    // The content setting icons stay as indicators, in a column
    // (UpdateContentSettingsOrientation()).
    const gfx::Size icons_size = content_settings_->GetPreferredSize();
    const bool show_icons = icons_size.height() > 0;
    gfx::Rect icons_bounds;
    if (show_icons) {
      icons_bounds =
          gfx::Rect((width - icons_size.width()) / 2,
                    layout.host_size.height() + kButtonGap, icons_size.width(),
                    icons_size.height());
      layout.host_size.set_height(icons_bounds.bottom() + kButtonGap);
    }
    layout.child_layouts.emplace_back(content_settings_.get(), show_icons,
                                      icons_bounds);
    return layout;
  }

  // Upstream centers its row (collapse button and the rest, after the
  // caption buttons) in its own height; center it on the caption buttons'
  // line instead (GetWindowTitlebarHeight() puts them there). Wrapped under
  // the caption buttons, the collapse button starts the row.
  // With the toolbar shown, its middle instead: the caption buttons are
  // there too (GetWindowTitlebarHeight()).
  const int row_line_y = show_toolbar_ && toolbar_
                             ? GetToolbarCenterYInWidget(toolbar_)
                             : kCaptionButtonsCenterY;
  if (const views::ChildLayout* collapse =
          FindChildLayout(layout, collapse_button_);
      collapse && collapse->visible &&
      (collapse->bounds.x() > 0 || show_toolbar_)) {
    gfx::Point origin;
    views::View::ConvertPointToWidget(this, &origin);
    const int row_center_y = collapse->bounds.CenterPoint().y();
    const int shift = row_line_y - origin.y() - row_center_y;
    // After the caption buttons, wherever they are (GetCaptionButtonsShift():
    // padded on the toolbar's row).
    int caption_shift = 0;
    for (const views::View* view = parent(); view; view = view->parent()) {
      if (views::IsViewClass<BrowserView>(view)) {
        caption_shift = GetCaptionButtonsShift(view);
        break;
      }
    }
    for (views::ChildLayout& child : layout.child_layouts) {
      if (child.visible &&
          child.bounds.CenterPoint().y() == row_center_y) {
        // Upstream counts the caption buttons from the region's padding;
        // the header starts GetSidebarHeaderLeadingOutset() before it.
        child.bounds.Offset(GetSidebarHeaderLeadingOutset() + caption_shift,
                            shift);
        bottom = std::max(bottom, child.bounds.bottom());
      }
    }
  }

  // The toolbar has back, forward, reload, the address and the rest
  // (prefs::kShowToolbar): only upstream's row stays, beside it.
  if (show_toolbar_) {
    for (views::View* view : {static_cast<views::View*>(back_.get()),
                              static_cast<views::View*>(forward_.get()),
                              static_cast<views::View*>(reload_.get()),
                              static_cast<views::View*>(pill_.get()),
                              static_cast<views::View*>(site_info_.get()),
                              static_cast<views::View*>(reader_.get()),
                              static_cast<views::View*>(copy_link_.get()),
                              static_cast<views::View*>(shield_.get()),
                              static_cast<views::View*>(translate_.get()),
                              static_cast<views::View*>(content_settings_.get()),
                              extensions_slot_.get(),
                              pinned_actions_slot_.get(),
                              app_menu_slot_.get()}) {
      layout.child_layouts.emplace_back(view, false, gfx::Rect());
    }
    layout.host_size.set_height(bottom);
    // The address buttons may be in the toolbar's address field.
    layout.child_layouts.erase(
        std::remove_if(layout.child_layouts.begin(),
                       layout.child_layouts.end(),
                       [this](const views::ChildLayout& c) {
                         return c.child_view->parent() != this;
                       }),
        layout.child_layouts.end());
    return layout;
  }

  // The nav buttons (back, forward, reload) end the top row, left of the
  // combo button if any of it shows, centered on the collapse button. The
  // app menu is under the sidebar's page, before the spaces.
  layout.child_layouts.emplace_back(app_menu_slot_.get(), true,
                                    app_menu_bounds_);
  // Not their preferred size, which follows the one they have (RowButton).
  const int full_size = GetLayoutConstant(LayoutConstant::kToolbarButtonHeight);
  gfx::Size button_size(full_size, full_size);
  int button_gap = kButtonGap;
  int buttons_width =
      static_cast<int>(buttons.size()) * (full_size + kButtonGap) - kButtonGap;
  const views::ChildLayout* collapse =
      FindChildLayout(layout, collapse_button_);
  const views::ChildLayout* combo = FindChildLayout(layout, combo_button_);
  // The trailing column: the toolbar buttons' hover (kPillHeight square,
  // GetSidebarHeaderButtonHighlightSize()) ends at the header's edge, where
  // the sidebar's rows do, so the buttons overhang it by the rest.
  const int column_end =
      width +
      (GetLayoutConstant(LayoutConstant::kToolbarButtonHeight) - kPillHeight) /
          2;
  int left = collapse && collapse->visible ? collapse->bounds.right() : 0;
  int right = column_end;
  const bool combo_shown = combo && combo->visible && !combo->bounds.IsEmpty();
  if (combo_shown) {
    right = combo->bounds.x();
  }
  int center_y =
      collapse && collapse->visible ? collapse->bounds.CenterPoint().y()
                                    : bottom / 2;
  // With the sidebar on the right (off macOS), the caption buttons are at
  // the header's top right, over its row: the buttons end before them.
  if (const int caption_x = GetTrailingCaptionX(); caption_x < right) {
    right = std::min(right, caption_x - kButtonGap);
  }
  bool show_reload = true;
  if (right - left - 2 * kButtonGap < buttons_width) {
    // No room: they and the sidebar's toggle shrink, side by side. Reload
    // goes when they'd be too narrow (⌘R and the app menu still reload).
    if (combo_shown) {
      right -= kButtonGap;
    }
    const int row_x = collapse && collapse->visible ? collapse->bounds.x() : 0;
    const int shown_collapse = collapse && collapse->visible ? 1 : 0;
    int shown = static_cast<int>(buttons.size());
    int each = (right - row_x) / (shown + shown_collapse);
    if (each < kMinRowButtonWidth) {
      show_reload = false;
      --shown;
      each = (right - row_x) / (shown + shown_collapse);
    }
    if (each >= kMinRowButtonWidth) {
      each = std::min(each, kPillHeight);
      button_size = gfx::Size(each, each >= kFullIconRowButtonWidth
                                        ? full_size
                                        : kSmallRowButtonHeight);
      button_gap = 0;
      buttons_width = shown * each;
      for (views::ChildLayout& child : layout.child_layouts) {
        if (shown_collapse && child.child_view == collapse_button_) {
          child.bounds.set_width(std::min(each, child.bounds.width()));
        }
      }
    } else {
      // The caption buttons leave no room at all (Windows and Linux, with
      // the sidebar on the right): a row of their own, at their full size.
      show_reload = true;
      right = column_end;
      center_y = bottom + full_size / 2;
      bottom += full_size;
      if (buttons_width > right) {
        show_reload = false;
        buttons_width -= full_size + kButtonGap;
      }
    }
  } else if (combo_shown) {
    right -= kButtonGap;
  }
  // Without the combo button, reload ends at the header's edge, as the
  // pinned actions do: one column of icons down the sidebar's trailing side,
  // with the page's section buttons (.section-header in
  // resources/sidebar/app.css).
  int x = right - buttons_width;
  for (views::View* view : buttons) {
    if (view == reload_ && !show_reload) {
      layout.child_layouts.emplace_back(view, false, gfx::Rect());
      continue;
    }
    layout.child_layouts.emplace_back(
        view, true,
        gfx::Rect(gfx::Point(x, center_y - button_size.height() / 2),
                  button_size));
    x += button_size.width() + button_gap;
  }

  // The pill's row: the pill alone; the extensions and pinned actions
  // (downloads among them) on a row of their own under it, aligned right.
  const int pill_y = bottom + kPillMargin;
  const int pill_center_y = pill_y + kPillHeight / 2;
  // The extensions and pinned actions size themselves to the space their
  // parent says is available (FillLayout: the slot's own size), and drop
  // icons that don't fit (the pinned extensions' row under the pill wraps
  // them instead). Tell them how much they could have, or they could
  // never grow: the header's width, the extensions sharing it with the
  // pinned actions.
  const gfx::Size pinned_size = GetSlotSize(pinned_actions_slot_);
  const int pinned_available = width;
  const int extensions_available =
      pinned_size.IsEmpty() ? width
                            : width - pinned_size.width() - kButtonGap;
  auto place = [&](views::View* slot, int right_edge, int row_center_y,
                   int available_width,
                   std::optional<gfx::Size> slot_size = std::nullopt) {
    const gfx::Size size = slot_size.value_or(GetSlotSize(slot));
    const bool visible = !size.IsEmpty();
    layout.child_layouts.emplace_back(
        slot, visible,
        visible ? gfx::Rect(right_edge - size.width(),
                            row_center_y - size.height() / 2, size.width(),
                            size.height())
                : gfx::Rect(),
        views::SizeBounds(available_width, {}));
    return visible ? right_edge - size.width() - kButtonGap : right_edge;
  };

  int content_bottom = pill_y + kPillHeight;
  if (ShowsToolbarActionsInSiteInfo()) {
    // Held but not drawn: site info lists them. They still size themselves
    // to the row they'd have, so they're ready when they come back. Pinned
    // extensions, and Downloads when the user pinned it there, are the
    // exception: a row of their own under the pill, Downloads at its end.
    const bool extensions_row = ShowsPinnedExtensionsRow();
    const bool downloads_row = ShowsDownloadsInRow();
    // The extensions may wrap onto more lines (IconContainerLayout), at the
    // width they share with Downloads.
    const int extensions_width = downloads_row ? extensions_available : width;
    const gfx::Size extensions_size =
        extensions_row ? GetRowSlotSize(extensions_slot_, extensions_width)
                       : gfx::Size();
    const gfx::Size downloads_size =
        downloads_row ? GetSlotSize(pinned_actions_slot_) : gfx::Size();
    const int row_height =
        std::max(extensions_size.height(), downloads_size.height());
    // Top-aligned: Downloads beside the extensions' first line.
    const int row_top = content_bottom + kPillMargin;
    int row_right = column_end;
    if (downloads_row) {
      row_right = place(pinned_actions_slot_, row_right,
                        row_top + downloads_size.height() / 2,
                        pinned_available);
    } else {
      layout.child_layouts.emplace_back(
          pinned_actions_slot_.get(), false, gfx::Rect(),
          views::SizeBounds(pinned_available, {}));
    }
    if (extensions_row) {
      place(extensions_slot_, row_right,
            row_top + extensions_size.height() / 2, extensions_width,
            extensions_size);
    } else {
      layout.child_layouts.emplace_back(extensions_slot_.get(), false,
                                        gfx::Rect(),
                                        views::SizeBounds(width, {}));
    }
    if (row_height > 0) {
      content_bottom += kPillMargin + row_height;
    }
  } else {
    int row_height = 0;
    for (views::View* slot :
         {extensions_slot_.get(), pinned_actions_slot_.get()}) {
      row_height = std::max(row_height, GetSlotSize(slot).height());
    }
    const int row_center_y = content_bottom + kPillMargin + row_height / 2;
    place(extensions_slot_,
          place(pinned_actions_slot_, column_end, row_center_y,
                pinned_available),
          row_center_y, extensions_available);
    if (row_height > 0) {
      content_bottom += kPillMargin + row_height;
    }
  }
  const gfx::Rect pill_bounds(0, pill_y, width, kPillHeight);
  layout.child_layouts.emplace_back(pill_.get(), true, pill_bounds);
  layout.child_layouts.emplace_back(
      site_info_.get(), show_site_info_,
      gfx::Rect(kSiteInfoInset, pill_center_y - kSiteInfoSize / 2,
                kSiteInfoSize, kSiteInfoSize));
  // At the pill's right end: Copy Link, Compass Shield, Reader, Translate
  // and the content setting icons.
  int icons_right = pill_bounds.right() - kSiteInfoInset;
  layout.child_layouts.emplace_back(
      copy_link_.get(), show_copy_link_,
      gfx::Rect(icons_right - kSiteInfoSize,
                pill_center_y - kSiteInfoSize / 2, kSiteInfoSize,
                kSiteInfoSize));
  if (show_copy_link_) {
    icons_right -= kSiteInfoSize + kButtonGap;
  }
  // Compass Shield before it: a shield, with the count beside it.
  const int shield_width = ShieldButtonWidth();
  layout.child_layouts.emplace_back(
      shield_.get(), show_shield_,
      gfx::Rect(icons_right - shield_width,
                pill_center_y - kSiteInfoSize / 2, shield_width,
                kSiteInfoSize));
  if (show_shield_) {
    icons_right -= shield_width + kButtonGap;
  }
  layout.child_layouts.emplace_back(
      reader_.get(), show_reader_,
      gfx::Rect(icons_right - kSiteInfoSize,
                pill_center_y - kSiteInfoSize / 2, kSiteInfoSize,
                kSiteInfoSize));
  if (show_reader_) {
    icons_right -= kSiteInfoSize + kButtonGap;
  }
  // Translate before Reader: an icon, with the download's progress beside
  // it while a language downloads.
  const int translate_width = TranslateButtonWidth();
  layout.child_layouts.emplace_back(
      translate_.get(), show_translate_,
      gfx::Rect(icons_right - translate_width,
                pill_center_y - kSiteInfoSize / 2, translate_width,
                kSiteInfoSize));
  if (show_translate_) {
    icons_right -= translate_width + kButtonGap;
  }
  // Pin Tab, Screenshot, Share, left to right.
  for (auto it = extra_actions_.rbegin(); it != extra_actions_.rend(); ++it) {
    layout.child_layouts.emplace_back(
        it->button.get(), it->show,
        gfx::Rect(icons_right - kSiteInfoSize,
                  pill_center_y - kSiteInfoSize / 2, kSiteInfoSize,
                  kSiteInfoSize));
    if (it->show) {
      icons_right -= kSiteInfoSize + kButtonGap;
    }
  }
  const gfx::Size icons_size = content_settings_->GetPreferredSize();
  layout.child_layouts.emplace_back(
      content_settings_.get(), icons_size.width() > 0,
      gfx::Rect(icons_right - icons_size.width(),
                pill_center_y - icons_size.height() / 2, icons_size.width(),
                icons_size.height()));
  layout.host_size.set_height(content_bottom + kPillMargin);
  if (continue_animation_.is_animating()) {
    // What doesn't fit yet is clipped.
    layout.host_size.set_height(continue_animation_.CurrentValueBetween(
        continue_from_height_, layout.host_size.height()));
  }
  layout.child_layouts.erase(
      std::remove_if(layout.child_layouts.begin(), layout.child_layouts.end(),
                     [this](const views::ChildLayout& c) {
                       return c.child_view->parent() != this;
                     }),
      layout.child_layouts.end());
  return layout;
}

void SidebarHeader::ContinueFrom(const SidebarHeader& old) {
  TRACE_EVENT0("browser", "Compass.SidebarHeader.ContinueFrom");
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    return;
  }
  continue_from_height_ = old.height();
  continue_animation_.SetSlideDuration(kContinueDuration);
  continue_animation_.SetTweenType(gfx::Tween::EASE_OUT);
  continue_animation_.Reset(0);
  continue_animation_.Show();
  for (views::View* slot : {extensions_slot_.get(),
                            pinned_actions_slot_.get()}) {
    if (!slot) {
      continue;
    }
    slot->SetPaintToLayer();
    slot->layer()->SetFillsBoundsOpaquely(false);
    slot->layer()->SetOpacity(0.f);
    ui::ScopedLayerAnimationSettings settings(slot->layer()->GetAnimator());
    settings.SetTransitionDuration(kContinueDuration);
    settings.SetTweenType(gfx::Tween::EASE_OUT);
    slot->layer()->SetOpacity(1.f);
  }
  PreferredSizeChanged();
}

void SidebarHeader::AnimationProgressed(const gfx::Animation* animation) {
  PreferredSizeChanged();
}

void SidebarHeader::AnimationEnded(const gfx::Animation* animation) {
  for (views::View* slot : {extensions_slot_.get(),
                            pinned_actions_slot_.get()}) {
    if (slot && slot->layer()) {
      slot->DestroyLayer();
    }
  }
  PreferredSizeChanged();
}

void SidebarHeader::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  VerticalTabStripTopContainer::OnBoundsChanged(previous_bounds);
  UpdateContentSettingsOrientation();
  PlaceAppMenu();
  if (width() != previous_bounds.width()) {
    UpdateCopyLinkButton();
    UpdateShieldButton();
    UpdateExtraActionButtons();
  }
}

bool SidebarHeader::IsPositionInWindowCaption(const gfx::Point& point) {
  for (views::View* view :
       {static_cast<views::View*>(back_), static_cast<views::View*>(forward_),
        static_cast<views::View*>(reload_), static_cast<views::View*>(pill_),
        static_cast<views::View*>(site_info_),
        static_cast<views::View*>(reader_),
        static_cast<views::View*>(copy_link_),
        static_cast<views::View*>(shield_),
        static_cast<views::View*>(translate_),
        static_cast<views::View*>(content_settings_), extensions_slot_.get(),
        pinned_actions_slot_.get()}) {
    if (view->parent() == this && view->GetVisible() &&
        view->bounds().Contains(point)) {
      return false;
    }
  }
  return VerticalTabStripTopContainer::IsPositionInWindowCaption(point);
}

void SidebarHeader::ViewHierarchyChanged(
    const views::ViewHierarchyChangedDetails& details) {
  VerticalTabStripTopContainer::ViewHierarchyChanged(details);
  // Called for changes anywhere under the header, before a removal. Once
  // the slots are there, the constructor is done adding buttons.
  if (!extensions_slot_ || !pinned_actions_slot_ || !app_menu_slot_) {
    return;
  }
  if (Contains(details.parent)) {
    WatchButtons(details.is_add ? nullptr : details.child.get());
  }
}

views::View* SidebarHeader::GetBubbleAnchorView() {
  // Collapsed, the pill isn't drawn, but a bubble anchored to it shows the
  // sidebar until it closes (UpdateExpandLock()), and follows the pill there.
  return pill_;
}

bool SidebarHeader::ShowsToolbarActionsInSiteInfo() const {
  return toolbar_actions_in_site_info_ && HoldsToolbarControls();
}

void SidebarHeader::OnPinnedExtensionsChanged() {
  UpdateExtensionsLook();
  InvalidateLayout();
  PreferredSizeChanged();
}

void SidebarHeader::UpdateExtensionsLook() {
  // Downloads' button, in the row under the pill when pinned there: its
  // right click unpins it from the row (DownloadsRowMenu); upstream's menu
  // has no Unpin for it. Upstream's again in the toolbar.
  if (PinnedToolbarActionsContainer* pinned = GetPinnedToolbarActions()) {
    if (views::View* downloads = pinned->GetButtonFor(kActionShowDownloads)) {
      if (!downloads_row_menu_) {
        downloads_row_menu_ = std::make_unique<DownloadsRowMenu>(
            browser_->GetProfile()->GetPrefs());
      }
      views::ContextMenuController* current =
          downloads->context_menu_controller();
      if (ShowsToolbarActionsInSiteInfo()) {
        if (current != downloads_row_menu_.get()) {
          downloads_upstream_menu_ = current;
          downloads->set_context_menu_controller(downloads_row_menu_.get());
        }
      } else if (current == downloads_row_menu_.get()) {
        downloads->set_context_menu_controller(downloads_upstream_menu_);
      }
    }
  }
  ExtensionsToolbarDesktop* extensions = GetExtensionsToolbar();
  if (!extensions) {
    return;
  }
  if (views::View* button = extensions->GetExtensionsButton()) {
    button->SetVisible(!ShowsToolbarActionsInSiteInfo());
  }
  // The row under the pill wraps its pinned extensions onto more lines
  // rather than dropping the ones that don't fit (IconContainerLayout); in
  // the toolbar they still drop into the extensions menu.
  extensions->SetProperty(kWrapsIconsKey, ShowsPinnedExtensionsRow());
  extensions->InvalidateLayout();
}

bool SidebarHeader::ShowsDownloadsInRow() const {
  return ShowsToolbarActionsInSiteInfo() &&
         !pinned_actions_slot_->children().empty() &&
         browser_->GetProfile()->GetPrefs()->GetBoolean(
             prefs::kDownloadsInRow);
}

bool SidebarHeader::ShowsPinnedExtensionsRow() const {
  if (!ShowsToolbarActionsInSiteInfo() || extensions_slot_->children().empty()) {
    return false;
  }
  const ToolbarActionsModel* model =
      ToolbarActionsModel::Get(browser_->GetProfile());
  return model && !model->pinned_action_ids().empty();
}

ExtensionsToolbarDesktop* SidebarHeader::GetExtensionsToolbar() {
  if (!HoldsToolbarControls() || extensions_slot_->children().empty()) {
    return nullptr;
  }
  return views::AsViewClass<ExtensionsToolbarDesktop>(
      extensions_slot_->children().front());
}

PinnedToolbarActionsContainer* SidebarHeader::GetPinnedToolbarActions() {
  if (!HoldsToolbarControls() || pinned_actions_slot_->children().empty()) {
    return nullptr;
  }
  return views::AsViewClass<PinnedToolbarActionsContainer>(
      pinned_actions_slot_->children().front());
}

bool SidebarHeader::IsInHiddenToolbarActions(const views::View* view) const {
  // Downloads in the row under the pill shows: its bubble points at it.
  return view && ShowsToolbarActionsInSiteInfo() &&
         (extensions_slot_->Contains(view) ||
          (pinned_actions_slot_->Contains(view) && !ShowsDownloadsInRow()));
}

views::View* SidebarHeader::GetSiteInfoAnchorView() {
  // In Compass's toolbar, the address field's site icon.
  if (StylesToolbar() && toolbar_ && toolbar_->location_bar_view()) {
    return toolbar_->location_bar_view()->location_icon_view();
  }
  // As GetBubbleAnchorView(): collapsed, the bubble shows the sidebar.
  return show_site_info_ ? static_cast<views::View*>(site_info_.get())
                         : static_cast<views::View*>(pill_.get());
}

std::optional<double> SidebarHeader::download_progress_for_testing() const {
  return progress_ring_->progress();
}

void SidebarHeader::OnToolbarActionsPlacementChanged() {
  toolbar_actions_in_site_info_ =
      browser_->GetProfile()->GetPrefs()->GetBoolean(
          prefs::kToolbarActionsInSiteInfo);
  UpdateExtensionsLook();
  // Site info shows on the new tab page only while it holds them.
  UpdateForActiveTab();
  UpdateDownloadRing();
  InvalidateLayout();
  PreferredSizeChanged();
}

void SidebarHeader::UpdateDownloadRing() {
  if (!ShowsToolbarActionsInSiteInfo()) {
    download_progress_.reset();
  } else if (!download_progress_) {
    download_progress_ = std::make_unique<DownloadProgress>(
        browser_->GetProfile()->GetDownloadManager(),
        base::BindRepeating(&SidebarHeader::UpdateDownloadRing,
                            base::Unretained(this)));
  }
  std::optional<double> progress =
      download_progress_ ? download_progress_->Get() : std::nullopt;
  // Whole percents: downloads update far more often than that.
  if (progress && *progress >= 0) {
    progress = std::round(*progress * 100) / 100;
  }
  if (progress == progress_ring_->progress()) {
    return;
  }
  progress_ring_->SetProgress(progress);
  site_info_->SchedulePaint();
}

std::optional<bubble_anchor_util::AnchorConfiguration>
SidebarHeader::GetPageInfoAnchorConfiguration() {
  if (!HoldsToolbarControls()) {
    return std::nullopt;
  }
  if (site_info_->IsDrawn()) {
    return bubble_anchor_util::AnchorConfiguration{
        views::BubbleAnchor(site_info_.get()), kSiteInfoButtonElementId,
        GetArrowTowardPage(this, views::BubbleBorder::TOP_LEFT)};
  }
  if (pill_->IsDrawn()) {
    return bubble_anchor_util::AnchorConfiguration{
        views::BubbleAnchor(pill_.get()), std::nullopt,
        GetArrowTowardPage(this, views::BubbleBorder::TOP_LEFT)};
  }
  return std::nullopt;
}

void SidebarHeader::UpdateContentSettingsIcons() {
  content_settings_->UpdateContentSettingViewsVisibility();
  UpdatePillInsets();
}

bool SidebarHeader::FocusToolbarControls() {
  return HoldsToolbarControls() && SetPaneFocus(back_);
}

bool SidebarHeader::FocusAppMenu() {
  if (!HoldsToolbarControls() || app_menu_slot_->children().empty()) {
    return false;
  }
  return SetPaneFocus(app_menu_slot_->children().front());
}

void SidebarHeader::ShowAppMenu() {
  if (!HoldsToolbarControls() || app_menu_slot_->children().empty()) {
    return;
  }
  if (auto* button = views::AsViewClass<AppMenuButton>(
          app_menu_slot_->children().front())) {
    button->ShowMenu();
  }
}

void SidebarHeader::SetAppMenuBounds(const gfx::Rect& bounds_in_page) {
  app_menu_bounds_in_page_ = bounds_in_page;
  PlaceAppMenu();
}

void SidebarHeader::PlaceAppMenu() {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  views::View* page = browser_view && browser_view->tab_strip_view()
                          ? FindSidebarPage(browser_view->tab_strip_view())
                          : nullptr;
  if (!page || app_menu_bounds_in_page_.IsEmpty()) {
    return;
  }
  if (!sidebar_page_watcher_) {
    sidebar_page_watcher_ = std::make_unique<CollapseButtonWatcher>(
        page, base::BindRepeating(&SidebarHeader::PlaceAppMenu,
                                  base::Unretained(this)));
  }
  app_menu_bounds_ = GetMirroredRect(
      views::View::ConvertRectToTarget(page, this, app_menu_bounds_in_page_));
  // Not a new layout: this runs during the region's.
  app_menu_slot_->SetBoundsRect(app_menu_bounds_);
}

base::CallbackListSubscription SidebarHeader::AddAppMenuStateCallback(
    AppMenuStateCallback callback) {
  return app_menu_state_callbacks_.Add(std::move(callback));
}

void SidebarHeader::NotifyAppMenuState() {
  const views::Button* button =
      app_menu_slot_->children().empty()
          ? nullptr
          : views::Button::AsButton(app_menu_slot_->children().front());
  const bool focused = button && button->HasFocus();
  // Its menu holds it pressed; a bubble is anchored to it.
  const bool open =
      button &&
      (button->GetState() == views::Button::STATE_PRESSED ||
       std::ranges::any_of(watched_buttons_, [&](const auto& watched) {
         return watched->button == button && watched->anchored;
       }));
  if (focused == app_menu_focused_ && open == app_menu_open_) {
    return;
  }
  app_menu_focused_ = focused;
  app_menu_open_ = open;
  app_menu_state_callbacks_.Notify(focused, open);
}

bool SidebarHeader::IsLaidOutCollapsed(int width) const {
  // Expanded on hover (or held expanded for a bubble), the region is
  // collapsed but as wide as expanded: lay out as expanded, as the page does.
  return state_controller_->IsCollapsed() &&
         width < tabs::kVerticalTabStripCollapseSnapWidth;
}

void SidebarHeader::UpdateContentSettingsOrientation() {
  const bool collapsed = IsLaidOutCollapsed(width());
  auto* layout =
      static_cast<views::BoxLayout*>(content_settings_->GetLayoutManager());
  const auto orientation = collapsed ? views::BoxLayout::Orientation::kVertical
                                     : views::BoxLayout::Orientation::kHorizontal;
  if (layout->GetOrientation() == orientation) {
    return;
  }
  // Invalidates the layout, so the header is laid out again with the icons'
  // new size.
  layout->SetOrientation(orientation);
  UpdatePillInsets();
}

bool SidebarHeader::SetPaneFocus(views::View* view) {
  // The region is the pane, as F6 finds it: Escape goes back to where focus
  // was, as from the toolbar.
  for (views::View* ancestor = parent(); ancestor;
       ancestor = ancestor->parent()) {
    if (auto* pane = views::AsViewClass<views::AccessiblePaneView>(ancestor)) {
      return pane->SetPaneFocus(view);
    }
  }
  return false;
}

void SidebarHeader::WatchButtons(const views::View* removed) {
  std::vector<views::Button*> buttons;
  CollectButtons(this, buttons);
  if (removed) {
    std::erase_if(buttons, [removed](views::Button* button) {
      return removed->Contains(button);
    });
  }
  std::erase_if(watched_buttons_, [&](const auto& watched) {
    return !std::ranges::contains(buttons, watched->button.get());
  });
  for (views::Button* button : buttons) {
    if (std::ranges::contains(watched_buttons_, button,
                              [](const auto& watched) {
                                return watched->button.get();
                              })) {
      continue;
    }
    auto watched = std::make_unique<WatchedButton>();
    watched->button = button;
    watched->subscription = button->AddAnchorCountChangedCallback(
        base::BindRepeating(&SidebarHeader::OnAnchorCountChanged,
                            base::Unretained(this), watched.get()));
    watched_buttons_.push_back(std::move(watched));
  }
  UpdateExpandLock();
}

void SidebarHeader::OnAnchorCountChanged(WatchedButton* watched,
                                         size_t count) {
  watched->anchored = count > 0;
  UpdateExpandLock();
  NotifyAppMenuState();
}

void SidebarHeader::UpdateExpandLock() {
  const bool anchored = std::ranges::any_of(
      watched_buttons_, [](const auto& watched) { return watched->anchored; });
  if (!anchored) {
    expand_lock_.reset();
    return;
  }
  if (expand_lock_) {
    return;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  if (browser_view && browser_view->tab_strip_view()) {
    // Expanding on hover ignores the setting under this lock.
    expand_lock_ = browser_view->tab_strip_view()->GetExpandOnHoverLock(
        ExpandOnHoverLockType::kKeepExpanded);
  }
}

void SidebarHeader::EnabledStateChangedForCommand(int id, bool enabled) {
  switch (id) {
    case IDC_BACK:
      back_->SetEnabled(enabled);
      break;
    case IDC_FORWARD:
      forward_->SetEnabled(enabled);
      break;
    case IDC_RELOAD:
      reload_->SetEnabled(enabled);
      break;
  }
}

void SidebarHeader::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (selection.active_tab_changed()) {
    UpdateForActiveTab();
  }
}

void SidebarHeader::OnTabChangedAt(tabs::TabInterface* tab,
                                   TabChangeType change_type) {
  if (tab == browser_->GetActiveTabInterface()) {
    UpdateForActiveTab();
  }
}

SkColor SidebarHeader::GetIconLabelBubbleSurroundingForegroundColor() const {
  return GetColorProvider() ? GetColorProvider()->GetColor(kColorOmniboxText)
                            : gfx::kPlaceholderColor;
}

SkColor SidebarHeader::GetIconLabelBubbleBackgroundColor() const {
  const ui::ColorProvider* provider = GetColorProvider();
  return provider ? color_utils::GetResultingPaintColor(
                        GetPillWash(provider),
                        provider->GetColor(ui::kColorFrameActive))
                  : gfx::kPlaceholderColor;
}

bool SidebarHeader::ShouldHideContentSettingImage() {
  // The location bar shows them while it has the toolbar's controls.
  return !HoldsToolbarControls();
}

content::WebContents* SidebarHeader::GetContentSettingWebContents() {
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  return tab ? tab->GetContents() : nullptr;
}

ContentSettingBubbleModelDelegate*
SidebarHeader::GetContentSettingBubbleModelDelegate() {
  return BrowserContentSettingBubbleModelDelegate::From(browser_);
}

void SidebarHeader::SetToolbar(ToolbarView* toolbar) {
  // Without a toolbar the window is closing (compass::DetachToolbar(), from
  // ~BrowserView): its features go before the header, so stop watching them.
  // A toolbar again, and the next update watches them again.
  window_closing_ = !toolbar;
  if (!toolbar) {
    pin_state_observer_.reset();
  }
  if (!toolbar) {
    ReturnToolbarControls();
    toolbar_styled_ = false;
    // The toolbar goes, and its children with it.
    toolbar_look_ = nullptr;
    toolbar_expand_ = nullptr;
  }
  toolbar_ = toolbar;
  UpdateToolbarControls();
}

bool SidebarHeader::ShouldHoldToolbarControls() const {
  return toolbar_ && state_controller_->ShouldDisplayVerticalTabs() &&
         !show_toolbar_;
}

void SidebarHeader::UpdateToolbarControls() {
  // Upstream's look back before the header takes the controls, which keeps
  // the pinned actions' divider as it finds it; Compass's after they're
  // back in the toolbar.
  if (!StylesToolbar()) {
    UpdateToolbarStyle();
  }
  if (ShouldHoldToolbarControls()) {
    TakeToolbarControls();
  } else {
    ReturnToolbarControls();
  }
  if (StylesToolbar()) {
    UpdateToolbarStyle();
  }
  UpdateAddressButtonsPlace();
}

bool SidebarHeader::StylesToolbar() const {
  return toolbar_ && show_toolbar_ &&
         state_controller_->ShouldDisplayVerticalTabs();
}

void SidebarHeader::UpdateToolbarStyle() {
  const bool styled = StylesToolbar();
  if (!toolbar_ || styled == toolbar_styled_) {
    return;
  }
  toolbar_styled_ = styled;
  // The profile is the sidebar's ⋯ menu's.
  if (AvatarToolbarButton* avatar = toolbar_->avatar_toolbar_button()) {
    avatar->SetVisible(!styled && AvatarToolbarButtonInterface::CanShowForProfile(
                                      browser_->GetProfile()));
  }
  // No dividers, after the extensions and after the pinned actions: they
  // take no room, as the pinned actions' in the header
  // (SetPinnedDividerLook()).
  views::View* pinned = FindChildWithElementId(
      toolbar_, kPinnedToolbarActionsContainerElementId);
  std::array<views::View*, 2> dividers = {
      nullptr,
      pinned ? FindChildWithElementId(
                   pinned, kPinnedToolbarActionsContainerDividerElementId)
             : nullptr};
  for (views::View* child : toolbar_->children()) {
    if (views::IsViewClass<ToolbarDivider>(child)) {
      dividers[0] = child;
      break;
    }
  }
  for (size_t i = 0; i < dividers.size(); ++i) {
    views::View* divider = dividers[i];
    if (!divider) {
      continue;
    }
    if (styled) {
      toolbar_divider_sizes_[i] = divider->GetPreferredSize();
      const gfx::Insets* margins = divider->GetProperty(views::kMarginsKey);
      toolbar_divider_margins_[i] = margins ? *margins : gfx::Insets();
      divider->SetProperty(views::kMarginsKey, gfx::Insets());
      divider->SetPreferredSize(gfx::Size());
    } else {
      divider->SetProperty(views::kMarginsKey, toolbar_divider_margins_[i]);
      divider->SetPreferredSize(toolbar_divider_sizes_[i]);
    }
    if (divider->parent()) {
      divider->parent()->InvalidateLayout();
    }
  }
  // The address field's focus ring follows its corners. From the toolbar:
  // at startup the window's BrowserView isn't the browser's yet.
  if (LocationBarView* location_bar = toolbar_->location_bar_view()) {
    if (styled) {
      views::HighlightPathGenerator::Install(
          location_bar, std::make_unique<views::RoundRectHighlightPathGenerator>(
                            gfx::Insets(), kHeaderCornerRadius));
    } else {
      views::InstallPillHighlightPathGenerator(location_bar);
    }
    // The field opens the command bar instead of taking focus
    // (AddressFieldOpensCommandBar()); upstream decides again.
    // Styled, the toolbar shows; otherwise the header holds its controls
    // and hides it, or horizontal tabs show it.
    location_bar->UpdateFocusBehavior(
        styled || !state_controller_->ShouldDisplayVerticalTabs());
    // The site chip ("Not secure") as the buttons inside the header's pill,
    // or upstream's round ends (half its height).
    if (LocationIconView* chip = location_bar->location_icon_view()) {
      chip->SetCornerRadii(gfx::RoundedCornersF(
          styled ? kPillButtonCornerRadius
                 : chip->GetPreferredSize().height() / 2.f));
    }
    // The whole address, or only the site's name (ShowsOnlySiteName()).
    location_bar->Update(/*contents=*/nullptr);
  }
  // The space's look under the toolbar's controls, in upstream's
  // background's place.
  if (auto* background =
          toolbar_->background()
              ? toolbar_->background()->AsA<CustomCornersBackground>()
              : nullptr) {
    background->SetVisible(!styled);
  }
  if (styled && !toolbar_look_) {
    toolbar_look_ = toolbar_->AddChildViewAt(
        std::make_unique<ToolbarLook>(browser_, toolbar_), 0);
  } else if (!styled && toolbar_look_) {
    toolbar_->RemoveChildViewT(toolbar_look_.ExtractAsDangling());
  }
  if (styled && !toolbar_expand_) {
    auto expand = std::make_unique<ToolbarButton>(base::BindRepeating(
        &SidebarHeader::OnToolbarExpandPressed, base::Unretained(this)));
    // Before back, after the look.
    toolbar_expand_ = toolbar_->AddChildViewAt(std::move(expand), 1);
  } else if (!styled && toolbar_expand_) {
    toolbar_->RemoveChildViewT(toolbar_expand_.ExtractAsDangling());
  }
  UpdateToolbarExpandButton();
  toolbar_->InvalidateLayout();
  // The address field's background and the buttons' hovers are made from
  // the theme: a theme change makes them again with the new look.
  if (views::Widget* widget = toolbar_->GetWidget()) {
    widget->ThemeChanged();
  }
}

void SidebarHeader::OnCollapseActionChanged() {
  if (updating_collapse_action_) {
    return;
  }
  UpdateCollapseAction();
  UpdateToolbarExpandButton();
}

void SidebarHeader::OnShortcutsChanged() {
  UpdateCollapseAction();
  UpdateToolbarExpandButton();
}

void SidebarHeader::UpdateCollapseAction() {
  actions::ActionItem* action = actions::ActionManager::Get().FindAction(
      kActionToggleCollapseVertical, actions_root_);
  if (!action) {
    return;
  }
  const base::AutoReset<bool> updating(&updating_collapse_action_, true);
  // As upstream's UpdateCollapseActionItem() reads it.
  const bool collapsed = state_controller_->GetCollapseState() !=
                         tabs::VerticalTabStripCollapseState::kExpanded;
  const std::u16string text = l10n_util::GetStringUTF16(
      collapsed ? IDS_COMPASS_SIDEBAR_EXPAND : IDS_COMPASS_SIDEBAR_COLLAPSE);
  const std::vector<ui::Accelerator> accelerators =
      ::compass::GetAccelerators(IDC_TOGGLE_VERTICAL_TABS_COLLAPSE);
  const ui::Accelerator accelerator =
      accelerators.empty() ? ui::Accelerator() : accelerators.front();
  action->SetAccelerator(accelerator);
  action->SetText(text);
  action->SetTooltipText(
      accelerators.empty()
          ? text
          : l10n_util::GetStringFUTF16(IDS_COMPASS_SIDEBAR_WITH_SHORTCUT, text,
                                       accelerator.GetShortcutText()));
}

void SidebarHeader::UpdateToolbarExpandButton() {
  RecordToggleCenter();
  if (!toolbar_expand_) {
    return;
  }
  const bool shown = ToolbarExpandButtonFits();
  // The action's icon and text say "expand" while collapsed; upstream
  // updates them after the collapse callbacks, so this follows the action
  // (OnCollapseActionChanged()).
  if (actions::ActionItem* action = actions::ActionManager::Get().FindAction(
          kActionToggleCollapseVertical, actions_root_)) {
    toolbar_expand_->SetImageModel(views::Button::STATE_NORMAL,
                                   action->GetImage());
    toolbar_expand_->SetTooltipText(std::u16string(action->GetTooltipText()));
    toolbar_expand_->GetViewAccessibility().SetName(
        std::u16string(action->GetText()));
  }
  if (toolbar_expand_->GetVisible() != shown) {
    toolbar_expand_->SetVisible(shown);
    if (!in_toolbar_layout_) {
      toolbar_->InvalidateLayout();
    }
  }
}

void SidebarHeader::RecordToggleCenter() {
  // Open, with the toolbar: as the sidebar collapses, the button stays put
  // and the toolbar's takes over there.
  // Laid out open and at rest: the header slides sideways as the sidebar
  // collapses or expands, its button with it.
  const BrowserAnimationController* animations =
      BrowserAnimationController::From(browser_);
  if (!show_toolbar_ || !toolbar_ || state_controller_->IsCollapsed() ||
      (animations &&
       animations->IsAnimating(TabStripAnimations::kVerticalTabStrip)) ||
      IsLaidOutCollapsed(width()) || !collapse_button_->GetVisible() ||
      collapse_button_->size().IsEmpty() || !collapse_button_->GetWidget()) {
    return;
  }
  const gfx::Rect bounds =
      collapse_button_->ConvertRectToWidget(collapse_button_->GetLocalBounds());
  if (toolbar_->ConvertRectToWidget(toolbar_->GetLocalBounds()).x() <
      bounds.right()) {
    return;
  }
  toggle_center_x_ = bounds.CenterPoint().x();
}

int SidebarHeader::GetToolbarXInWidget() const {
  // As this layout lays it out (SetToolbarLayoutX()), not where it was.
  const int layout_x = toolbar_->GetProperty(kToolbarLayoutXKey);
  if (layout_x >= 0) {
    if (const std::optional<int> x = BrowserViewXToWidget(layout_x)) {
      return *x;
    }
  }
  return toolbar_->ConvertRectToWidget(toolbar_->GetLocalBounds()).x();
}

std::optional<int> SidebarHeader::BrowserViewXToWidget(int x) const {
  for (const views::View* view = toolbar_->parent(); view;
       view = view->parent()) {
    if (views::IsViewClass<BrowserView>(view)) {
      gfx::Point origin(x, 0);
      views::View::ConvertPointToWidget(view, &origin);
      return origin.x();
    }
  }
  return std::nullopt;
}

std::optional<int> SidebarHeader::GetToolbarToggleCenterX() const {
  if (!toggle_center_x_ || !toolbar_ || !toolbar_expand_) {
    return std::nullopt;
  }
  // No further left than the toolbar's start with the sidebar collapsed
  // (where there's no room before it, off macOS). In the widget, as the
  // rest: on Linux the browser view starts after the window's own border.
  return std::max(
      *toggle_center_x_,
      BrowserViewXToWidget(kCollapsedSidebarWidth)
              .value_or(kCollapsedSidebarWidth) +
          GetLayoutInsets(LayoutInset::TOOLBAR_INTERIOR_MARGIN).left() +
          toolbar_expand_->GetPreferredSize().width() / 2);
}

void SidebarHeader::UpdateToolbarExpandButtonInLayout() {
  base::AutoReset<bool> in_layout(&in_toolbar_layout_, true);
  UpdateToolbarExpandButton();
}

bool SidebarHeader::ToolbarExpandButtonFits() const {
  const std::optional<int> center = GetToolbarToggleCenterX();
  if (!center) {
    // Never laid out open with the toolbar: collapsed or not.
    return state_controller_->IsCollapsed();
  }
  // Once the card's edge (the toolbar's) has passed under the collapse
  // button: it's the same button then, in the same place.
  const int toolbar_x = GetToolbarXInWidget();
  return toolbar_x +
             GetLayoutInsets(LayoutInset::TOOLBAR_INTERIOR_MARGIN).left() +
             toolbar_expand_->GetPreferredSize().width() / 2 <=
         *center;
}

std::optional<int> SidebarHeader::GetToolbarExpandButtonInset() const {
  const std::optional<int> center = GetToolbarToggleCenterX();
  if (!center || !StylesToolbar()) {
    return std::nullopt;
  }
  const int toolbar_x = GetToolbarXInWidget();
  const int half = toolbar_expand_->GetPreferredSize().width() / 2;
  const int margin =
      GetLayoutInsets(LayoutInset::TOOLBAR_INTERIOR_MARGIN).left();
  // Shown, the expand button is centered there; hidden, back starts where
  // it will be after it, so nothing jumps as it shows or hides.
  const int start = toolbar_expand_->GetVisible() ? *center - half
                                                   : *center + half;
  // Never over caption buttons beside it (macOS, collapsed).
  int clear = 0;
  if (toolbar_->GetProperty(kToolbarLeadingInsetKey) > 0) {
    if (const views::View* view = toolbar_->parent(); view) {
      for (; view && !views::IsViewClass<BrowserView>(view);
           view = view->parent()) {
      }
      if (view) {
        clear = GetCaptionButtonsTrailingEdge(view) + kButtonGap;
      }
    }
  }
  return std::max(0, std::max(start, clear) - margin - toolbar_x);
}

void SidebarHeader::OnToolbarExpandPressed() {
  if (actions::ActionItem* action = actions::ActionManager::Get().FindAction(
          kActionToggleCollapseVertical, actions_root_)) {
    action->InvokeAction();
  }
}

void SidebarHeader::OnToolbarLookPrefChanged() {
  if (!toolbar_ || !StylesToolbar()) {
    return;
  }
  // The buttons' insets, the address field's height and color, and the
  // toolbar's margins are read again as the theme changes.
  if (views::Widget* widget = toolbar_->GetWidget()) {
    widget->ThemeChanged();
  }
  // Up to the browser view, which sizes the toolbar again. The address may
  // be shorter or longer (kToolbarSiteNameOnly).
  if (LocationBarView* location_bar = toolbar_->location_bar_view()) {
    location_bar->Update(/*contents=*/nullptr);
    location_bar->InvalidateLayout();
  }
  // The pinned extensions' buttons have another size (GetToolbarActionSize()).
  if (views::View* extensions = FindChildWithElementId(
          toolbar_, kToolbarExtensionsContainerElementId)) {
    for (views::View* child : extensions->children()) {
      child->InvalidateLayout();
    }
  }
  toolbar_->InvalidateLayout();
}

void SidebarHeader::OnShowToolbarChanged() {
  show_toolbar_ =
      browser_->GetProfile()->GetPrefs()->GetBoolean(prefs::kShowToolbar);
  UpdateToolbarControls();
  UpdateForActiveTab();
  UpdateDownloadRing();
  InvalidateLayout();
  PreferredSizeChanged();
  // Collapsed, the caption buttons show in the toolbar, or go with the
  // sidebar without it.
  for (views::View* view = parent(); view; view = view->parent()) {
    if (WindowFrame* frame = WindowFrame::FromRegion(view)) {
      frame->UpdateCaptionButtons();
      break;
    }
  }
  // Their height and inset follow the toolbar's: once it's laid out, the
  // system places them again.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<SidebarHeader> header) {
                       if (!header) {
                         return;
                       }
                       for (views::View* view = header->parent(); view;
                            view = view->parent()) {
                         if (WindowFrame* frame =
                                 WindowFrame::FromRegion(view)) {
                           frame->RelayoutCaptionButtons();
                           break;
                         }
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void SidebarHeader::TakeToolbarControls() {
  if (!toolbar_ || HoldsToolbarControls()) {
    return;
  }
  const std::array<std::pair<views::View*, views::View*>, 3> moves = {{
      {FindChildWithElementId(toolbar_, kToolbarExtensionsContainerElementId),
       extensions_slot_},
      {FindChildWithElementId(toolbar_,
                              kPinnedToolbarActionsContainerElementId),
       pinned_actions_slot_},
      {toolbar_->GetViewByID(VIEW_ID_APP_MENU), app_menu_slot_},
  }};
  for (auto [view, slot] : moves) {
    if (!view || view->parent() != toolbar_) {
      continue;
    }
    moved_views_.push_back({view, toolbar_->GetIndexOf(view).value()});
    slot->AddChildView(view);
  }
  // The toolbar's flex layout hides what doesn't fit, and that sticks once
  // the views leave it: while the toolbar was shown (horizontal tabs,
  // prefs::kShowToolbar) and as it goes away. Here they have rows of their
  // own. The pinned actions never hide themselves; the extensions do when
  // they have nothing to show.
  if (PinnedToolbarActionsContainer* pinned = GetPinnedToolbarActions()) {
    pinned->SetVisible(true);
  }
  if (ExtensionsToolbarDesktop* extensions = GetExtensionsToolbar()) {
    extensions->UpdateContainerVisibility();
  }
  if (!app_menu_slot_->children().empty()) {
    app_menu_focus_watcher_ = std::make_unique<AppMenuFocusWatcher>(
        app_menu_slot_->children().front(),
        base::BindRepeating(&SidebarHeader::NotifyAppMenuState,
                            base::Unretained(this)));
    if (auto* button =
            views::Button::AsButton(app_menu_slot_->children().front())) {
      app_menu_pressed_subscription_ = button->AddStateChangedCallback(
          base::BindRepeating(&SidebarHeader::NotifyAppMenuState,
                              base::Unretained(this)));
    }
  }
  UpdateExtensionsLook();
  // No separator after the pinned actions: in their own row, nothing follows
  // them. Their layout shows and hides the divider, so it takes no room
  // instead.
  if (!pinned_actions_slot_->children().empty()) {
    pinned_divider_ =
        FindChildWithElementId(pinned_actions_slot_->children().front(),
                               kPinnedToolbarActionsContainerDividerElementId);
  }
  if (pinned_divider_) {
    pinned_divider_size_ = pinned_divider_->GetPreferredSize();
    const gfx::Insets* margins =
        pinned_divider_->GetProperty(views::kMarginsKey);
    pinned_divider_margins_ = margins ? *margins : gfx::Insets();
    SetPinnedDividerLook(gfx::Size(), gfx::Insets());
  }
  UpdateForActiveTab();
  UpdateDownloadRing();
  // Lays out BrowserView too, which shows or hides the toolbar.
  toolbar_->InvalidateLayout();
  PreferredSizeChanged();
}

void SidebarHeader::SetPinnedDividerLook(const gfx::Size& size,
                                         const gfx::Insets& margins) {
  // Margins first: a new preferred size has the pinned actions measure
  // themselves at once, and a margin alone doesn't tell them to measure
  // again. They'd keep the divider's old margins, a gap after their last
  // button, out of line with the app menu above.
  pinned_divider_->SetProperty(views::kMarginsKey, margins);
  pinned_divider_->SetPreferredSize(size);
  pinned_divider_->parent()->InvalidateLayout();
}

void SidebarHeader::ReturnToolbarControls() {
  if (!toolbar_ || !HoldsToolbarControls()) {
    return;
  }
  app_menu_focus_watcher_.reset();
  app_menu_pressed_subscription_ = {};
  // In reverse, so each index is the one the view had.
  for (auto it = moved_views_.rbegin(); it != moved_views_.rend(); ++it) {
    toolbar_->AddChildViewAt(
        it->view.get(),
        std::min(it->toolbar_index, toolbar_->children().size()));
  }
  // Downloads' own menu again, in the toolbar.
  if (PinnedToolbarActionsContainer* pinned = GetPinnedToolbarActions()) {
    if (views::View* downloads = pinned->GetButtonFor(kActionShowDownloads)) {
      if (downloads_row_menu_ &&
          downloads->context_menu_controller() == downloads_row_menu_.get()) {
        downloads->set_context_menu_controller(downloads_upstream_menu_);
      }
    }
  }
  // The toolbar has no site info to open the extensions menu from. Shown
  // once back there: here, it would lay out the header, which asks the
  // window's animations (gone when the window closes).
  for (const auto& moved : moved_views_) {
    if (auto* extensions =
            views::AsViewClass<ExtensionsToolbarDesktop>(moved.view.get())) {
      if (views::View* button = extensions->GetExtensionsButton()) {
        button->SetVisible(true);
      }
      // One line again (UpdateExtensionsLook()): in the toolbar the lines
      // would be one over the other, out of it.
      extensions->SetProperty(kWrapsIconsKey, false);
      extensions->InvalidateLayout();
    }
  }
  moved_views_.clear();
  // Back in the toolbar first: from here, the size change lays out the
  // header, which asks the window's animations (gone when the window
  // closes).
  if (pinned_divider_) {
    SetPinnedDividerLook(pinned_divider_size_, pinned_divider_margins_);
    pinned_divider_ = nullptr;
  }
  UpdateDownloadRing();
  // Lays out BrowserView too, which shows or hides the toolbar.
  toolbar_->InvalidateLayout();
  PreferredSizeChanged();
}

void SidebarHeader::OnModeChanged(
    tabs::VerticalTabStripStateController* controller) {
  UpdateToolbarControls();
}

void SidebarHeader::UpdateForActiveTab() {
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  const GURL url = contents ? contents->GetVisibleURL() : GURL();
  pill_->SetText(GetPillText(url));

  // The location bar's model follows the active tab even while hidden.
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  LocationBarView* location_bar =
      browser_view ? browser_view->GetLocationBarView() : nullptr;
  has_page_info_ = location_bar && contents && !IsNewTabPage(url);
  // Without page info (the new tab page, an empty window), it still opens
  // the extensions and downloads while they're in site info.
  show_site_info_ = has_page_info_ || ShowsToolbarActionsInSiteInfo();
  const std::u16string tooltip = l10n_util::GetStringUTF16(
      has_page_info_ ? IDS_COMPASS_SIDEBAR_HEADER_SITE_INFO
                     : IDS_COMPASS_SITE_ACTIONS_TOOLBAR_BUTTON);
  site_info_->SetTooltipText(tooltip);
  site_info_->GetViewAccessibility().SetName(tooltip);
  if (!has_page_info_) {
    views::SetImageFromVectorIconWithColor(
        site_info_, vector_icons::kTuneIcon, kSiteInfoIconSize,
        views::IconColors(kColorOmniboxText, kColorOmniboxText));
  } else {
    const LocationBarModel* model = location_bar->GetLocationBarModel();
    const ui::ColorId color =
        model->GetSecurityLevel() == security_state::DANGEROUS
            ? kColorOmniboxSecurityChipDangerous
            : kColorOmniboxText;
    views::SetImageFromVectorIconWithColor(
        site_info_, model->GetVectorIcon(), kSiteInfoIconSize,
        views::IconColors(color, color));
  }
  UpdateContentSettingsIcons();
  UpdateCopyLinkButton();
  UpdateShieldButton();
  UpdateReaderButton();
  UpdateTranslateButton();
  UpdateExtraActionButtons();
  reload_->ChangeMode(contents && contents->IsLoading()
                          ? ReloadButton::Mode::kStop
                          : ReloadButton::Mode::kReload,
                      /*force=*/false);
}

void SidebarHeader::UpdatePillInsets() {
  const int text_left = show_site_info_
                            ? kSiteInfoInset + kSiteInfoSize + kSiteInfoTextGap
                            : kPillHorizontalPadding;
  // Reload's always there.
  int icons_width = content_settings_->GetPreferredSize().width();
  icons_width += kSiteInfoSize + (icons_width > 0 ? kButtonGap : 0);
  if (show_copy_link_) {
    icons_width += kSiteInfoSize + (icons_width > 0 ? kButtonGap : 0);
  }
  if (show_shield_) {
    icons_width += ShieldButtonWidth() + (icons_width > 0 ? kButtonGap : 0);
  }
  if (show_reader_) {
    icons_width += kSiteInfoSize + (icons_width > 0 ? kButtonGap : 0);
  }
  if (show_translate_) {
    icons_width += TranslateButtonWidth() + (icons_width > 0 ? kButtonGap : 0);
  }
  for (const ExtraAction& extra : extra_actions_) {
    if (extra.show) {
      icons_width += kSiteInfoSize + (icons_width > 0 ? kButtonGap : 0);
    }
  }
  const int text_right = icons_width > 0
                             ? kSiteInfoInset + icons_width + kSiteInfoInset
                             : kPillHorizontalPadding;
  // A new border lays the header out.
  const gfx::Insets insets = gfx::Insets::TLBR(0, text_left, 0, text_right);
  if (!pill_->GetBorder() || pill_->GetInsets() != insets) {
    pill_->SetBorder(views::CreateEmptyBorder(insets));
  }
  if (address_buttons_slot_) {
    static_cast<AddressButtonsSlot*>(address_buttons_slot_.get())->Refresh();
  }
}

bool SidebarHeader::HasAddressRoom() const {
  return StylesToolbar() || width() >= kMinWidthForCopyLink;
}

std::vector<views::View*> SidebarHeader::GetAddressButtons() const {
  std::vector<views::View*> buttons;
  for (const ExtraAction& extra : extra_actions_) {
    buttons.push_back(extra.button);
  }
  buttons.push_back(translate_);
  buttons.push_back(reader_);
  buttons.push_back(shield_);
  buttons.push_back(copy_link_);
  return buttons;
}

int SidebarHeader::AddressButtonWidth(const views::View* button) const {
  if (button == shield_) {
    return ShieldButtonWidth();
  }
  if (button == translate_) {
    return TranslateButtonWidth();
  }
  return kSiteInfoSize;
}

void SidebarHeader::UpdateAddressButtonsPlace() {
  views::View* slot =
      StylesToolbar() && toolbar_
          ? FindAddressButtonsSlot(toolbar_->location_bar_view())
          : nullptr;
  if (slot == address_buttons_slot_) {
    return;
  }
  if (address_buttons_slot_) {
    // Back into the header, before the slots, as the constructor put them.
    auto* old = static_cast<AddressButtonsSlot*>(address_buttons_slot_.get());
    for (views::View* button : GetAddressButtons()) {
      AddChildViewAt(old->RemoveChildViewT(button),
                     GetIndexOf(extensions_slot_).value());
    }
    old->SetWidthCallback({});
    address_buttons_slot_ = nullptr;
  }
  if (slot) {
    for (views::View* button : GetAddressButtons()) {
      slot->AddChildView(RemoveChildViewT(button));
    }
    address_buttons_slot_ = slot;
    static_cast<AddressButtonsSlot*>(slot)->SetWidthCallback(
        base::BindRepeating(&SidebarHeader::AddressButtonWidth,
                            base::Unretained(this)));
  }
  // The room for them changes with their place.
  UpdateCopyLinkButton();
  UpdateShieldButton();
  UpdateExtraActionButtons();
  UpdatePillInsets();
  InvalidateLayout();
}

void SidebarHeader::UpdateReaderButton() {
  ReaderMode* reader_mode = ReaderMode::From(browser_);
  const bool show =
      reader_button_enabled_ && reader_mode && reader_mode->IsAvailable();
  const bool showing = reader_mode && reader_mode->IsShowing();
  if (show == show_reader_ && showing == reader_showing_ &&
      reader_->GetVisible() == show && !reader_->GetTooltipText().empty()) {
    return;
  }
  show_reader_ = show;
  reader_showing_ = showing;
  // In Reader the book takes the accent color, as a pressed toggle.
  const ui::ColorId color =
      showing ? ui::kColorSysPrimary : ui::ColorId(kColorOmniboxText);
  views::SetImageFromVectorIconWithColor(reader_, kMenuBookIcon,
                                         kSiteInfoIconSize,
                                         views::IconColors(color, color));
  const std::u16string tooltip = l10n_util::GetStringUTF16(
      showing ? IDS_COMPASS_SIDEBAR_HEADER_HIDE_READER
              : IDS_COMPASS_SIDEBAR_HEADER_SHOW_READER);
  reader_->SetTooltipText(tooltip);
  reader_->GetViewAccessibility().SetName(tooltip);
  reader_->SetVisible(show);
  UpdatePillInsets();
  InvalidateLayout();
}

void SidebarHeader::OnReaderButtonPrefChanged() {
  reader_button_enabled_ = browser_->GetProfile()->GetPrefs()->GetBoolean(
      prefs::kShowReaderButton);
  UpdateReaderButton();
}

void SidebarHeader::UpdateCopyLinkButton() {
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  const GURL url = contents ? contents->GetVisibleURL() : GURL();
  // Not in a narrow sidebar, where the address needs the room; site info
  // still has Copy Link.
  const bool show = (url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile()) &&
                    HasAddressRoom() &&
                    IsInAddress(*browser_->GetProfile()->GetPrefs(),
                                AddressAction::kCopyLink);
  if (show == show_copy_link_ && copy_link_->GetVisible() == show) {
    return;
  }
  show_copy_link_ = show;
  copy_link_->SetVisible(show);
  UpdatePillInsets();
  InvalidateLayout();
}

void SidebarHeader::UpdateShieldButton() {
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  // Not in a narrow sidebar, as Copy Link: the address needs the room, and
  // page info still has the site's switch.
  shield_->SetHasRoom(HasAddressRoom());
  shield_->SetInAddress(IsInAddress(*browser_->GetProfile()->GetPrefs(),
                                    AddressAction::kShield));
  shield_->SetWebContents(tab ? tab->GetContents() : nullptr);
  OnShieldChanged();
}

void SidebarHeader::OnShieldChanged() {
  // From the button's constructor, before it's here.
  if (!shield_) {
    return;
  }
  const bool show = shield_->ShouldShow();
  const int width = ShieldButtonWidth();
  if (show == show_shield_ && width == shield_width_) {
    return;
  }
  show_shield_ = show;
  shield_width_ = width;
  UpdatePillInsets();
  InvalidateLayout();
}

int SidebarHeader::ShieldButtonWidth() const {
  return shield_->GetText().empty()
             ? kSiteInfoSize
             : std::max(kSiteInfoSize, shield_->GetPreferredSize().width());
}

void SidebarHeader::OnCopyLinkPressed() {
  // As Copy Link in site info: the address, and a toast.
  chrome::ExecuteCommand(browser_, IDC_COPY_URL);
}

void SidebarHeader::OnReaderPressed() {
  if (ReaderMode* reader_mode = ReaderMode::From(browser_)) {
    reader_mode->Toggle();
  }
}

bool SidebarHeader::HasPill() const {
  return state_controller_->ShouldDisplayVerticalTabs() && !show_toolbar_ &&
         !IsLaidOutCollapsed(width());
}

int SidebarHeader::TranslateButtonWidth() const {
  return translate_->GetText().empty()
             ? kSiteInfoSize
             : std::max(kSiteInfoSize, translate_->GetPreferredSize().width());
}

void SidebarHeader::UpdateTranslateButton() {
  using translate::TranslationTabState;
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  TranslationTabState* state =
      contents ? TranslationTabState::FromWebContents(contents) : nullptr;
  const TranslationTabState::Step step =
      state ? state->step() : TranslationTabState::Step::kNone;
  const bool show = step != TranslationTabState::Step::kNone &&
                    IsInAddress(*browser_->GetProfile()->GetPrefs(),
                                AddressAction::kTranslate);

  // Accent while translated or busy, as Reader's book in Reader; the error
  // color when it failed.
  ui::ColorId color = kColorOmniboxText;
  std::u16string label;
  std::u16string tooltip;
  const std::u16string language =
      state ? l10n_util::GetDisplayNameForLocale(
                  state->source_language(),
                  g_browser_process->GetApplicationLocale(), true)
            : std::u16string();
  switch (step) {
    case TranslationTabState::Step::kNone:
      break;
    case TranslationTabState::Step::kOffered:
      tooltip = l10n_util::GetStringFUTF16(
          IDS_COMPASS_SIDEBAR_HEADER_TRANSLATE_FROM, language);
      break;
    case TranslationTabState::Step::kTranslating:
      color = ui::kColorSysPrimary;
      tooltip =
          l10n_util::GetStringUTF16(IDS_COMPASS_SIDEBAR_HEADER_TRANSLATING);
      break;
    case TranslationTabState::Step::kDownloading: {
      color = ui::kColorSysPrimary;
      // "12/45 MB": whole megabytes, at least 1 of the total.
      const int64_t mb = 1000 * 1000;
      const std::u16string received =
          base::FormatNumber(state->received() / mb);
      const std::u16string total =
          base::FormatNumber(std::max<int64_t>(1, (state->total() + mb / 2) / mb));
      label = l10n_util::GetStringFUTF16(
          IDS_COMPASS_SIDEBAR_HEADER_TRANSLATE_PROGRESS, received, total);
      tooltip = l10n_util::GetStringFUTF16(
          IDS_COMPASS_SIDEBAR_HEADER_TRANSLATE_DOWNLOADING, language, received,
          total);
      break;
    }
    case TranslationTabState::Step::kTranslated:
      color = ui::kColorSysPrimary;
      tooltip = l10n_util::GetStringFUTF16(
          IDS_COMPASS_TRANSLATE_MENU_TRANSLATED_FROM, language);
      break;
    case TranslationTabState::Step::kError:
      color = ui::kColorSysError;
      tooltip =
          l10n_util::GetStringUTF16(IDS_COMPASS_SIDEBAR_HEADER_TRANSLATE_FAILED);
      break;
  }
  const bool changed = show != show_translate_ ||
                       label != translate_->GetText() ||
                       tooltip != translate_->GetTooltipText();
  show_translate_ = show;
  translate_->SetImageModel(
      views::Button::STATE_NORMAL,
      ui::ImageModel::FromVectorIcon(kTranslateOldIcon, color,
                                     kSiteInfoIconSize));
  translate_->SetText(label);
  translate_->SetTooltipText(tooltip);
  translate_->GetViewAccessibility().SetName(tooltip);
  translate_->SetVisible(show);
  if (changed) {
    UpdatePillInsets();
    InvalidateLayout();
  }
}

void SidebarHeader::OnTranslatePressed() {
  using translate::TranslationTabState;
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  TranslationTabState* state =
      contents ? TranslationTabState::FromWebContents(contents) : nullptr;
  if (!state) {
    return;
  }
  switch (state->step()) {
    case TranslationTabState::Step::kOffered:
      // Into the user's language, as the context menu's "Translate to …".
      if (ChromeTranslateClient* client =
              ChromeTranslateClient::FromWebContents(contents)) {
        client->GetTranslateManager()->ShowTranslateUI(
            /*auto_translate=*/true, /*triggered_from_menu=*/true);
      }
      break;
    case TranslationTabState::Step::kTranslating:
    case TranslationTabState::Step::kDownloading:
    case TranslationTabState::Step::kTranslated:
    case TranslationTabState::Step::kError:
      ShowTranslateMenu(translate_);
      break;
    case TranslationTabState::Step::kNone:
      break;
  }
}

void SidebarHeader::ShowTranslateMenu(views::View* anchor) {
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  if (!contents || !anchor || !CanTranslate()) {
    return;
  }
  // From the address's button, it can take the button out.
  base::RepeatingClosure unpin;
  if (anchor == translate_) {
    unpin = base::BindRepeating(
        [](PrefService* prefs) {
          SetInAddress(*prefs, AddressAction::kTranslate, false);
        },
        browser_->GetProfile()->GetPrefs());
  }
  translate_menu_ =
      std::make_unique<TranslatePillMenu>(contents, std::move(unpin));
  translate_menu_->Show(anchor);
}

bool SidebarHeader::CanTranslate() const {
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  translate::TranslationTabState* state =
      contents ? translate::TranslationTabState::FromWebContents(contents)
               : nullptr;
  return state &&
         state->step() != translate::TranslationTabState::Step::kNone;
}

void SidebarHeader::PressTranslate(views::View* anchor) {
  using translate::TranslationTabState;
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  TranslationTabState* state =
      contents ? TranslationTabState::FromWebContents(contents) : nullptr;
  if (!state) {
    return;
  }
  if (state->step() == TranslationTabState::Step::kOffered) {
    OnTranslatePressed();
  } else {
    ShowTranslateMenu(anchor);
  }
}

bool SidebarHeader::CanUseShield() const {
  return shield_ && shield_->IsAvailable();
}

void SidebarHeader::ToggleShieldPanel(views::View* anchor) {
  if (shield_) {
    shield_->TogglePanel(shield_->GetVisible() ? nullptr : anchor);
  }
}

void SidebarHeader::OnAddressActionsChanged() {
  UpdateCopyLinkButton();
  UpdateShieldButton();
  UpdateTranslateButton();
  UpdateExtraActionButtons();
}

void SidebarHeader::UpdateExtraActionButtons() {
  if (extra_actions_.empty()) {
    return;
  }
  // The window's features come after the header: watch its space from the
  // first update that finds them.
  if (!pin_state_observer_ && !window_closing_) {
    if (WindowFeatures* features = WindowFeatures::From(browser_)) {
      pin_state_observer_ = std::make_unique<PinStateObserver>(features, this);
    }
  }
  PrefService* prefs = browser_->GetProfile()->GetPrefs();
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  const GURL url = contents ? contents->GetVisibleURL() : GURL();
  // As Copy Link: on a web page or file, with room in the pill.
  const bool room =
      (url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile()) && HasAddressRoom();
  bool changed = false;
  for (ExtraAction& extra : extra_actions_) {
    bool available = false;
    const gfx::VectorIcon* icon = nullptr;
    int name = 0;
    switch (extra.action) {
      case AddressAction::kPinTab: {
        bool pinned = false;
        available = CanTogglePinTab(browser_, &pinned);
        icon = pinned ? &kKeepOffIcon : &kKeepIcon;
        name = pinned ? IDS_COMPASS_COMMAND_BAR_UNPIN_TAB
                      : IDS_COMPASS_COMMAND_BAR_PIN_TAB;
        break;
      }
      case AddressAction::kScreenshot:
        available = CanTakeScreenshot(contents);
        icon = &kScreenshotRegionIcon;
        name = IDS_COMPASS_SITE_ACTIONS_SCREENSHOT;
        break;
      case AddressAction::kShare:
        available = SharePopup(browser_, contents).CanShare();
        icon = &ShareIcon();
        name = IDS_COMPASS_SITE_ACTIONS_SHARE;
        break;
      default:
        break;
    }
    const bool show =
        room && available && IsInAddress(*prefs, extra.action);
    if (icon) {
      views::SetImageFromVectorIconWithColor(
          extra.button, *icon, kSiteInfoIconSize,
          views::IconColors(kColorOmniboxText, kColorOmniboxText));
      const std::u16string text = l10n_util::GetStringUTF16(name);
      extra.button->SetTooltipText(text);
      extra.button->GetViewAccessibility().SetName(text);
    }
    if (show != extra.show || extra.button->GetVisible() != show) {
      extra.show = show;
      extra.button->SetVisible(show);
      changed = true;
    }
  }
  if (changed) {
    UpdatePillInsets();
    InvalidateLayout();
  }
}

void SidebarHeader::OnExtraActionPressed(AddressAction action) {
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  switch (action) {
    case AddressAction::kPinTab:
      TogglePinTab(browser_);
      UpdateExtraActionButtons();
      break;
    case AddressAction::kScreenshot:
      TakeScreenshot(contents);
      break;
    case AddressAction::kShare:
      for (const ExtraAction& extra : extra_actions_) {
        if (extra.action == AddressAction::kShare) {
          share_popup_ = std::make_unique<SharePopup>(browser_, contents);
          share_popup_->Show(extra.button, base::OnceClosure());
        }
      }
      break;
    default:
      break;
  }
}

void SidebarHeader::OnPillPressed() {
  if (CommandBar* bar = CommandBar::From(browser_)) {
    bar->Show(command_bar::mojom::Mode::kCurrentEntry);
  }
}

void SidebarHeader::OnSiteInfoPressed() {
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  content::NavigationEntry* entry =
      contents ? contents->GetController().GetVisibleEntry() : nullptr;
  if (!has_page_info_ || !entry || entry->IsInitialEntry()) {
    // No site: the extensions and downloads alone. Pressed again, it
    // closes.
    if (site_actions_bubble_) {
      site_actions_bubble_->widget->Close();
    } else if (ShowsToolbarActionsInSiteInfo()) {
      site_actions_bubble_ = ShowSiteActionsBubble(
          browser_, this, site_info_, contents,
          base::BindOnce(
              [](base::WeakPtr<SidebarHeader> header) {
                // Not while its widget is closing.
                base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                    FROM_HERE,
                    base::BindOnce(
                        [](base::WeakPtr<SidebarHeader> header) {
                          if (header) {
                            header->site_actions_bubble_.reset();
                          }
                        },
                        header));
              },
              weak_factory_.GetWeakPtr()));
    }
    return;
  }
  // As ShowPageInfoDialogImpl() does, with this button as the anchor.
  PageInfoBubbleSpecification::Builder builder(
      views::BubbleAnchor(site_info_.get()),
      browser_->GetWindow()->GetNativeWindow(), contents,
      entry->GetVirtualURL());
  views::BubbleDialogDelegateView* bubble =
      PageInfoBubbleView::CreatePageInfoBubble(builder.Build());
  bubble->SetHighlightedElement(kSiteInfoButtonElementId);
  bubble->SetArrow(GetArrowTowardPage(this, views::BubbleBorder::TOP_LEFT));
  bubble->GetWidget()->Show();
}

namespace {

bool IsInSidebarHeader(const views::View* button) {
  for (const views::View* view = button; view; view = view->parent()) {
    if (views::IsViewClass<SidebarHeader>(view)) {
      return true;
    }
  }
  return false;
}

// The window's header when |view| is in its toolbar and the toolbar has
// Compass's look (SidebarHeader::StylesToolbar()), else null.
SidebarHeader* GetHeaderStylingToolbarOf(const views::View* view) {
  if (!view || !view->GetWidget()) {
    return nullptr;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForNativeWindow(
      view->GetWidget()->GetNativeWindow());
  if (!browser_view || !browser_view->toolbar() ||
      !browser_view->toolbar()->Contains(view)) {
    return nullptr;
  }
  SidebarHeader* header = SidebarHeader::From(browser_view->browser());
  return header && header->StylesToolbar() ? header : nullptr;
}

// The compact toolbar's buttons and address field.
constexpr int kCompactToolbarButtonSize = 28;

bool IsCompactToolbar(const views::View* view) {
  SidebarHeader* header = GetHeaderStylingToolbarOf(view);
  return header && header->browser()->GetProfile()->GetPrefs()->GetBoolean(
                       prefs::kCompactToolbar);
}

// A toolbar button that hovers as the header's do.
bool HasHeaderButtonLook(const views::View* button) {
  return IsInSidebarHeader(button) || GetHeaderStylingToolbarOf(button);
}

}  // namespace

gfx::Insets GetCompactToolbarButtonInsetReduction(const views::View* button) {
  // 34 DIP buttons down to 28.
  return IsCompactToolbar(button) ? gfx::Insets(3) : gfx::Insets();
}

int GetToolbarActionSize(const views::View* toolbar, int size) {
  return IsCompactToolbar(toolbar) ? kCompactToolbarButtonSize : size;
}

std::optional<int> GetCompactLocationBarHeight(
    const views::View* location_bar) {
  return IsCompactToolbar(location_bar)
             ? std::optional<int>(kCompactToolbarButtonSize)
             : std::nullopt;
}

gfx::Insets GetToolbarInteriorMargin(const views::View* toolbar,
                                     const gfx::Insets& margin) {
  if (!IsCompactToolbar(toolbar)) {
    return margin;
  }
  // 46 DIP high down to 36.
  gfx::Insets compact = margin;
  compact.set_top(4);
  compact.set_bottom(4);
  return compact;
}

std::unique_ptr<views::View> CreateAddressButtonsSlot() {
  return std::make_unique<AddressButtonsSlot>();
}

views::View* FindAddressButtonsSlot(views::View* location_bar) {
  if (!location_bar) {
    return nullptr;
  }
  for (views::View* child : location_bar->children()) {
    if (views::IsViewClass<AddressButtonsSlot>(child)) {
      return child;
    }
  }
  return nullptr;
}

std::optional<int> GetSidebarHeaderButtonCornerRadius(
    const views::View* button) {
  return HasHeaderButtonLook(button) ? std::optional<int>(kHeaderCornerRadius)
                                     : std::nullopt;
}

std::optional<int> GetSidebarHeaderButtonHighlightSize(
    const views::View* button) {
  return HasHeaderButtonLook(button) ? std::optional<int>(kPillHeight)
                                     : std::nullopt;
}

bool AddressFieldOpensCommandBar(const views::View* field) {
  return GetHeaderStylingToolbarOf(field) != nullptr;
}

bool OpenCommandBarForAddressField(const views::View* field) {
  SidebarHeader* header = GetHeaderStylingToolbarOf(field);
  if (!header) {
    return false;
  }
  chrome::ExecuteCommand(header->browser(), IDC_FOCUS_LOCATION);
  return true;
}

std::optional<SkColor> PickPageToolbarColor(
    std::optional<SkColor> theme_color,
    std::optional<SkColor> background_color,
    SkColor foreground) {
  const auto is_readable = [&](std::optional<SkColor> color) {
    return color && color_utils::GetContrastRatio(
                        SkColorSetA(*color, SK_AlphaOPAQUE), foreground) >=
                        color_utils::kMinimumReadableContrastRatio;
  };
  std::optional<SkColor> color = theme_color;
  if (!color || (!is_readable(color) && is_readable(background_color))) {
    color = background_color;
  }
  if (!color) {
    return std::nullopt;
  }
  return color_utils::BlendForMinContrast(SkColorSetA(*color, SK_AlphaOPAQUE),
                                          foreground)
      .color;
}

std::optional<SkColor> GetToolbarLocationBarColor(
    const views::View* location_bar) {
  SidebarHeader* header = GetHeaderStylingToolbarOf(location_bar);
  const ui::ColorProvider* provider = location_bar->GetColorProvider();
  if (!header || !provider) {
    return std::nullopt;
  }
  // On the page's color, a veil of the text's color, which suits any page
  // and needs no new background as pages change.
  if (header->browser()->GetProfile()->GetPrefs()->GetInteger(
          prefs::kToolbarColor) == 1) {
    return SkColorSetA(provider->GetColor(kColorToolbarButtonIcon), 0x1F);
  }
  return ComputeBubbleLook(provider, GetBubbleTint(header->browser())).card;
}

bool ShowsOnlySiteName(content::WebContents* contents) {
  tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  BrowserWindowInterface* browser =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (!browser || !browser->GetProfile()->GetPrefs()->GetBoolean(
                      prefs::kToolbarSiteNameOnly)) {
    return false;
  }
  SidebarHeader* header = SidebarHeader::From(browser);
  return header && header->StylesToolbar();
}

gfx::Rect PlaceToolbarAddress(const views::View* location_bar,
                              views::Textfield* field,
                              int text_width,
                              const gfx::Rect& bounds) {
  gfx::Rect placed = bounds;
  SidebarHeader* header = GetHeaderStylingToolbarOf(location_bar);
  bool centered =
      header && header->browser()->GetProfile()->GetPrefs()->GetBoolean(
                    prefs::kToolbarCenterAddress);
  if (centered) {
    // As much room on both sides of the middle: the buttons take more at the
    // end.
    const int center = location_bar->width() / 2;
    const int half = std::min(center - bounds.x(), bounds.right() - center);
    centered = text_width + field->GetInsets().width() <= 2 * half;
    if (centered) {
      placed = gfx::Rect(center - half, bounds.y(), 2 * half, bounds.height());
    }
  }
  const gfx::HorizontalAlignment alignment =
      centered              ? gfx::ALIGN_CENTER
      : base::i18n::IsRTL() ? gfx::ALIGN_RIGHT
                            : gfx::ALIGN_LEFT;
  if (field->GetHorizontalAlignment() != alignment) {
    field->SetHorizontalAlignment(alignment);
  }
  return placed;
}

std::unique_ptr<views::Background> GetToolbarLocationBarBackground(
    const views::View* location_bar,
    SkColor background_color,
    SkColor border_color) {
  if (!GetHeaderStylingToolbarOf(location_bar)) {
    return nullptr;
  }
  return views::CreateBackgroundFromPainter(
      border_color == SK_ColorTRANSPARENT
          ? views::Painter::CreateSolidRoundRectPainter(
                background_color, kHeaderCornerRadius, gfx::Insets(),
                SkBlendMode::kSrcOver, /*antialias=*/true)
          : views::Painter::CreateRoundRectWith1PxBorderPainter(
                background_color, border_color, kHeaderCornerRadius,
                SkBlendMode::kSrcOver, /*antialias=*/true,
                /*should_border_scale=*/true));
}

int GetToolbarCenterYInWidget(const views::View* toolbar) {
  gfx::Rect bounds = toolbar->bounds();
  if (bounds.IsEmpty()) {
    // Not laid out yet: where it will be, at the card's top.
    bounds = gfx::Rect(gfx::Point(0, GetContentFrameInsets(toolbar).top()),
                       toolbar->GetPreferredSize());
  } else if (toolbar->parent()) {
    bounds = toolbar->parent()->ConvertRectToWidget(bounds);
  }
  return bounds.CenterPoint().y();
}

void SetToolbarLeadingInset(views::View* toolbar, int inset) {
  // Room for caption buttons moved clear of the card's edge, too.
  if (inset > 0) {
    for (const views::View* view = toolbar->parent(); view;
         view = view->parent()) {
      if (views::IsViewClass<BrowserView>(view)) {
        inset += GetCaptionButtonsShift(view);
        break;
      }
    }
  }
  if (toolbar->GetProperty(kToolbarLeadingInsetKey) == inset) {
    return;
  }
  toolbar->SetProperty(kToolbarLeadingInsetKey, inset);
  toolbar->InvalidateLayout();
}

void SetToolbarLayoutX(views::View* toolbar, int x) {
  toolbar->SetProperty(kToolbarLayoutXKey, x);
}

int GetToolbarLeadingInset(const views::View* toolbar) {
  // The expand button where the sidebar's collapse button is.
  if (const auto* view = views::AsViewClass<ToolbarView>(toolbar)) {
    if (SidebarHeader* header = SidebarHeader::From(
            const_cast<ToolbarView*>(view)->browser())) {
      // Shown or not as the toolbar is now, in this same layout.
      header->UpdateToolbarExpandButtonInLayout();
      if (std::optional<int> inset = header->GetToolbarExpandButtonInset()) {
        return *inset;
      }
    }
  }
  return toolbar->GetProperty(kToolbarLeadingInsetKey);
}

bool HasToolbarInCard(const views::View* browser_view) {
  // Upstream's accessors aren't const.
  BrowserView* view = const_cast<BrowserView*>(
      views::AsViewClass<BrowserView>(browser_view));
  SidebarHeader* header =
      view ? SidebarHeader::From(view->browser()) : nullptr;
  return header && header->StylesToolbar() && view->IsToolbarVisible();
}

int GetSidebarHeaderLeadingOutset() {
  return GetSidebarHeaderTrailingOutset();
}

int GetSidebarHeaderTrailingOutset() {
  // The sidebar page's contents are inset by 8 (:host's padding in
  // resources/sidebar/app.css), less than the region's padding.
  constexpr int kSidebarPageInset = 8;
  return std::max(
      0, GetLayoutConstant(LayoutConstant::kVerticalTabStripHorizontalPadding) -
             kSidebarPageInset);
}

std::unique_ptr<VerticalTabStripTopContainer> CreateSidebarHeader(
    tabs::VerticalTabStripStateController* state_controller,
    actions::ActionItem* root_action_item,
    BrowserWindowInterface* browser) {
  return std::make_unique<SidebarHeader>(state_controller, root_action_item,
                                         browser);
}

views::BubbleAnchor GetToolbarBubbleAnchor(const views::BubbleAnchor& anchor) {
  SidebarHeader* header = GetHeaderForToolbarAnchor(anchor);
  return header ? views::BubbleAnchor(header->GetBubbleAnchorView()) : anchor;
}

views::BubbleBorder::Arrow GetToolbarBubbleArrow(
    const views::BubbleAnchor& anchor,
    views::BubbleBorder::Arrow arrow) {
  SidebarHeader* header = GetHeaderForToolbarAnchor(anchor);
  return header ? GetArrowTowardPage(header, views::BubbleBorder::TOP_LEFT)
                : arrow;
}

void AdjustBubbleForSidebar(views::WidgetDelegate* delegate) {
  views::BubbleDialogDelegate* bubble =
      delegate ? delegate->AsBubbleDialogDelegate() : nullptr;
  if (!bubble || !bubble->GetAnchorView()) {
    return;
  }
  const views::BubbleAnchor anchor(bubble->GetAnchorView());
  if (GetHeaderForToolbarAnchor(anchor)) {
    bubble->SetAnchorView(GetToolbarBubbleAnchor(anchor).GetIfView());
  }
  // The extensions and downloads while they're in site info: their bubbles
  // point at site info, where they were opened from.
  if (SidebarHeader* header = GetHeaderContaining(bubble->GetAnchorView());
      header && header->IsInHiddenToolbarActions(bubble->GetAnchorView())) {
    bubble->SetAnchorView(header->GetSiteInfoAnchorView());
  }
  if (!GetHeaderContaining(bubble->GetAnchorView())) {
    return;
  }
  // arrow() is mirrored in RTL, and SetArrow() mirrors it again.
  const views::BubbleBorder::Arrow arrow =
      base::i18n::IsRTL() ? views::BubbleBorder::horizontal_mirror(bubble->arrow())
                          : bubble->arrow();
  // From a sidebar on the right, the page is on the leading side instead.
  const views::BubbleBorder::Arrow leading = GetArrowTowardPage(
      bubble->GetAnchorView(), GetLeadingArrow(arrow));
  if (leading != arrow) {
    bubble->SetArrow(leading);
  }
}

std::optional<bubble_anchor_util::AnchorConfiguration>
GetPageInfoAnchorConfiguration(BrowserWindowInterface* browser) {
  SidebarHeader* header = browser ? SidebarHeader::From(browser) : nullptr;
  return header ? header->GetPageInfoAnchorConfiguration() : std::nullopt;
}

bool FocusToolbarControls(BrowserWindowInterface* browser) {
  SidebarHeader* header = browser ? SidebarHeader::From(browser) : nullptr;
  return header && header->FocusToolbarControls();
}

bool FocusAppMenu(BrowserWindowInterface* browser) {
  SidebarHeader* header = browser ? SidebarHeader::From(browser) : nullptr;
  return header && header->FocusAppMenu();
}

void UpdateContentSettingsIcons(BrowserWindowInterface* browser) {
  if (SidebarHeader* header = browser ? SidebarHeader::From(browser) : nullptr) {
    header->UpdateContentSettingsIcons();
  }
}

bool ShouldHideToolbar(BrowserWindowInterface* browser) {
  SidebarHeader* header = SidebarHeader::From(browser);
  return header && header->HoldsToolbarControls();
}

void AttachToolbar(BrowserWindowInterface* browser, ToolbarView* toolbar) {
  if (SidebarHeader* header = SidebarHeader::From(browser)) {
    header->SetToolbar(toolbar);
  }
}

void DetachToolbar(BrowserWindowInterface* browser) {
  if (SidebarHeader* header = SidebarHeader::From(browser)) {
    header->SetToolbar(nullptr);
  }
}

BEGIN_METADATA(SidebarHeader)
END_METADATA

}  // namespace compass
