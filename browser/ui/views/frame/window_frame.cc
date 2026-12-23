// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/frame/window_frame.h"

#include <algorithm>
#include <memory>

#include "base/check.h"
#include "base/functional/bind.h"
#include "build/build_config.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "compass/browser/ui/views/find_bar/find_bar.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/ui/views/frame/frame_width.h"
#include "compass/browser/ui/views/frame/load_bar.h"
#include "compass/browser/ui/views/frame/sidebar_side.h"
#include "compass/browser/ui/views/frame/space_fade.h"
#include "compass/browser/ui/views/sidebar/sidebar_header.h"
#include "compass/browser/ui/views/sidebar/sidebar_tint.h"
#include "ui/base/class_property.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/non_client_view.h"

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
#include "compass/browser/ui/views/frame/title_bar_auto_hide.h"
#endif

DEFINE_UI_CLASS_PROPERTY_TYPE(compass::WindowFrame*)

namespace compass {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(WindowFrame, kWindowFrameKey)

// On the browser view while its frame is translucent.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kFrameTranslucentKey, false)

// On the region: GetHoverTintOpacity(); below 0 without a material.
DEFINE_UI_CLASS_PROPERTY_KEY(float, kHoverTintOpacityKey, -1.f)

// The blur of the page under the sidebar shown on hover (a sigma, in DIP),
// about Acrylic's.
constexpr float kHoverMaterialBlur = 30.f;
// How much of the frame color is left out there at full translucency.
constexpr float kMaxHoverTranslucency = 0.4f;

#if BUILDFLAG(IS_WIN)
void InvalidateCaptionButtons(views::View* view) {
  switch (view->GetID()) {
    case VIEW_ID_MINIMIZE_BUTTON:
    case VIEW_ID_MAXIMIZE_BUTTON:
    case VIEW_ID_RESTORE_BUTTON:
    case VIEW_ID_CLOSE_BUTTON:
      view->InvalidateLayout();
      return;
    default:
      break;
  }
  for (views::View* child : view->children()) {
    InvalidateCaptionButtons(child);
  }
}
#endif

}  // namespace

// static
void WindowFrame::Install(views::View* region,
                          BrowserWindowInterface* browser) {
  // The region adds the sidebar again when vertical tabs come back.
  if (FromRegion(region)) {
    return;
  }
  region->SetProperty(kWindowFrameKey,
                      std::make_unique<WindowFrame>(region, browser));
}

// static
WindowFrame* WindowFrame::FromRegion(views::View* region) {
  return region->GetProperty(kWindowFrameKey);
}

WindowFrame::WindowFrame(views::View* region, BrowserWindowInterface* browser)
    : region_(region), browser_(browser) {
  // The browser view holds the region and the page; under both, the tint
  // colors the frame as the region's colors the sidebar.
  CHECK(region->parent());
  SidebarTint::Install(region->parent(), browser, /*window_frame=*/true);
  // The page's load progress, in the frame above it.
  LoadBar::Install(region->parent(), browser);
  // Cmd+F, over the page's top trailing corner.
  FindBar::Install(region->parent(), browser);
  // The pages fade from one space to the next.
  space_fade_ = std::make_unique<SpaceFade>(region->parent(), browser);
  // The caption buttons' shift follows the card's top (macOS, with the
  // toolbar shown).
  frame_width_ = std::make_unique<FrameWidth>(
      region, browser,
      base::BindRepeating(&WindowFrame::RelayoutCaptionButtons,
                          base::Unretained(this)));
  // The caption buttons stay visible with the sidebar on the other side
  // (macOS).
  sidebar_side_ = std::make_unique<SidebarSide>(
      region, browser,
      base::BindRepeating(&WindowFrame::RelayoutCaptionButtons,
                          base::Unretained(this)));
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  title_bar_auto_hide_ = std::make_unique<TitleBarAutoHide>(region, browser);
#endif
  region_observation_.Observe(region);
}

WindowFrame::~WindowFrame() = default;

void WindowFrame::OnViewBoundsChanged(views::View* observed_view) {
  UpdateCaptionButtons();
}

