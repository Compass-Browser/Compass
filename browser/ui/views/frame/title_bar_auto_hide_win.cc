// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/frame/title_bar_auto_hide_win.h"

#include <algorithm>
#include <array>

#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/time/time.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/view_ids.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "components/prefs/pref_service.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/background.h"
#include "ui/views/event_monitor.h"
#include "ui/views/view.h"
#include "ui/views/window/non_client_view.h"

namespace compass {

namespace {

// How long the pointer stays at the top edge before the buttons show, so
// crossing it on the way out of the window doesn't flash them.
constexpr base::TimeDelta kRevealDelay = base::Milliseconds(100);
// How often, while they show, the pointer is checked, and how many checks
// away from them hide them (the pointer may leave the window without an
// event reaching it).
constexpr base::TimeDelta kPollInterval = base::Milliseconds(150);
constexpr int kPollsBeforeHiding = 3;
constexpr base::TimeDelta kFadeDuration = base::Milliseconds(150);
// The buttons stay while the pointer is this near them.
constexpr int kButtonsSlop = 6;
// The panel's corner toward the page.
constexpr float kPanelCornerRadius = 8.f;

// The panel under the buttons over the page: the frame's color, flush with
// the window's top trailing corner, with its corner toward the page rounded
// and an edge along the page, as the sidebar shown on hover has.
class CaptionPanelBackground : public views::Background {
 public:
  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const ui::ColorProvider* colors = view->GetColorProvider();
    if (!colors) {
      return;
    }
    const bool active =
        !view->GetWidget() || view->GetWidget()->ShouldPaintAsActive();
    const gfx::RectF bounds(view->GetLocalBounds());
    const bool rtl = base::i18n::IsRTL();
    const float r = std::min(kPanelCornerRadius, bounds.height());

    // Upper-left, upper-right, lower-right, lower-left.
    std::array<SkVector, 4> radii{};
    radii[rtl ? 2 : 3] = {r, r};
    SkRRect rrect;
    rrect.setRectRadii(gfx::RectFToSkRect(bounds), radii.data());
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(colors->GetColor(active ? ui::kColorFrameActive
                                          : ui::kColorFrameInactive));
    canvas->sk_canvas()->drawRRect(rrect, fill);

    // The edge along the page: down the side toward it, around the corner
    // and along the bottom, half a pixel in.
    const float inset = 0.5f;
    const float side = rtl ? bounds.right() - inset : bounds.x() + inset;
    const float far = rtl ? bounds.x() : bounds.right();
    const float bottom = bounds.bottom() - inset;
    const float toward = rtl ? -1.f : 1.f;
    SkPathBuilder edge;
    edge.moveTo(side, bounds.y());
    edge.lineTo(side, bottom - r);
    edge.conicTo(side, bottom, side + toward * r, bottom, SK_ScalarRoot2Over2);
    edge.lineTo(far, bottom);
    cc::PaintFlags stroke;
    stroke.setAntiAlias(true);
    stroke.setStyle(cc::PaintFlags::kStroke_Style);
    stroke.setStrokeWidth(1.f);
    stroke.setColor(colors->GetColor(kColorVerticalTabStripShadow));
    canvas->DrawPath(edge.detach(), stroke);
  }
};

}  // namespace

TitleBarAutoHide::TitleBarAutoHide(views::View* region,
                                   BrowserWindowInterface* browser)
    : region_(region), browser_view_(region->parent()), browser_(browser) {
  pref_change_registrar_.Init(browser_->GetProfile()->GetPrefs());
  pref_change_registrar_.Add(
      prefs::kAutoHideTitleBar,
      base::BindRepeating(&TitleBarAutoHide::OnPrefChanged,
                          base::Unretained(this)));
  enabled_pref_ =
      browser_->GetProfile()->GetPrefs()->GetBoolean(prefs::kAutoHideTitleBar);
  view_observation_.Observe(browser_view_);
  if (browser_view_->GetWidget()) {
    AttachToWidget();
  }
}

TitleBarAutoHide::~TitleBarAutoHide() {
  DetachFromWidget();
}

bool TitleBarAutoHide::IsEnabled() const {
  return enabled_pref_ && widget_ && !widget_->IsFullscreen();
}

bool TitleBarAutoHide::AreCaptionButtonsShown() const {
  return !IsEnabled() || revealed_;
}

void TitleBarAutoHide::SetRevealedForTesting(bool revealed) {
  if (revealed) {
    Reveal(/*animate=*/false);
  } else {
    Hide(/*animate=*/false);
  }
}

