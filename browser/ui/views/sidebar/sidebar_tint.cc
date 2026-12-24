// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/sidebar/sidebar_tint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/numerics/safe_conversions.h"
#include "base/trace_event/trace_event.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_image.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/frame/themed_background.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/ui/views/frame/window_frame.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/space_service.h"
#include "components/tabs/public/tab_interface.h"
#include "components/viz/common/frame_timing_details.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkMatrix.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_manager.h"
#include "ui/compositor/compositor.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/view_class_properties.h"

#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
#include "compass/browser/ui/views/picture_in_picture/pip_tint.h"
#endif
#include "ui/views/widget/widget.h"

namespace compass {

namespace {

// How much of the space color shows over the frame color, at the default
// intensity: about 34%.
constexpr SkAlpha kTintAlpha =
    static_cast<SkAlpha>(kMaxSpaceTintOpacity * kDefaultSpaceIntensity * 255 +
                         0.5);

// Grain at full strength: a tile of grey noise blended as an overlay (grey
// 128 leaves the color as is) at this opacity. The user found 22% far too
// much over the old 14% tint (2026-10-31); 11.5% gives the noise Arc's full
// grain has over its full tint, about 5 levels of luma (2026-11-02).
constexpr float kMaxGrainOpacity = 0.115f;
constexpr int kGrainTileSize = 128;

// The noise tile, the same every time (a fixed linear congruential
// sequence), in physical pixels.
const cc::PaintImage& GrainTile() {
  static const base::NoDestructor<cc::PaintImage> tile([] {
    SkBitmap bitmap;
    bitmap.allocN32Pixels(kGrainTileSize, kGrainTileSize, /*isOpaque=*/true);
    uint32_t state = 0x2545f491;
    for (int y = 0; y < kGrainTileSize; ++y) {
      for (int x = 0; x < kGrainTileSize; ++x) {
        state = state * 1664525u + 1013904223u;
        const uint8_t value = state >> 24;
        *bitmap.getAddr32(x, y) = SkPreMultiplyARGB(0xff, value, value, value);
      }
    }
    bitmap.setImmutable();
    return cc::PaintImage::CreateFromBitmap(std::move(bitmap));
  }());
  return *tile;
}

// Arc doesn't paint a space's color as it is: at full intensity its sidebar
// shows the color at about 72% of its saturation and 4% darker (measured on
// the user's screen, 2026-11-02: #6cbad9 shows as #75aec4).
constexpr float kTintSaturation = 0.72f;
constexpr float kTintShade = 0.96f;
// Its empty pane at about 66% and a touch lighter (#6cbad9 showed as
// #82b6ca).
constexpr float kPaneSaturation = 0.66f;
constexpr float kPaneShade = 1.015f;

// Roughly how light the frame is under the tint in light and dark mode, and
// how light the background must be for dark text.
constexpr float kLightFrameLuma = 0.94f;
constexpr float kDarkFrameLuma = 0.13f;
constexpr float kDarkTextAbove = 0.5f;

float Luma(SkColor color) {
  return (0.299f * SkColorGetR(color) + 0.587f * SkColorGetG(color) +
          0.114f * SkColorGetB(color)) /
         255;
}

// The fade between two spaces' colors; the page's slide takes as long.
constexpr base::TimeDelta kFadeDuration = base::Milliseconds(280);

// The mode a space gives its windows' colors (SpaceAppearance), nullopt for
// the system's. Off the record stays dark: callers don't ask then.
std::optional<ui::ColorProviderKey::ColorMode> GetSpaceColorMode(
    const SpaceModel& space) {
  using ColorMode = ui::ColorProviderKey::ColorMode;
  switch (space.appearance()) {
    case SpaceAppearance::kAuto:
      // A strong tint decides how light the frame is.
      return GetTintColorMode(space);
    case SpaceAppearance::kLight:
      return ColorMode::kLight;
    case SpaceAppearance::kDark:
      return ColorMode::kDark;
  }
}

}  // namespace

SkColor GetSpaceFrameTint(SpaceColor color) {
  const std::optional<SkColor> tint = GetSpaceTint(color);
  return tint ? SkColorSetA(ToTintColor(*tint), kTintAlpha)
              : SK_ColorTRANSPARENT;
}

SkColor ToTintColor(SkColor color, TintSurface surface) {
  const bool pane = surface == TintSurface::kPane;
  const float saturation = pane ? kPaneSaturation : kTintSaturation;
  const float shade = pane ? kPaneShade : kTintShade;
  const float luma = Luma(color) * 255;
  auto channel = [&](U8CPU value) {
    return base::ClampRound<U8CPU>(
        std::clamp(shade * (luma + saturation * (value - luma)), 0.f, 255.f));
  };
  return SkColorSetARGB(SkColorGetA(color), channel(SkColorGetR(color)),
                        channel(SkColorGetG(color)),
                        channel(SkColorGetB(color)));
}

std::optional<ui::ColorProviderKey::ColorMode> GetTintColorMode(
    const SpaceModel& space) {
  if (space.color().is_grey()) {
    return std::nullopt;
  }
  // How light the tint is, its colors averaged.
  float luma = Luma(ToTintColor(*space.color().tint()));
  for (SpaceColor color : space.gradient()) {
    luma += Luma(ToTintColor(*color.tint()));
  }
  luma /= 1 + space.gradient().size();
  const float alpha = SpaceTintOpacity(space.intensity());
  const float over_light = alpha * luma + (1 - alpha) * kLightFrameLuma;
  const float over_dark = alpha * luma + (1 - alpha) * kDarkFrameLuma;
  if (over_light > kDarkTextAbove && over_dark > kDarkTextAbove) {
    return ui::ColorProviderKey::ColorMode::kLight;
  }
  if (over_light <= kDarkTextAbove && over_dark <= kDarkTextAbove) {
    return ui::ColorProviderKey::ColorMode::kDark;
  }
  return std::nullopt;
}

ui::ColorProviderKey::ColorMode GetTintTextMode(const SpaceModel& space,
                                                SkColor backdrop) {
  // The tint's colors averaged, as opaque as its intensity says.
  float alpha = 0;
  std::array<float, 3> tint = {0, 0, 0};
  if (!space.color().is_grey()) {
    std::vector<SkColor> colors = {ToTintColor(*space.color().tint())};
    for (SpaceColor color : space.gradient()) {
      colors.push_back(ToTintColor(*color.tint()));
    }
    for (SkColor color : colors) {
      tint[0] += SkColorGetR(color);
      tint[1] += SkColorGetG(color);
      tint[2] += SkColorGetB(color);
    }
    for (float& channel : tint) {
      channel /= colors.size();
    }
    alpha = SpaceTintOpacity(space.intensity());
  }
  // The blend's relative luminance, from its linear channels.
  auto linear = [&](float tint_channel, U8CPU backdrop_channel) {
    const float value =
        (alpha * tint_channel + (1 - alpha) * backdrop_channel) / 255;
    return value <= 0.04045f ? value / 12.92f
                             : std::pow((value + 0.055f) / 1.055f, 2.4f);
  };
  const float luminance = 0.2126f * linear(tint[0], SkColorGetR(backdrop)) +
                          0.7152f * linear(tint[1], SkColorGetG(backdrop)) +
                          0.0722f * linear(tint[2], SkColorGetB(backdrop));
  const float against_black = (luminance + 0.05f) / 0.05f;
  const float against_white = 1.05f / (luminance + 0.05f);
  return against_black >= against_white
             ? ui::ColorProviderKey::ColorMode::kLight
             : ui::ColorProviderKey::ColorMode::kDark;
}

std::optional<SkColor> GetSpaceTint(SpaceColor color) {
  return color.tint();
}

SpaceTintLook GetSpaceTintLook(const SpaceModel& space, TintSurface surface) {
  SpaceTintLook look;
  if (space.color().is_grey()) {
    return look;
  }
  const SkAlpha alpha =
      base::ClampRound<SkAlpha>(SpaceTintOpacity(space.intensity()) * 255);
  std::vector<SkColor> colors = {
      SkColorSetA(ToTintColor(*space.color().tint(), surface), alpha)};
  for (SpaceColor color : space.gradient()) {
    colors.push_back(SkColorSetA(ToTintColor(*color.tint(), surface), alpha));
  }
  for (size_t i = 0; i < look.stops.size(); ++i) {
    const double at = static_cast<double>(i) / (look.stops.size() - 1) *
                      (colors.size() - 1);
    const size_t before = static_cast<size_t>(at);
    const size_t after = std::min(before + 1, colors.size() - 1);
    look.stops[i] = gfx::Tween::ColorValueBetween(at - before, colors[before],
                                                  colors[after]);
  }
  look.grain_opacity = kMaxGrainOpacity * space.grain();
  return look;
}

float GrainScaleMultiplier(float device_scale_factor) {
  return std::clamp(device_scale_factor / 2.f, kMinGrainScaleMultiplier,
                    1.f);
}

SidebarTint::SidebarTint(BrowserWindowInterface* browser)
    : browser_(browser),
      features_(WindowFeatures::From(browser)),
      animation_(kFadeDuration,
                 gfx::LinearAnimation::kDefaultFrameRate,
                 this) {
  SetProperty(views::kViewIgnoredByLayoutKey, true);
  SetCanProcessEventsWithinSubtree(false);
  GetViewAccessibility().SetIsIgnored(true);
  if (features_) {
    features_observation_.Observe(features_.get());
    space_list_observation_.Observe(&features_->service().space_list());
    look_ = GetTargetLook();
  }
}

SidebarTint::~SidebarTint() = default;

// static
SidebarTint* SidebarTint::Install(views::View* host,
                                  BrowserWindowInterface* browser,
                                  bool window_frame) {
  auto* tint =
      host->AddChildViewAt(std::make_unique<SidebarTint>(browser), 0);
  tint->window_frame_ = window_frame;
  tint->region_observation_.Observe(host);
  tint->SetBoundsRect(host->GetLocalBounds());
  return tint;
}

// static
// A space's color and gradient, sampled at the stops' evenly spaced
// positions, as opaque as its intensity says: the same three times for a
// plain color, its halfway blend in the middle for two colors.
SidebarTint::Look SidebarTint::ToLook(const SpaceModel& space) {
  Look look;
  look.stops = GetSpaceTintLook(space, TintSurface::kFrame).stops;
  look.grain = space.color().is_grey() ? 0 : space.grain();
  look.translucency = space.translucency();
  return look;
}

// static
SidebarTint::Look SidebarTint::Blend(double progress,
                                     const Look& from,
                                     const Look& to) {
  Look look;
  for (size_t i = 0; i < look.stops.size(); ++i) {
    look.stops[i] =
        gfx::Tween::ColorValueBetween(progress, from.stops[i], to.stops[i]);
  }
  look.grain = gfx::Tween::FloatValueBetween(progress, from.grain, to.grain);
  look.translucency = gfx::Tween::FloatValueBetween(progress, from.translucency,
                                                    to.translucency);
  if (from.base && to.base) {
    look.base = gfx::Tween::ColorValueBetween(progress, *from.base, *to.base);
  }
  return look;
}

void SidebarTint::ContinueFrom(const SidebarTint& other) {
  look_ = other.look_;
  UpdateColor(/*animate=*/true);
}

std::optional<SkColor> SidebarTint::GetTintForTesting() const {
  return SkColorGetA(look_.stops[0]) ? std::optional(look_.stops[0])
                                     : std::nullopt;
}

void SidebarTint::OnPaint(gfx::Canvas* canvas) {
  TRACE_EVENT0("browser", "Compass.SidebarTint.OnPaint");
  // In the host's coordinates, which are ours: the region's background has
  // custom corners. The browser view has no background, so for the window
  // frame the tint first paints the frame color the region's background
  // paints, rather than leave the frame view's, which differs.
  const views::Background* background = parent()->background();
  const auto* corners =
      background ? background->AsA<CustomCornersBackground>() : nullptr;
  // A translucent frame paints the frame color only partly, over the
  // window's backdrop; the space's colors stay as strong.
  const float frame_opacity = corners ? 1.f : 1.f - look_.translucency;
  if (!corners) {
    if (BrowserView* browser_view =
            BrowserView::GetBrowserViewForBrowser(browser_)) {
      if (frame_opacity < 1.f) {
        canvas->SaveLayerAlpha(base::ClampRound<uint8_t>(frame_opacity * 255));
      }
      ThemedBackground::PaintBackground(canvas, this, browser_view,
                                        ThemedBackground::kFrameTheme);
      if (frame_opacity < 1.f) {
        canvas->Restore();
      }
    }
  }
  // As opaque as the region's background: where it lets the frame show
  // through (the glass frame, a translucent frame), the frame's tint shows
  // too, and a second one would double it.
  const float opacity = corners ? corners->primary_color().opacity : 1.f;
  if (corners) {
    const SkPath path = corners->GetBackgroundPath();
    PaintBackdrop(canvas, &path, opacity);
  } else {
    PaintBackdrop(canvas, nullptr, opacity * frame_opacity);
  }
  if (look_.base) {
    // Between two spaces' frame colors (GetTargetLook()).
    cc::PaintFlags base;
    base.setAntiAlias(true);
    SkColor4f color = SkColor4f::FromColor(*look_.base);
    color.fA *= opacity * frame_opacity;
    base.setColor(color);
    if (corners) {
      canvas->DrawPath(corners->GetBackgroundPath(), base);
    } else {
      canvas->DrawRect(gfx::RectF(GetLocalBounds()), base);
    }
  }
  const Stops& stops = look_.stops;
  if (std::ranges::all_of(stops,
                          [](SkColor stop) { return !SkColorGetA(stop); })) {
    return;
  }
  // Shown on hover over the page, the region's background lets the page
  // through, but the space's colors stay as strong, as over the backdrop.
  const float tint_opacity =
      corners ? GetHoverTintOpacity(parent()).value_or(opacity) : opacity;
  std::array<SkColor4f, kMaxSpaceGradientColors> colors;
  for (size_t i = 0; i < colors.size(); ++i) {
    colors[i] = SkColor4f::FromColor(stops[i]);
    colors[i].fA *= tint_opacity;
  }
  // Across the whole window, from its top left corner to its bottom right
  // one, whichever view paints it.
  const gfx::Rect window = GetWidget()->GetRootView()->GetLocalBounds();
  gfx::Point start = window.origin();
  gfx::Point end = window.bottom_right();
  views::View::ConvertPointFromWidget(this, &start);
  views::View::ConvertPointFromWidget(this, &end);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (std::ranges::all_of(stops,
                          [&](SkColor stop) { return stop == stops[0]; })) {
    flags.setColor(colors[0]);
  } else {
    const std::array<SkPoint, 2> points = {gfx::PointToSkPoint(start),
                                           gfx::PointToSkPoint(end)};
    constexpr std::array<SkScalar, kMaxSpaceGradientColors> kPositions = {
        0.f, 0.5f, 1.f};
    // The gradient spans a few levels of each channel over the window, and
    // each level would show as a band 50-100 DIP wide (Arc's grain hides
    // them); dithering mixes neighboring levels instead.
    flags.setDither(true);
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points.data(), colors.data(), kPositions.data(), colors.size(),
        SkTileMode::kClamp));
  }
  if (corners) {
    const SkPath path = corners->GetBackgroundPath();
    canvas->DrawPath(path, flags);
    PaintGrain(canvas, &path);
  } else {
    canvas->DrawRect(gfx::RectF(GetLocalBounds()), flags);
    PaintGrain(canvas, nullptr);
  }
}

