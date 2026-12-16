// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/page_info_look/page_info_look.h"

#include <algorithm>
#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/controls/rich_controls_container_view.h"
#include "chrome/browser/ui/views/controls/hover_button.h"
#include "chrome/browser/ui/views/controls/rich_hover_button.h"
#include "chrome/browser/ui/views/extensions/extensions_menu_button.h"
#include "compass/browser/ui/views/bubble_look.h"
#include "compass/browser/ui/views/corner_radius.h"
#include "compass/browser/ui/views/site_actions/site_actions_view.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_variant.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/separator.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_utils.h"

namespace compass {

namespace {

// The downloads bubble's (downloads_library_view.cc): cards 12 pixels in
// from the bubble's edges, 12-pixel corners.
constexpr int kCardInset = 12;
constexpr int kCardRadius = radius::kMd;
constexpr int kCardGap = 8;
// A row's padding, the same on every side (upstream's is 10 above and below,
// 20 at the sides): a card of one row looks as tall around its icon as it is
// wide. Rows have no card padding around them, so a row's hover fills a card
// of one row; the card's rounded layer clips it to its corners.
constexpr int kRowPadding = 14;
// The width upstream's RichHoverButton gives its trailing icon.
constexpr int kActionIconSize = 16;
// The extensions menu's list: its headings' margin, beside and above them,
// in line with the rows' icons; as a row's padding in page info.
constexpr int kTextMargin = kRowPadding;
// Its rows, inset in the card, with rounded hovers.
constexpr int kRowInset = 6;
constexpr int kRowHoverRadius = radius::kSm;

// Restyles the bubble's pages as they come, and their sections as their
// rows come and go. Deletes itself with the bubble.
//
// Page info: |pages| holds its pages, each a header then sections. The
// extensions menu: no pages, the bubble's own children are the sections.
class PageInfoLook : public views::ViewObserver {
 public:
  PageInfoLook(views::BubbleDialogDelegateView* bubble,
               views::View* pages,
               std::optional<SkColor> tint)
      : bubble_(bubble), pages_(pages), tint_(tint) {
    observation_.AddObservation(bubble_);
    if (pages_) {
      observation_.AddObservation(pages_);
    }
    Restyle();
  }
  PageInfoLook(const PageInfoLook&) = delete;
  PageInfoLook& operator=(const PageInfoLook&) = delete;
  ~PageInfoLook() override = default;

  // views::ViewObserver:
  void OnViewThemeChanged(views::View* view) override {
    if (view == bubble_) {
      Restyle();
    }
  }

  void OnChildViewAdded(views::View* observed, views::View* child) override {
    if (!pages_ && observed == bubble_) {
      // The extensions menu fills itself once the extensions are known.
      StyleSections(bubble_, 0);
    } else if (observed == pages_) {
      // A page switched to: its sections are added before it is.
      StylePage(child);
    } else {
      StyleSection(observed);
    }
    Resize();
  }

  void OnChildViewRemoved(views::View* observed, views::View* child) override {
    if (observed != pages_ && observed != bubble_) {
      StyleSection(observed);
      Resize();
    }
  }

  void OnViewIsDeleting(views::View* view) override {
    if (view == bubble_) {
      delete this;
      return;
    }
    observation_.RemoveObservation(view);
    if (view == pages_) {
      pages_ = nullptr;
    }
  }

 private:
  // Everything, as after a change of theme.
  void Restyle() {
    if (!bubble_ || !bubble_->GetColorProvider()) {
      return;
    }
    look_ = ComputeBubbleLook(bubble_->GetColorProvider(), tint_);
    bubble_->SetBackgroundColor(ui::ColorVariant(look_->background));
    if (pages_) {
      for (views::View* page : pages_->children()) {
        StylePage(page);
      }
    } else {
      StyleSections(bubble_, 0);
    }
    Resize();
  }