void WindowFrame::OnViewVisibilityChanged(views::View* observed_view,
                                          views::View* starting_view,
                                          bool visible) {
  UpdateCaptionButtons();
}

void WindowFrame::OnViewIsDeleting(views::View* observed_view) {
  region_observation_.Reset();
  region_ = nullptr;
}

void WindowFrame::RelayoutCaptionButtons() {
  views::Widget* widget = region_ ? region_->GetWidget() : nullptr;
  if (!widget) {
    return;
  }
  // The toolbar's middle, where it is now.
  widget->LayoutRootViewIfNecessary();
  UpdateCaptionButtons();
  compass::RelayoutCaptionButtons(widget);
}

void WindowFrame::ResetCaptionButtonsOpacity() {
  caption_buttons_opacity_ = -1.f;
  UpdateCaptionButtons();
}

void WindowFrame::UpdateCaptionButtons() {
  views::Widget* widget = region_ ? region_->GetWidget() : nullptr;
  if (!widget) {
    return;
  }
#if BUILDFLAG(IS_WIN)
  // The frame view may have sized its buttons before this frame was
  // installed: they ask again (GetCompactCaptionButtonSize()).
  if (sized_caption_buttons_for_ != widget) {
    sized_caption_buttons_for_ = widget;
    if (widget->non_client_view() && widget->non_client_view()->frame_view()) {
      InvalidateCaptionButtons(widget->non_client_view()->frame_view());
    }
  }
#endif
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  if (title_bar_auto_hide_) {
    title_bar_auto_hide_->UpdateContainer();
  }
#endif
  // The region is laid out this narrow only collapsed and not shown on hover
  // (empty, it's yet to be laid out). In between, it's opening or closing.
  float opacity = 1.f;
  // With the sidebar on the other side, they're over the card's top instead
  // (BrowserViewLayoutDelegateImpl::GetBrowserLayoutParams(), patch).
  if (region_->GetVisible() && region_->width() > 0 &&
      !widget->IsFullscreen() && !HasToolbarInCard(region_->parent()) &&
      !IsSidebarOnOtherSide(region_)) {
    const tabs::VerticalTabStripStateController* controller =
        tabs::VerticalTabStripStateController::From(browser_);
    const int range =
        (controller ? controller->GetUncollapsedWidth() : 0) -
        kCollapsedSidebarWidth;
    opacity = range > 0 ? std::clamp(static_cast<float>(region_->width() -
                                                        kCollapsedSidebarWidth) /
                                         range,
                                     0.f, 1.f)
                        : (region_->width() <= kCollapsedSidebarWidth ? 0.f
                                                                       : 1.f);
  }
  // On the toolbar, clear of the card's edge (GetCaptionButtonsShift()).
  const int shift = GetCaptionButtonsShift(region_->parent());
  if (shift != caption_buttons_shift_) {
    caption_buttons_shift_ = shift;
    SetCaptionButtonsShift(widget, shift);
    region_->parent()->InvalidateLayout();
  }
#if BUILDFLAG(IS_MAC)
  // Auto-hidden, they're the auto-hide's to show; set again once they
  // aren't.
  if (title_bar_auto_hide_ && title_bar_auto_hide_->IsEnabled()) {
    caption_buttons_opacity_ = -1.f;
    return;
  }
#endif
  if (opacity == caption_buttons_opacity_) {
    return;
  }
  caption_buttons_opacity_ = opacity;
  caption_buttons_hidden_ = opacity == 0.f;
  SetCaptionButtonsOpacity(widget, opacity);
}

namespace {

bool HasWindowFrame(views::View* browser_view) {
  return std::ranges::any_of(browser_view->children(), [](views::View* child) {
    return WindowFrame::FromRegion(child) != nullptr;
  });
}

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
TitleBarAutoHide *GetTitleBarAutoHide(const views::View *browser_view) {
  if (!browser_view) {
    return nullptr;
  }
  for (views::View *child : browser_view->children()) {
    if (WindowFrame *frame = WindowFrame::FromRegion(child)) {
      return frame->title_bar_auto_hide();
    }
  }
  return nullptr;
}
#endif

}  // namespace