void SidebarTint::PaintBackdrop(gfx::Canvas* canvas,
                                const SkPath* clip,
                                float opacity) {
  if (!backdrop_key_) {
    return;
  }
  const ui::ColorProvider* provider =
      ui::ColorProviderManager::Get().GetColorProviderFor(*backdrop_key_);
  SkColor4f color = SkColor4f::FromColor(provider->GetColor(
      GetWidget()->ShouldPaintAsActive() ? ui::kColorFrameActive
                                         : ui::kColorFrameInactive));
  color.fA *= opacity;
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(color);
  if (clip) {
    canvas->DrawPath(*clip, flags);
  } else {
    canvas->DrawRect(gfx::RectF(GetLocalBounds()), flags);
  }
}

void SidebarTint::PaintGrain(gfx::Canvas* canvas, const SkPath* clip) {
  if (look_.grain <= 0) {
    return;
  }
  // One grain per physical pixel, lined up across the window whichever view
  // paints it.
  gfx::Point origin;
  views::View::ConvertPointFromWidget(this, &origin);
  SkMatrix matrix = SkMatrix::Translate(origin.x(), origin.y());
  matrix.preScale(1 / canvas->image_scale(), 1 / canvas->image_scale());
  cc::PaintFlags flags;
  flags.setShader(cc::PaintShader::MakeImage(GrainTile(), SkTileMode::kRepeat,
                                             SkTileMode::kRepeat, &matrix));
  flags.setBlendMode(SkBlendMode::kOverlay);
  flags.setAlphaf(kMaxGrainOpacity * look_.grain *
                  GrainScaleMultiplier(canvas->image_scale()));
  if (clip) {
    canvas->DrawPath(*clip, flags);
  } else {
    canvas->DrawRect(gfx::RectF(GetLocalBounds()), flags);
  }
}