  // The cards' margins and padding make the bubble taller than it was sized
  // for: the theme comes once it has its widget, and upstream sizes it
  // again only when its anchor moves (which a sidebar opening for it does,
  // the toolbar's site button doesn't), so its last row was cut off.
  void Resize() {
    if (bubble_ && bubble_->GetWidget()) {
      bubble_->SizeToContents();
    }
  }

  // A page is its header, then its sections: the main page's (the
  // connection, the permissions, the site's settings and switches, Site
  // settings), or a sub-page's content.
  void StylePage(views::View* page) { StyleSections(page, 1); }

  // |parent|'s children from |first| on are sections; separators between
  // them go, the gaps between cards are enough.
  void StyleSections(views::View* parent, size_t first) {
    const auto& children = parent->children();
    for (size_t i = first; i < children.size(); ++i) {
      if (views::IsViewClass<views::Separator>(children[i])) {
        children[i]->SetVisible(false);
        continue;
      }
      // Its tiles are cards of their own.
      if (views::IsViewClass<SiteActionsView>(children[i])) {
        continue;
      }
      if (!observation_.IsObservingSource(children[i])) {
        observation_.AddObservation(children[i]);
      }
      StyleSection(children[i]);
    }
  }

  void StyleSection(views::View* section) {
    if (!look_) {
      return;
    }
    // Upstream's separators between sections are the gaps between cards
    // now; those deeper inside a section stay.
    bool has_rows = false;
    for (views::View* child : section->children()) {
      if (views::IsViewClass<views::Separator>(child)) {
        child->SetVisible(false);
      } else {
        has_rows |= child->GetVisible();
      }
    }
    StyleDescendants(section);
    StyleMenuButton(section);

    if (!has_rows) {
      // Nothing yet, only separators, or rows not shown yet: no card.
      ClearCard(section);
      return;
    }
    section->SetProperty(views::kMarginsKey,
                         gfx::Insets::TLBR(0, kCardInset, kCardGap, kCardInset));
    section->SetBackground(views::CreateRoundedRectBackground(
        ui::ColorVariant(look_->card), kCardRadius));
    // Its rows' hover backgrounds stay inside its corners.
    if (!section->layer()) {
      section->SetPaintToLayer();
      section->layer()->SetFillsBoundsOpaquely(false);
    }
    section->layer()->SetRoundedCornerRadius(
        gfx::RoundedCornersF(kCardRadius));
    section->layer()->SetMasksToBounds(true);
    section->InvalidateLayout();
  }

  void ClearCard(views::View* section) {
    section->ClearProperty(views::kMarginsKey);
    section->SetBackground(nullptr);
  }

  void StyleDescendants(views::View* view) {
    // Rows: buttons (the connection, cookies, Site settings) and switch rows
    // (permissions, the ad blocker, development and dark mode).
    if (auto* button = views::AsViewClass<RichHoverButton>(view)) {
      if (view->GetInsets() != gfx::Insets(kRowPadding)) {
        view->SetBorder(views::CreateEmptyBorder(kRowPadding));
      }
      // Upstream lays the trailing icon (the arrow, "open in new") out 16
      // wide but draws it at the page's icon size, 20: Material's icons have
      // room around them, Solar's reach the edges, and were cut off.
      const ui::ImageModel action = button->GetActionIcon();
      if (action.IsVectorIcon() &&
          action.GetVectorIcon().icon_size() > kActionIconSize) {
        const ui::VectorIconModel icon = action.GetVectorIcon();
        button->SetActionIcon(ui::ImageModel::FromVectorIcon(
            *icon.vector_icon(), icon.color(), kActionIconSize));
      }
    } else if (auto* row = views::AsViewClass<RichControlsContainerView>(view)) {
      row->SetInteriorMargin(gfx::Insets(kRowPadding));
    }
    if (auto* scroll = views::AsViewClass<views::ScrollView>(view)) {
      StyleScroller(scroll);
    }
    for (views::View* child : view->children()) {
      StyleDescendants(child);
    }
  }

  // The extensions menu's "Manage extensions", a card of one row: the same
  // padding on every side, as page info's rows.
  void StyleMenuButton(views::View* section) {
    if (pages_ || !views::IsViewClass<HoverButton>(section)) {
      return;
    }
    if (section->GetInsets() != gfx::Insets(kRowPadding)) {
      section->SetBorder(views::CreateEmptyBorder(kRowPadding));
    }
  }