std::optional<int> GetWindowTitlebarHeight(views::View* browser_view) {
  if (!browser_view || !browser_view->GetWidget() ||
      browser_view->GetWidget()->IsFullscreen() ||
      !HasWindowFrame(browser_view)) {
    return std::nullopt;
  }
  // With the toolbar shown ("Show the toolbar"), on its middle, as the
  // sidebar header's row.
  if (HasToolbarInCard(browser_view)) {
    if (auto* view = views::AsViewClass<BrowserView>(browser_view);
        view && view->toolbar()) {
      return 2 * GetToolbarCenterYInWidget(view->toolbar());
    }
  }
  return 2 * kCaptionButtonsCenterY;
}

std::optional<gfx::Size> GetCompactCaptionButtonSize(
    views::View* browser_view) {
  if (!browser_view || !HasWindowFrame(browser_view)) {
    return std::nullopt;
  }
  return kCompactCaptionButtonSize;
}

bool IsTitleBarAutoHidden(const views::View *browser_view) {
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  TitleBarAutoHide *auto_hide = GetTitleBarAutoHide(browser_view);
  return auto_hide && auto_hide->IsEnabled();
#else
  return false;
#endif
}

bool AreCaptionButtonsShown(const views::View *browser_view) {
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  TitleBarAutoHide *auto_hide = GetTitleBarAutoHide(browser_view);
  return !auto_hide || auto_hide->AreCaptionButtonsShown();
#else
  return true;
#endif
}

bool IsOnWindowFrame(views::View* browser_view, const gfx::Point& point) {
  if (!browser_view->GetLocalBounds().Contains(point)) {
    return false;
  }
  // The tint doesn't take events, so only the browser view itself is there.
  views::View* target = browser_view->GetEventHandlerForPoint(point);
  if (target == browser_view) {
    return true;
  }
#if BUILDFLAG(IS_MAC)
  // The band at the top of a page whose top is the card's (not under the
  // toolbar or a bar), below the frame above it. Never in
  // fullscreen, where there's no frame.
  views::Widget* widget = browser_view->GetWidget();
  if (point.y() >= GetContentFrameInset(browser_view) + kPageDragBandHeight ||
      !widget || widget->IsFullscreen()) {
    return false;
  }
  for (views::View* view = target; view && view != browser_view;
       view = view->parent()) {
    if (views::IsViewClass<ContentsWebView>(view)) {
      return true;
    }
  }
#endif
  return false;
}

#if !BUILDFLAG(IS_MAC)
void SetCaptionButtonsOpacity(views::Widget* widget, float opacity) {}
void SetCaptionButtonsShift(views::Widget* widget, int shift) {}
void FadeCaptionButtons(views::Widget* widget,
                        float opacity,
                        base::TimeDelta duration) {}
gfx::Rect GetCaptionButtonsBounds(views::Widget* widget) {
  return gfx::Rect();
}
void RelayoutCaptionButtons(views::Widget* widget) {}
int GetSystemCaptionButtonsInset() {
  return 0;
}
#endif

int GetCaptionButtonsShift(const views::View* browser_view) {
#if BUILDFLAG(IS_MAC)
  const auto* view = views::AsViewClass<BrowserView>(browser_view);
  if (!view || !HasToolbarInCard(browser_view)) {
    return 0;
  }
  if (!view->GetWidget() || view->GetWidget()->IsFullscreen()) {
    return 0;
  }
  // The buttons are centered on the toolbar's middle
  // (GetWindowTitlebarHeight()); their top is that far from the card's.
  constexpr int kCaptionButtonRadius = 7;
  ToolbarView* toolbar = const_cast<BrowserView*>(view)->toolbar();
  const int height = toolbar && toolbar->height() > 0
                         ? toolbar->height()
                         : toolbar ? toolbar->GetPreferredSize().height() : 0;
  const int from_top = height / 2 - kCaptionButtonRadius;
  return std::max(0, GetContentFrameInset(browser_view) + from_top -
                         GetSystemCaptionButtonsInset());
#else
  return 0;
#endif
}