void SidebarTint::AddedToWidget() {
  native_theme_observation_.Reset();
  native_theme_observation_.Observe(GetWidget()->GetNativeTheme());
  UpdateWindowTheme();
  // A gradient spans the window.
  widget_observation_.Reset();
  widget_observation_.Observe(GetWidget());
  // The frame color follows the window's activation.
  paint_as_active_subscription_ =
      GetWidget()->RegisterPaintAsActiveChangedCallback(base::BindRepeating(
          &SidebarTint::SchedulePaint, base::Unretained(this)));
  // Another window (a profile switch moves the browser view): its backdrop.
  if (translucent_) {
    SetWindowBackdrop(GetWidget(), true);
  }
  UpdateTranslucency(GetTargetLook().translucency);
}

void SidebarTint::RemovedFromWidget() {
  widget_observation_.Reset();
  native_theme_observation_.Reset();
}

void SidebarTint::AnimationProgressed(const gfx::Animation* animation) {
  Look target = GetTargetLook();
  Look look;
  if (animation->GetCurrentValue() >= 1) {
    // There: the window's theme paints the frame color again.
    look = target;
  } else {
    // From a swipe's blended frame color to the space's own, which the
    // theme now paints (after a switch) or still paints (a swipe let go).
    if (from_.base && !target.base && features_) {
      target.base = GetFrameColor(features_->space_model());
    }
    look = Blend(gfx::Tween::CalculateValue(gfx::Tween::EASE_OUT,
                                            animation->GetCurrentValue()),
                 from_, target);
  }
  // The tint covers the window: a repaint that changes nothing still costs
  // a whole window's raster.
  if (look == look_) {
    return;
  }
  look_ = look;
  UpdateTranslucency(target.translucency);
  UpdateHoverMaterialOpacity();
  SchedulePaint();
}