void TitleBarAutoHide::OnEvent(const ui::Event& event) {
  if (!IsEnabled() || !event_monitor_) {
    return;
  }
  const gfx::Point point = event_monitor_->GetLastMouseLocation();
  if (revealed_) {
    if (IsInRevealZone(point)) {
      polls_outside_ = 0;
    }
    return;
  }
  if (!IsInRevealZone(point)) {
    reveal_timer_.Stop();
    return;
  }
  if (!reveal_timer_.IsRunning()) {
    reveal_timer_.Start(FROM_HERE, kRevealDelay,
                        base::BindOnce(&TitleBarAutoHide::OnRevealTimer,
                                       base::Unretained(this)));
  }
}

void TitleBarAutoHide::OnViewAddedToWidget(views::View* observed_view) {
  if (observed_view->GetWidget() != widget_) {
    DetachFromWidget();
    AttachToWidget();
  }
}

void TitleBarAutoHide::OnViewRemovedFromWidget(views::View* observed_view) {
  DetachFromWidget();
}

void TitleBarAutoHide::OnViewIsDeleting(views::View* observed_view) {
  DetachFromWidget();
  view_observation_.Reset();
  browser_view_ = nullptr;
  region_ = nullptr;
}

void TitleBarAutoHide::OnWidgetDestroying(views::Widget* widget) {
  // The window is going: nothing of it to put back.
  reveal_timer_.Stop();
  poll_timer_.Stop();
  event_monitor_.reset();
  widget_observation_.Reset();
  widget_ = nullptr;
}

void TitleBarAutoHide::OnPrefChanged() {
  enabled_pref_ =
      browser_->GetProfile()->GetPrefs()->GetBoolean(prefs::kAutoHideTitleBar);
  reveal_timer_.Stop();
  poll_timer_.Stop();
  revealed_ = false;
  if (views::View* container = GetCaptionButtonContainer();
      container && container->layer()) {
    container->layer()->GetAnimator()->AbortAllAnimations();
  }
  UpdateFrame();
}

void TitleBarAutoHide::AttachToWidget() {
  views::Widget* widget = browser_view_ ? browser_view_->GetWidget() : nullptr;
  if (!widget || !widget->GetNativeWindow()) {
    return;
  }
  widget_ = widget;
  widget_observation_.Observe(widget);
  event_monitor_ = views::EventMonitor::CreateWindowMonitor(
      this, widget->GetNativeWindow(),
      {ui::EventType::kMouseMoved, ui::EventType::kMouseEntered});
  revealed_ = false;
  UpdateFrame();
}

void TitleBarAutoHide::DetachFromWidget() {
  reveal_timer_.Stop();
  poll_timer_.Stop();
  event_monitor_.reset();
  if (!widget_) {
    return;
  }
  // The window stays, with its own buttons as upstream has them.
  if (views::View* container = GetCaptionButtonContainer()) {
    container->SetBackground(nullptr);
    if (container->layer()) {
      container->layer()->GetAnimator()->AbortAllAnimations();
      container->layer()->SetOpacity(1.f);
    }
  }
  revealed_ = false;
  widget_observation_.Reset();
  widget_ = nullptr;
}

bool TitleBarAutoHide::IsInRevealZone(const gfx::Point& screen_point) const {
  if (!widget_ || !browser_view_ || !browser_view_->GetWidget()) {
    return false;
  }
  if (revealed_) {
    if (views::View* container = GetCaptionButtonContainer();
        container && container->GetVisible()) {
      gfx::Rect buttons = container->GetBoundsInScreen();
      buttons.Outset(kButtonsSlop);
      if (buttons.Contains(screen_point)) {
        return true;
      }
    }
  }
  // The frame's top edge above the page, from the window's top: beside the
  // sidebar, whose own top is the header's.
  const gfx::Rect window = widget_->GetWindowBoundsInScreen();
  const gfx::Rect view = browser_view_->GetBoundsInScreen();
  // At least the collapsed sidebar's width, the frame's hover strip, with a
  // thinner frame.
  gfx::Rect strip(view.x(), window.y(), view.width(),
                  std::max(0, view.y() - window.y()) +
                      std::max(GetContentFrameInset(browser_view_),
                               kCollapsedSidebarWidth));
  if (region_ && region_->GetVisible() && region_->width() > 0) {
    const gfx::Rect sidebar = region_->GetBoundsInScreen();
    if (base::i18n::IsRTL()) {
      strip.SetHorizontalBounds(strip.x(),
                                std::min(strip.right(), sidebar.x()));
    } else {
      strip.SetHorizontalBounds(std::max(strip.x(), sidebar.right()),
                                strip.right());
    }
  }
  return strip.Contains(screen_point);
}

