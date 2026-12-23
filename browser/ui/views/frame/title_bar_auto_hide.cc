// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/frame/title_bar_auto_hide.h"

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
#include "compass/browser/ui/views/corner_radius.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/ui/views/frame/window_frame.h"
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

#if BUILDFLAG(IS_LINUX)
#include "ui/views/window/window_button_order_provider.h"
#endif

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
constexpr float kPanelCornerRadius = radius::kSm;
#if BUILDFLAG(IS_LINUX)
// The panel's room beside the buttons, toward the page.
constexpr int kPanelPadding = 4;
#endif

// The panel under the buttons over the page: the frame's color, flush with
// the window's top corner where they are, with its corner toward the page rounded
// and an edge along the page, as the sidebar shown on hover has.
class CaptionPanelBackground : public views::Background {
 public:
  explicit CaptionPanelBackground(bool page_on_left)
      : page_on_left_(page_on_left) {}

  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const ui::ColorProvider* colors = view->GetColorProvider();
    if (!colors) {
      return;
    }
    const bool active =
        !view->GetWidget() || view->GetWidget()->ShouldPaintAsActive();
    const gfx::RectF bounds(view->GetLocalBounds());
    // The page's side: the corner and the edge toward it.
    const bool rtl = !page_on_left_;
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
    const float far_x = rtl ? bounds.x() : bounds.right();
    const float bottom = bounds.bottom() - inset;
    const float toward = rtl ? -1.f : 1.f;
    SkPathBuilder edge;
    edge.moveTo(side, bounds.y());
    edge.lineTo(side, bottom - r);
    edge.conicTo(side, bottom, side + toward * r, bottom, SK_ScalarRoot2Over2);
    edge.lineTo(far_x, bottom);
    cc::PaintFlags stroke;
    stroke.setAntiAlias(true);
    stroke.setStyle(cc::PaintFlags::kStroke_Style);
    stroke.setStrokeWidth(1.f);
    stroke.setColor(colors->GetColor(kColorVerticalTabStripShadow));
    canvas->DrawPath(edge.detach(), stroke);
  }

 private:
  const bool page_on_left_;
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
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  auto panel = std::make_unique<views::View>();
  panel->SetPaintToLayer();
  panel->layer()->SetFillsBoundsOpaquely(false);
#if BUILDFLAG(IS_MAC)
  // Over the page, which is to its right. It takes no events: the page's
  // top drags the window there anyway (IsOnWindowFrame()).
  panel->SetBackground(
      std::make_unique<CaptionPanelBackground>(/*page_on_left=*/false));
  panel->SetCanProcessEventsWithinSubtree(false);
#endif
  panel->SetVisible(false);
  panel_ = browser_view_->AddChildView(std::move(panel));
#endif
  if (browser_view_->GetWidget()) {
    AttachToWidget();
  }
}

TitleBarAutoHide::~TitleBarAutoHide() {
  DetachFromWidget();
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  if (panel_ && browser_view_) {
    views::View* panel = panel_;
    panel_ = nullptr;
    browser_view_->RemoveChildViewT(panel);
  }
#endif
}