void SidebarTint::UpdateHoverMaterialOpacity() {
  // The sidebar shown on hover takes its background's opacity from this
  // look, as the browser view lays out.
  if (window_frame_ && translucent_ && parent()) {
    parent()->InvalidateLayout();
  }
}

void SidebarTint::OnWidgetBoundsChanged(views::Widget* widget,
                                        const gfx::Rect& new_bounds) {
  if (look_.stops[0] != look_.stops[1] || look_.stops[1] != look_.stops[2] ||
      look_.grain > 0) {
    SchedulePaint();
  }
}

void SidebarTint::OnViewBoundsChanged(views::View* observed_view) {
  SetBoundsRect(observed_view->GetLocalBounds());
}

void SidebarTint::OnViewIsDeleting(views::View* observed_view) {
  region_observation_.Reset();
}

void SidebarTint::OnSpaceSwitched() {
  // A standby window back from a swap (WindowFeatures::ReturnFromStandby())
  // shows its space again, not the one it swapped to.
  swap_look_.reset();
  UpdateColor(/*animate=*/true);
  UpdateWindowTheme();
}

// The finger moves the blend; letting go without switching fades back.
void SidebarTint::OnSpacePreviewChanged() {
  UpdateColor(/*animate=*/!features_->preview_space());
}