void TitleBarAutoHide::OnRevealTimer() {
  if (IsEnabled() &&
      IsInRevealZone(display::Screen::Get()->GetCursorScreenPoint())) {
    Reveal(/*animate=*/true);
  }
}

void TitleBarAutoHide::OnPollTimer() {
  if (!IsEnabled()) {
    poll_timer_.Stop();
    return;
  }
  if (IsInRevealZone(display::Screen::Get()->GetCursorScreenPoint())) {
    polls_outside_ = 0;
    return;
  }
  if (++polls_outside_ >= kPollsBeforeHiding) {
    Hide(/*animate=*/true);
  }
}

void TitleBarAutoHide::Reveal(bool animate) {
  reveal_timer_.Stop();
  polls_outside_ = 0;
  if (!poll_timer_.IsRunning()) {
    poll_timer_.Start(FROM_HERE, kPollInterval, this,
                      &TitleBarAutoHide::OnPollTimer);
  }
  const bool was_revealed = revealed_;
  revealed_ = true;
  if (!was_revealed) {
    // The frame view lays out the container visible.
    UpdateFrame();
  }
  views::View* container = GetCaptionButtonContainer();
  if (!container || !container->layer()) {
    return;
  }
  ui::Layer* layer = container->layer();
  // A fade-out stops where it is (its end, which would hide them, doesn't
  // come) and turns back.
  layer->GetAnimator()->AbortAllAnimations();
  if (!animate) {
    layer->SetOpacity(1.f);
    return;
  }
  views::AnimationBuilder()
      .SetPreemptionStrategy(
          ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
      .Once()
      .SetDuration(kFadeDuration)
      .SetOpacity(layer, 1.f, gfx::Tween::EASE_OUT);
}

void TitleBarAutoHide::Hide(bool animate) {
  reveal_timer_.Stop();
  poll_timer_.Stop();
  if (!revealed_) {
    return;
  }
  views::View* container = GetCaptionButtonContainer();
  if (!animate || !container || !container->layer()) {
    OnHidden();
    return;
  }
  views::AnimationBuilder()
      .SetPreemptionStrategy(
          ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
      .OnEnded(base::BindOnce(&TitleBarAutoHide::OnHidden,
                              weak_factory_.GetWeakPtr()))
      .Once()
      .SetDuration(kFadeDuration)
      .SetOpacity(container->layer(), 0.f, gfx::Tween::EASE_IN);
}

void TitleBarAutoHide::OnHidden() {
  if (!revealed_) {
    return;
  }
  revealed_ = false;
  UpdateFrame();
}

views::View* TitleBarAutoHide::GetCaptionButtonContainer() const {
  if (!widget_ || !widget_->non_client_view() ||
      !widget_->non_client_view()->frame_view()) {
    return nullptr;
  }
  views::View* close = widget_->non_client_view()->frame_view()->GetViewByID(
      VIEW_ID_CLOSE_BUTTON);
  return close ? close->parent() : nullptr;
}

void TitleBarAutoHide::UpdateContainer() {
  views::View* container = GetCaptionButtonContainer();
  if (!container) {
    return;
  }
  if (enabled_pref_ != !!container->GetBackground()) {
    container->SetBackground(
        enabled_pref_ ? std::make_unique<CaptionPanelBackground>() : nullptr);
    container->SchedulePaint();
  }
  // Hidden, they're clear too, so they don't show for a frame before the
  // layout hides them; shown, the fade sets their opacity.
  ui::Layer* layer = container->layer();
  if (!layer || layer->GetAnimator()->is_animating()) {
    return;
  }
  if (!enabled_pref_) {
    layer->SetOpacity(1.f);
  } else if (!revealed_) {
    layer->SetOpacity(0.f);
  }
}

void TitleBarAutoHide::UpdateFrame() {
  if (!widget_) {
    return;
  }
  UpdateContainer();
  if (views::NonClientView* non_client = widget_->non_client_view()) {
    non_client->InvalidateLayout();
    if (non_client->frame_view()) {
      non_client->frame_view()->InvalidateLayout();
    }
  }
  if (browser_view_) {
    browser_view_->InvalidateLayout();
  }
}

}  // namespace compass
