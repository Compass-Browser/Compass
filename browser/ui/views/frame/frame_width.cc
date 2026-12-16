// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/frame/frame_width.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/numerics/safe_conversions.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "components/prefs/pref_service.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/event_monitor.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace compass {

namespace {

// The browser view |view| is in, or is.
const BrowserView* FindBrowserView(const views::View* view) {
  for (; view; view = view->parent()) {
    // Only read from.
    if (const auto* browser_view =
            views::AsViewClass<BrowserView>(const_cast<views::View*>(view))) {
      return browser_view;
    }
  }
  return nullptr;
}

}  // namespace

int GetContentFrameInset(const views::View* view) {
  const BrowserView* browser_view = FindBrowserView(view);
  if (!browser_view || !browser_view->browser()) {
    return kDefaultContentFrameInset;
  }
  const PrefService* prefs = browser_view->browser()->GetProfile()->GetPrefs();
  const views::Widget* widget = browser_view->GetWidget();
  if (widget && widget->IsFullscreen() &&
      prefs->GetBoolean(prefs::kNoFrameInFullScreen)) {
    return 0;
  }
  return SanitizeContentFrameInset(prefs->GetInteger(prefs::kFrameWidth));
}

float GetContentCornerRadius(const views::View* view) {
  const int inset = GetContentFrameInset(view);
  // With no frame, square: the window's own corners round the page where it
  // meets them. A rounded card there showed the frame's color in a crescent
  // along macOS's continuous window corners, which no circular radius
  // matches.
  if (inset == 0) {
    return 0.f;
  }
#if BUILDFLAG(IS_MAC)
  // Concentric with the window's corners, which the default frame and
  // radius are.
  constexpr float kWindowCornerRadius =
      kDefaultContentFrameInset + kContentCornerRadius;
  return kWindowCornerRadius - inset;
#else
  return kContentCornerRadius;
#endif
}

gfx::Insets GetContentFrameInsets(const views::View* browser_view,
                                  int trailing_caption_height) {
  const int inset = GetContentFrameInset(browser_view);
  return gfx::Insets::TLBR(std::max(trailing_caption_height, inset), 0, inset,
                           inset);
}

int GetContentFrameLeadingInset(const views::View* browser_view,
                                int sidebar_width) {
  const int inset = GetContentFrameInset(browser_view);
  // Collapsed (or less, hidden), the frame's leading edge is as wide as the
  // others. A wider frame's card stays that far in until the sidebar opens
  // past it, then is right beside it.
  if (sidebar_width <= kCollapsedSidebarWidth) {
    return inset - sidebar_width;
  }
  if (inset >= kCollapsedSidebarWidth) {
    return std::max(0, inset - sidebar_width);
  }
  // A thinner frame's card overlaps the collapsed sidebar: as the sidebar
  // opens, the overlap shrinks with it, to none once it's open, so the card's
  // edge moves at one pace through the whole slide, with no jump at its end
  // or start.
  const BrowserView* view = FindBrowserView(browser_view);
  const tabs::VerticalTabStripStateController* controller =
      view && view->browser()
          ? tabs::VerticalTabStripStateController::From(view->browser())
          : nullptr;
  const int expanded = controller ? controller->GetUncollapsedWidth() : 0;
  if (sidebar_width >= expanded || expanded <= kCollapsedSidebarWidth) {
    return 0;
  }
  const int overlap = kCollapsedSidebarWidth - inset;
  return -base::ClampRound(static_cast<float>(overlap) *
                           (expanded - sidebar_width) /
                           (expanded - kCollapsedSidebarWidth));
}

FrameWidth::FrameWidth(views::View* region,
                       BrowserWindowInterface* browser,
                       base::RepeatingClosure on_changed)
    : region_(region),
      browser_view_(region->parent()),
      on_changed_(std::move(on_changed)) {
  pref_change_registrar_.Init(browser->GetProfile()->GetPrefs());
  pref_change_registrar_.Add(
      prefs::kFrameWidth,
      base::BindRepeating(&FrameWidth::OnPrefChanged, base::Unretained(this)));
  pref_change_registrar_.Add(
      prefs::kNoFrameInFullScreen,
      base::BindRepeating(&FrameWidth::OnPrefChanged, base::Unretained(this)));
  view_observation_.Observe(browser_view_);
  inset_ = GetContentFrameInset(browser_view_);
  UpdateEventMonitor();
}

FrameWidth::~FrameWidth() = default;

void FrameWidth::OnEvent(const ui::Event& event) {
  // Only collapsed and not shown on hover: then the region is laid out this
  // narrow.
  if (!event_monitor_ || !region_ || !region_->GetVisible() ||
      region_->width() == 0 || region_->width() > kCollapsedSidebarWidth) {
    return;
  }
  gfx::Point point = event_monitor_->GetLastMouseLocation();
  views::View::ConvertPointFromScreen(region_, &point);
  if (!region_->HitTestPoint(point)) {
    return;
  }
  // As a move over the region itself: it checks where the pointer is, and
  // shows the sidebar if it stays (upstream's expand on hover).
  const ui::MouseEvent move(ui::EventType::kMouseMoved, point, point,
                            ui::EventTimeForNow(), ui::EF_NONE, ui::EF_NONE);
  region_->OnMouseMoved(move);
}

void FrameWidth::OnViewAddedToWidget(views::View* observed_view) {
  UpdateEventMonitor();
}

void FrameWidth::OnViewBoundsChanged(views::View* observed_view) {
  // Into or out of full screen, where the frame can be another width
  // (kNoFrameInFullScreen): the window's size changes with it.
  if (browser_view_ && GetContentFrameInset(browser_view_) != inset_) {
    OnPrefChanged();
  }
}

void FrameWidth::OnViewRemovedFromWidget(views::View* observed_view) {
  event_monitor_.reset();
}

void FrameWidth::OnViewIsDeleting(views::View* observed_view) {
  event_monitor_.reset();
  view_observation_.Reset();
  browser_view_ = nullptr;
  region_ = nullptr;
}

void FrameWidth::OnPrefChanged() {
  if (!browser_view_) {
    return;
  }
  inset_ = GetContentFrameInset(browser_view_);
  UpdateEventMonitor();
  // Upstream's layout insets the card (patches/).
  browser_view_->InvalidateLayout();
  browser_view_->SchedulePaint();
  on_changed_.Run();
}

void FrameWidth::UpdateEventMonitor() {
  views::Widget* widget = browser_view_ ? browser_view_->GetWidget() : nullptr;
  if (!widget || !widget->GetNativeWindow() ||
      GetContentFrameInset(browser_view_) >= kCollapsedSidebarWidth) {
    event_monitor_.reset();
    return;
  }
  // The monitor watches the window it was made for: a profile switch brings
  // the browser view to another one.
  event_monitor_ = views::EventMonitor::CreateWindowMonitor(
      this, widget->GetNativeWindow(),
      {ui::EventType::kMouseMoved, ui::EventType::kMouseEntered});
}

}  // namespace compass