// The page's slide goes on, but its handler is gone: the tint finishes the
// blend itself, about as long as the slide has left.
void SidebarTint::OnSwappedAway() {
  if (SpaceModel* preview = features_->preview_space()) {
    swap_look_ = ToLook(*preview);
    UpdateColor(/*animate=*/true);
  }
}

void SidebarTint::OnSpaceUpdated(const SpaceModel& space) {
  if (features_ && (&space == &features_->space_model() ||
                    &space == features_->preview_space())) {
    UpdateColor(/*animate=*/true);
  }
  if (features_ && &space == &features_->space_model()) {
    UpdateWindowTheme();
  }
}

SidebarTint::Look SidebarTint::GetTargetLook() const {
  Look look = GetTargetLookOfSpaces();
  if (!CanBeTranslucent()) {
    look.translucency = 0;
  }
  return look;
}

bool SidebarTint::CanBeTranslucent() const {
  if (!IsWindowBackdropSupported()) {
    return false;
  }
  Profile* profile = browser_->GetProfile();
  const ThemeService* theme_service =
      ThemeServiceFactory::GetForProfile(profile);
  return !profile->IsOffTheRecord() &&
         !(theme_service && theme_service->UsingExtensionTheme());
}

void SidebarTint::UpdateTranslucency(float target) {
  views::Widget* widget = GetWidget();
  if (!window_frame_ || !widget || !parent()) {
    return;
  }
  const bool translucent = look_.translucency > 0 || target > 0;
  if (translucent == translucent_) {
    return;
  }
  translucent_ = translucent;
  SetFrameTranslucent(parent(), translucent);
  if (!translucent) {
    // The backdrop stays until the opaque frame is on screen, or the window
    // would show what's behind it for a frame.
    if (ui::Compositor* compositor = widget->GetCompositor()) {
      compositor->RequestSuccessfulPresentationTimeForNextFrame(
          base::BindOnce(&SidebarTint::OnOpaqueFramePresented,
                         weak_factory_.GetWeakPtr()));
    } else {
      RemoveWindowBackdrop(widget);
    }
  }
}