bool TitleBarAutoHide::IsEnabled() const {
  if (!enabled_pref_ || !widget_ || widget_->IsFullscreen()) {
    return false;
  }
#if BUILDFLAG(IS_MAC)
  // The traffic lights are over the card only with the sidebar on the right
  // (BrowserViewLayoutDelegateImpl::GetBrowserLayoutParams(), patch);
  // otherwise they're in the sidebar or the toolbar.
  return region_ && browser_view_ && IsSidebarOnOtherSide(region_) &&
         !HasToolbarInCard(browser_view_);
#else
  return true;
#endif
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

#if BUILDFLAG(IS_LINUX)
// The window's size: the buttons moved with its edge.
void TitleBarAutoHide::OnViewBoundsChanged(views::View* observed_view) {
  UpdateContainer();
}
#endif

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
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  // Deleted with it.
  panel_ = nullptr;
#endif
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
  if (views::View* view = GetFadeView(); view && view->layer()) {
    view->layer()->GetAnimator()->AbortAllAnimations();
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
#if BUILDFLAG(IS_WIN)
  if (views::View* container = GetCaptionButtonContainer()) {
    container->SetBackground(nullptr);
    if (container->layer()) {
      container->layer()->GetAnimator()->AbortAllAnimations();
      container->layer()->SetOpacity(1.f);
    }
  }
#elif BUILDFLAG(IS_LINUX)
  SetUpButtons(false);
  if (panel_) {
    panel_->layer()->GetAnimator()->AbortAllAnimations();
    panel_->SetVisible(false);
  }
#else
  if (panel_) {
    panel_->layer()->GetAnimator()->AbortAllAnimations();
    panel_->SetVisible(false);
  }
  if (hid_caption_buttons_) {
    hid_caption_buttons_ = false;
    SetCaptionButtonsOpacity(widget_, 1.f);
  }
#endif
  revealed_ = false;
  widget_observation_.Reset();
  widget_ = nullptr;
}

bool TitleBarAutoHide::IsInRevealZone(const gfx::Point& screen_point) const {
  if (!widget_ || !browser_view_ || !browser_view_->GetWidget()) {
    return false;
  }
  if (revealed_) {
    if (views::View* container = GetFadeView();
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
#if BUILDFLAG(IS_LINUX)
  // Not the window's shadow, which is part of its bounds.
  const int top = std::max(window.y(), view.y() - kCollapsedSidebarWidth);
#else
  const int top = window.y();
#endif
  gfx::Rect strip(view.x(), top, view.width(),
                  std::max(0, view.y() - top) +
                      std::max(GetContentFrameInset(browser_view_),
                               kCollapsedSidebarWidth));
  if (region_ && region_->GetVisible() && region_->width() > 0) {
    const gfx::Rect sidebar = region_->GetBoundsInScreen();
    // The sidebar at the window's right (RTL, or on the other side).
    if (sidebar.CenterPoint().x() > strip.CenterPoint().x()) {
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
#if BUILDFLAG(IS_MAC)
  if (widget_) {
    FadeCaptionButtons(widget_, 1.f,
                       animate ? kFadeDuration : base::TimeDelta());
  }
#endif
  views::View* container = GetFadeView();
  if (!container || !container->layer()) {
    return;
  }
  for (ui::Layer* layer : GetFadeLayers()) {
    // A fade-out stops where it is (its end, which would hide them, doesn't
    // come) and turns back.
    layer->GetAnimator()->AbortAllAnimations();
    if (!animate) {
      layer->SetOpacity(1.f);
      continue;
    }
    views::AnimationBuilder()
        .SetPreemptionStrategy(
            ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
        .Once()
        .SetDuration(kFadeDuration)
        .SetOpacity(layer, 1.f, gfx::Tween::EASE_OUT);
  }
}

void TitleBarAutoHide::Hide(bool animate) {
  reveal_timer_.Stop();
  poll_timer_.Stop();
  if (!revealed_) {
    return;
  }
  views::View* container = GetFadeView();
  if (!animate || !container || !container->layer()) {
    OnHidden();
    return;
  }
#if BUILDFLAG(IS_MAC)
  if (widget_) {
    FadeCaptionButtons(widget_, 0.f, kFadeDuration);
  }
#endif
  // The buttons with their panel, whose end counts for all.
  for (ui::Layer* layer : GetFadeLayers()) {
    if (layer != container->layer()) {
      views::AnimationBuilder()
          .SetPreemptionStrategy(
              ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
          .Once()
          .SetDuration(kFadeDuration)
          .SetOpacity(layer, 0.f, gfx::Tween::EASE_IN);
    }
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

views::View* TitleBarAutoHide::GetFadeView() const {
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  return panel_;
#else
  return GetCaptionButtonContainer();
#endif
}

std::vector<ui::Layer*> TitleBarAutoHide::GetFadeLayers() const {
  std::vector<ui::Layer*> layers;
  if (views::View* view = GetFadeView(); view && view->layer()) {
    layers.push_back(view->layer());
  }
#if BUILDFLAG(IS_LINUX)
  for (views::View* button : GetPageSideButtons()) {
    if (button->layer()) {
      layers.push_back(button->layer());
    }
  }
#endif
  return layers;
}

void TitleBarAutoHide::UpdateContainer() {
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  UpdatePanel();
#else
  views::View* container = GetCaptionButtonContainer();
  if (!container) {
    return;
  }
  if (enabled_pref_ != !!container->GetBackground()) {
    container->SetBackground(
        enabled_pref_ ? std::make_unique<CaptionPanelBackground>(
                            /*page_on_left=*/!base::i18n::IsRTL())
                      : nullptr);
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
#endif
}

#if BUILDFLAG(IS_LINUX)
std::vector<views::View*> TitleBarAutoHide::GetPageSideButtons() const {
  std::vector<views::View*> buttons;
  if (!region_ || !widget_ || !widget_->non_client_view() ||
      !widget_->non_client_view()->frame_view()) {
    return buttons;
  }
  views::FrameView* frame_view = widget_->non_client_view()->frame_view();
  const auto* order = views::WindowButtonOrderProvider::GetInstance();
  auto add = [&](int id) {
    if (views::View* button = frame_view->GetViewByID(id)) {
      buttons.push_back(button);
    }
  };
  for (views::FrameButton button : IsSidebarOnOtherSide(region_)
                                       ? order->leading_buttons()
                                       : order->trailing_buttons()) {
    switch (button) {
      case views::FrameButton::kMinimize:
        add(VIEW_ID_MINIMIZE_BUTTON);
        break;
      case views::FrameButton::kMaximize:
        add(VIEW_ID_MAXIMIZE_BUTTON);
        add(VIEW_ID_RESTORE_BUTTON);
        break;
      case views::FrameButton::kClose:
        add(VIEW_ID_CLOSE_BUTTON);
        break;
    }
  }
  return buttons;
}

void TitleBarAutoHide::SetUpButtons(bool enabled) {
  if (!widget_ || !widget_->non_client_view() ||
      !widget_->non_client_view()->frame_view()) {
    return;
  }
  views::FrameView* frame_view = widget_->non_client_view()->frame_view();
  const std::vector<views::View*> page_side =
      enabled ? GetPageSideButtons() : std::vector<views::View*>();
  // All of them: the sidebar may have changed sides, or the desktop the
  // buttons' places.
  for (int id : {VIEW_ID_MINIMIZE_BUTTON, VIEW_ID_MAXIMIZE_BUTTON,
                 VIEW_ID_RESTORE_BUTTON, VIEW_ID_CLOSE_BUTTON}) {
    views::View* button = frame_view->GetViewByID(id);
    if (!button) {
      continue;
    }
    const bool hides = std::ranges::contains(page_side, button);
    if (hides && !button->layer()) {
      // Over the page, which has its own layer.
      button->SetPaintToLayer();
      button->layer()->SetFillsBoundsOpaquely(false);
    } else if (!hides && button->layer()) {
      button->DestroyLayer();
      button->SetCanProcessEventsWithinSubtree(true);
    }
  }
}

void TitleBarAutoHide::UpdatePanel() {
  if (!panel_ || !widget_) {
    return;
  }
  const bool enabled = IsEnabled();
  SetUpButtons(enabled);
  if (!enabled) {
    reveal_timer_.Stop();
    poll_timer_.Stop();
    revealed_ = false;
    panel_->layer()->GetAnimator()->AbortAllAnimations();
    panel_->SetVisible(false);
    return;
  }
  // From the window's top corner on the page's side to a little past the
  // buttons, which are the frame view's. On the screen, so mirroring (the
  // browser view's with the sidebar on the other side, and in right-to-left
  // languages) doesn't matter.
  const bool page_on_left = IsSidebarOnOtherSide(region_) == base::i18n::IsRTL();
  const gfx::Rect client = browser_view_->GetBoundsInScreen();
  gfx::Rect buttons;
  for (views::View* button : GetPageSideButtons()) {
    button->SetCanProcessEventsWithinSubtree(revealed_);
    if (button->GetVisible()) {
      buttons.Union(button->GetBoundsInScreen());
    }
  }
  gfx::Rect bounds;
  if (!buttons.IsEmpty()) {
    const int left = page_on_left ? buttons.x() - kPanelPadding : client.x();
    const int right =
        page_on_left ? client.right() : buttons.right() + kPanelPadding;
    bounds = views::View::ConvertRectFromScreen(
        browser_view_,
        gfx::Rect(left, client.y(), std::max(0, right - left),
                  std::max(0, buttons.bottom() - client.y())));
    bounds = browser_view_->GetMirroredRect(bounds);
  }
  panel_->SetBoundsRect(bounds);
  panel_->SetVisible(revealed_ && !bounds.IsEmpty());
  if (!panel_->GetBackground() || panel_page_on_left_ != page_on_left) {
    panel_page_on_left_ = page_on_left;
    panel_->SetBackground(
        std::make_unique<CaptionPanelBackground>(page_on_left));
  }
  if (!revealed_) {
    for (ui::Layer* layer : GetFadeLayers()) {
      if (!layer->GetAnimator()->is_animating()) {
        layer->SetOpacity(0.f);
      }
    }
  }
}
#endif

#if BUILDFLAG(IS_MAC)
void TitleBarAutoHide::UpdatePanel() {
  if (!panel_ || !widget_) {
    return;
  }
  ui::Layer* layer = panel_->layer();
  if (!IsEnabled()) {
    // The sidebar went back to the left, the toolbar shows, or the window
    // is fullscreen: the WindowFrame shows the traffic lights again.
    reveal_timer_.Stop();
    poll_timer_.Stop();
    revealed_ = false;
    layer->GetAnimator()->AbortAllAnimations();
    panel_->SetVisible(false);
    if (hid_caption_buttons_) {
      hid_caption_buttons_ = false;
      if (WindowFrame* frame = WindowFrame::FromRegion(region_)) {
        frame->ResetCaptionButtonsOpacity();
      }
    }
    return;
  }
  // From the window's top left corner to as far past the traffic lights as
  // they're in from it.
  const gfx::Rect buttons = GetCaptionButtonsBounds(widget_);
  if (!buttons.IsEmpty()) {
    gfx::Point origin;
    views::View::ConvertPointToWidget(browser_view_, &origin);
    const gfx::Rect visual(
        0, 0, std::max(0, buttons.right() + buttons.x() - origin.x()),
        std::max(0, buttons.bottom() + buttons.y() - origin.y()));
    panel_->SetBoundsRect(browser_view_->GetMirroredRect(visual));
  }
  panel_->SetVisible(revealed_);
  if (!revealed_ && !layer->GetAnimator()->is_animating()) {
    layer->SetOpacity(0.f);
    hid_caption_buttons_ = true;
    SetCaptionButtonsOpacity(widget_, 0.f);
  }
}
#endif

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