int GetCaptionButtonsTrailingEdge(const views::View* browser_view) {
#if BUILDFLAG(IS_MAC)
  // 12 + 62 from macOS 26, 20 + 54 before.
  constexpr int kCaptionButtonsRight = 74;
  return kCaptionButtonsRight + GetCaptionButtonsShift(browser_view);
#else
  return 0;
#endif
}

bool IsFrameTranslucent(const views::View* browser_view) {
  return browser_view && browser_view->GetProperty(kFrameTranslucentKey) &&
         browser_view->GetWidget() &&
         !browser_view->GetWidget()->IsFullscreen();
}

float UpdateHoverMaterial(views::View* region, float shown) {
  region->SetProperty(kHoverTintOpacityKey, shown);
  ui::Layer* layer = region->layer();
  const auto* background =
      region->background()
          ? region->background()->AsA<CustomCornersBackground>()
          : nullptr;
  if (shown <= 0.f || !layer || !background) {
    if (layer && layer->background_blur() > 0) {
      layer->SetBackgroundBlur(0);
      layer->ClearBackdropFilterBounds();
    }
    return shown;
  }
  if (layer->background_blur() != kHoverMaterialBlur) {
    layer->SetBackgroundBlur(kHoverMaterialBlur);
  }
  // As much of the frame color left out as the space asks, up to where text
  // still reads over any page: it lies on the page itself, without the tint
  // of its own the system's material has.
  float translucency = 0;
  if (const views::View* browser_view = region->parent()) {
    for (const views::View* child : browser_view->children()) {
      if (const auto* tint = views::AsViewClass<SidebarTint>(child)) {
        translucency = tint->translucency();
        break;
      }
    }
  }
  return shown * (1.f - translucency * kMaxHoverTranslucency);
}

void UpdateHoverMaterialShape(views::View* region) {
  ui::Layer* layer = region->layer();
  const auto* background =
      region->background()
          ? region->background()->AsA<CustomCornersBackground>()
          : nullptr;
  if (layer && background && layer->background_blur() > 0) {
    layer->SetBackdropFilterBounds(background->GetBackgroundPath());
  }
}

std::optional<float> GetHoverTintOpacity(const views::View* region) {
  const float opacity = region->GetProperty(kHoverTintOpacityKey);
  return opacity < 0 ? std::nullopt : std::make_optional(opacity);
}

void ClearHoverMaterial(views::View* region) {
  if (region->GetProperty(kHoverTintOpacityKey) >= 0) {
    UpdateHoverMaterial(region, 0);
    region->SetProperty(kHoverTintOpacityKey, -1.f);
  }
}

void SetFrameTranslucent(views::View* browser_view, bool translucent) {
  views::Widget* widget = browser_view->GetWidget();
  if (!widget || browser_view->GetProperty(kFrameTranslucentKey) ==
                     translucent) {
    return;
  }
  browser_view->SetProperty(kFrameTranslucentKey, translucent);
  // After the property: on Windows, the compositor asks whether to clear to
  // transparent.
  if (translucent) {
    SetWindowBackdrop(widget, true);
  }
  // Upstream's layout picks the region's and the card's corners' frame color
  // (patches/...browser_view_tabbed_layout_impl.cc.patch), and the frame view
  // paints the frame color or not.
  browser_view->InvalidateLayout();
  browser_view->SchedulePaint();
  if (widget->non_client_view() && widget->non_client_view()->frame_view()) {
    widget->non_client_view()->frame_view()->SchedulePaint();
  }
}

void RemoveWindowBackdrop(views::Widget* widget) {
  SetWindowBackdrop(widget, false);
}

#if !BUILDFLAG(IS_MAC) && !BUILDFLAG(IS_WIN)
bool IsWindowBackdropSupported() {
  return false;
}

void SetWindowBackdrop(views::Widget* widget, bool on) {}
#endif

#if !BUILDFLAG(IS_MAC)
bool IsBubbleBackdropSupported() {
  return false;
}

void AddBubbleBackdrop(views::Widget* widget,
                       const gfx::Rect& bounds,
                       int corner_radius) {}
#endif

}  // namespace compass