void SidebarTint::OnOpaqueFramePresented(
    const viz::FrameTimingDetails& details) {
  if (!translucent_ && GetWidget()) {
    RemoveWindowBackdrop(GetWidget());
  }
}

SidebarTint::Look SidebarTint::GetTargetLookOfSpaces() const {
  if (!features_) {
    return Look();
  }
  if (swap_look_) {
    return *swap_look_;
  }
  Look look = ToLook(features_->space_model());
  SpaceModel* preview = features_->preview_space();
  if (!preview) {
    return look;
  }
  // The frame color blends too: the theme changes only once the switch
  // lands, too slow to rebuild for each wheel event (docs/design/spaces.md,
  // "Window theme").
  Look to = ToLook(*preview);
  look.base = GetFrameColor(features_->space_model());
  to.base = GetFrameColor(*preview);
  return Blend(features_->preview_progress(), look, to);
}

std::optional<SkColor> SidebarTint::GetFrameColor(
    const SpaceModel& space) const {
  const views::Widget* widget = GetWidget();
  if (!widget) {
    return std::nullopt;
  }
  Profile* profile = browser_->GetProfile();
  const ThemeService* theme_service =
      ThemeServiceFactory::GetForProfile(profile);
  if (profile->IsOffTheRecord() ||
      (theme_service && theme_service->UsingExtensionTheme())) {
    return std::nullopt;
  }
  // The key UpdateWindowTheme() gives the window for |space|, in the
  // space's mode, whose frame color lies under the tint (the backdrop where
  // the window's mode differs). The manager keeps each key's provider, so
  // after a swipe's first frame this is a lookup.
  ui::ColorProviderKey key =
      widget->GetNativeTheme()->GetColorProviderKey(widget->GetCustomTheme());
  key.user_color = GetSpaceTint(space.color());
  if (std::optional<ui::ColorProviderKey::ColorMode> mode =
          GetSpaceColorMode(space)) {
    key.color_mode = *mode;
  }
  return ui::ColorProviderManager::Get().GetColorProviderFor(key)->GetColor(
      ui::kColorFrameActive);
}

void SidebarTint::UpdateColor(bool animate) {
  TRACE_EVENT0("browser", "Compass.SidebarTint.UpdateColor");
  const Look target = GetTargetLook();
  if (animate && target != look_ &&
      gfx::Animation::ShouldRenderRichAnimation()) {
    from_ = look_;
    animation_.Stop();
    animation_.Start();
    // Translucent from the fade's start when it goes toward some.
    UpdateTranslucency(target.translucency);
    return;
  }
  const bool was_animating = animation_.is_animating();
  animation_.Stop();
  // Unchanged (a swipe's preview asked for again, a space update that
  // doesn't touch its colors): no whole-window repaint.
  if (target == look_ && !was_animating) {
    return;
  }
  look_ = target;
  UpdateTranslucency(target.translucency);
  UpdateHoverMaterialOpacity();
  SchedulePaint();
}