  void StyleScroller(views::ScrollView* scroll) {
    // Scrolling contents paint on an opaque layer: the card's color, as it
    // shows over the bubble (the card's own is translucent, and would show
    // over nothing, near black).
    scroll->SetBackgroundColor(ui::ColorVariant(
        color_utils::GetResultingPaintColor(look_->card, look_->background)));
    views::View* contents = scroll->contents();
    if (pages_ || !contents) {
      return;
    }
    // The extensions menu's list: upstream's side margin goes, so a row's
    // hover spans the card (clipped to its corners); the sections' headings
    // and descriptions keep a margin of their own, in line with the rows'
    // icons.
    // The same room above the first heading as beside it (each heading has
    // upstream's room above it already), and below the last row as beside
    // the rows.
    int heading_top = 0;
    if (!contents->children().empty() &&
        !contents->children().front()->children().empty()) {
      heading_top =
          contents->children().front()->children().front()->GetInsets().top();
    }
    const gfx::Insets list_insets = gfx::Insets::TLBR(
        std::max(0, kTextMargin - heading_top), 0, kRowInset, 0);
    if (contents->GetInsets() != list_insets) {
      contents->SetBorder(views::CreateEmptyBorder(list_insets));
    }
    for (views::View* section : contents->children()) {
      for (views::View* child : section->children()) {
        if (views::IsViewClass<views::Label>(child)) {
          const gfx::Insets insets = child->GetInsets();
          const gfx::Insets wanted = gfx::Insets::TLBR(
              insets.top(), kTextMargin, insets.bottom(), kTextMargin);
          if (insets != wanted) {
            child->SetBorder(views::CreateEmptyBorder(wanted));
          }
          continue;
        }
        // The rows: inset in the card, their buttons' hovers rounded, the
        // extension's own button padded so its icon lines up with the text.
        const gfx::Insets rows_insets = gfx::Insets::VH(0, kRowInset);
        if (child->GetInsets() != rows_insets) {
          child->SetBorder(views::CreateEmptyBorder(rows_insets));
        }
        for (views::View* row : child->children()) {
          for (views::View* view : row->children()) {
            auto* button = views::AsViewClass<HoverButton>(view);
            if (!button) {
              continue;
            }
            views::InstallRoundRectHighlightPathGenerator(
                button, gfx::Insets(), kRowHoverRadius);
            if (views::IsViewClass<ExtensionsMenuButton>(button)) {
              const gfx::Insets insets = button->GetInsets();
              const int side = kTextMargin - kRowInset;
              if (insets.left() != side) {
                button->SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(
                    insets.top(), side, insets.bottom(), side)));
              }
            }
          }
        }
      }
    }
  }

  raw_ptr<views::BubbleDialogDelegateView> bubble_;
  raw_ptr<views::View> pages_;
  const std::optional<SkColor> tint_;
  std::optional<BubbleLook> look_;
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      observation_{this};
};

}  // namespace

void InstallPageInfoLook(views::BubbleDialogDelegateView* bubble,
                         views::View* pages,
                         content::WebContents* contents) {
  BrowserWindowInterface* browser = nullptr;
  if (tabs::TabInterface* tab =
          contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                   : nullptr) {
    browser = tab->GetBrowserWindowInterface();
  }
  // Deletes itself with the bubble.
  new PageInfoLook(bubble, pages, GetBubbleTint(browser));
}

void InstallExtensionsMenuLook(views::BubbleDialogDelegateView* bubble,
                               BrowserWindowInterface* browser) {
  // The first card a gap below the title, as page info's under its header.
  bubble->set_margins(gfx::Insets::TLBR(kCardGap, 0, kCardInset - kCardGap, 0));
  // Deletes itself with the bubble.
  new PageInfoLook(bubble, nullptr, GetBubbleTint(browser));
}

}  // namespace compass