void SidebarTint::UpdateWindowTheme() {
  TRACE_EVENT0("browser", "Compass.SidebarTint.UpdateWindowTheme");
  // The widget the tint is in, not the browser view's: the first update
  // (AddedToWidget()) runs while the window is built, before the browser
  // has its window, when BrowserView::GetBrowserViewForBrowser() is null.
  // Skipped then, a window opened on the system's colors (white text in
  // dark mode over a light space) until something updated it again.
  views::Widget* widget = GetWidget();
  if (!widget || !features_) {
    return;
  }
  // Off the record keeps its grey; an extension theme paints its own colors.
  Profile* profile = browser_->GetProfile();
  const ThemeService* theme_service =
      ThemeServiceFactory::GetForProfile(profile);
  const bool keep_theme =
      profile->IsOffTheRecord() ||
      (theme_service && theme_service->UsingExtensionTheme());
  const SpaceModel& space = features_->space_model();
  const std::optional<SkColor> user_color =
      keep_theme ? std::nullopt : GetSpaceTint(space.color());
  // Rebuilds the window's colors if the seed or the mode changed.
  {
    TRACE_EVENT0("browser", "Compass.SidebarTint.SetUserColorOverride");
    widget->SetUserColorOverride(user_color);
  }
  const std::optional<ui::ColorProviderKey> old_backdrop = backdrop_key_;
  backdrop_key_.reset();
  // Off the record stays dark.
  using ColorMode = ui::ColorProviderKey::ColorMode;
  const std::optional<ColorMode> mode =
      profile->IsOffTheRecord() ? std::nullopt : GetSpaceColorMode(space);
  // The text takes whichever mode reads best over the tint on the frame
  // color of that mode (the system's where it follows the system), not
  // the mode itself, so a dark tint in light mode gets light text. Not off
  // the record, or under an extension theme, whose frame can be an image.
  std::optional<ColorMode> text_mode = mode;
  if (!keep_theme) {
    // The window's key, as Widget::GetColorProviderKey() makes it (it's
    // protected), in the space's mode.
    ui::ColorProviderKey key =
        widget->GetNativeTheme()->GetColorProviderKey(widget->GetCustomTheme());
    key.user_color = user_color;
    if (mode) {
      key.color_mode = *mode;
    }
    TRACE_EVENT0("browser", "Compass.SidebarTint.TextMode");
    const ui::ColorProvider* provider =
        ui::ColorProviderManager::Get().GetColorProviderFor(key);
    const ColorMode text =
        GetTintTextMode(space, provider->GetColor(ui::kColorFrameActive));
    if (text != key.color_mode) {
      backdrop_key_ = key;
      text_mode = text;
    }
  }
  {
    TRACE_EVENT0("browser", "Compass.SidebarTint.SetColorModeOverride");
    widget->SetColorModeOverride(text_mode);
  }
  // The backdrop's material in the window's mode.
  if (window_frame_ && translucent_) {
    SetWindowBackdrop(widget, true);
  }
  if (backdrop_key_ != old_backdrop) {
    SchedulePaint();
  }
}

// A space in automatic mode lies on the system's frame color.
void SidebarTint::OnNativeThemeUpdated(ui::NativeTheme* observed_theme) {
  UpdateWindowTheme();
}

BEGIN_METADATA(SidebarTint)
END_METADATA

void InstallPipTint() {
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
  static bool installed = false;
  if (installed) {
    return;
  }
  installed = true;
  SetPipTintProvider(base::BindRepeating(
      [](content::WebContents* contents) -> std::optional<SkColor> {
        if (!contents) {
          return std::nullopt;
        }
        Profile* profile =
            Profile::FromBrowserContext(contents->GetBrowserContext());
        const ThemeService* theme_service =
            ThemeServiceFactory::GetForProfile(profile);
        if (profile->IsOffTheRecord() ||
            (theme_service && theme_service->UsingExtensionTheme())) {
          return std::nullopt;
        }
        tabs::TabInterface* tab =
            tabs::TabInterface::MaybeGetFromContents(contents);
        SpaceService* service = SpaceService::GetIfExists(profile);
        if (!tab || !service) {
          return std::nullopt;
        }
        // The space whose sidebar lists the tab, wherever its window is (a
        // tab of another space waits in the parking window).
        const SidebarNode* node = service->registry().GetNode(tab);
        const SpaceModel* space =
            node ? service->space_list().FindOnlySpaceShowing(*node) : nullptr;
        // Not listed (a little window's): its window's space.
        BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
        if (!space && window) {
          if (WindowFeatures* features = WindowFeatures::From(window)) {
            space = &features->space_model();
          }
        }
        return space ? GetSpaceTint(space->color()) : std::nullopt;
      }));
#endif
}

}  // namespace compass
