// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_FRAME_WINDOW_FRAME_H_
#define COMPASS_BROWSER_UI_VIEWS_FRAME_WINDOW_FRAME_H_

#include <memory>
#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"

class BrowserWindowInterface;

namespace gfx {
class Point;
class Rect;
}  // namespace gfx

namespace views {
class Widget;
}  // namespace views

namespace compass {

class FrameWidth;
class SidebarSide;
class SpaceFade;
class TitleBarAutoHide;

// The frame of the space's color around the page's card, as in Arc
// (content_frame.h sets its measurements; upstream's browser view layout
// insets the page). It's tinted like the sidebar, so the two are one color,
// and while the sidebar is collapsed to the frame's edge the caption buttons
// (macOS's traffic lights) are hidden; they fade with the sidebar as it
// opens and closes, also when it shows on hover. See
// docs/design/window-frame.md.
class WindowFrame : public views::ViewObserver {
 public:
  // Gives |browser|'s window its frame, once. |region| is the vertical tab
  // strip region, which owns it.
  static void Install(views::View* region, BrowserWindowInterface* browser);

  // The installed frame of |region|'s window, if any.
  static WindowFrame* FromRegion(views::View* region);

  WindowFrame(views::View* region, BrowserWindowInterface* browser);
  WindowFrame(const WindowFrame&) = delete;
  WindowFrame& operator=(const WindowFrame&) = delete;
  ~WindowFrame() override;

  bool AreCaptionButtonsHiddenForTesting() const {
    return caption_buttons_hidden_;
  }

  // Windows, and macOS: the caption buttons' auto-hiding (null elsewhere).
  TitleBarAutoHide *title_bar_auto_hide() {
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
    return title_bar_auto_hide_.get();
#else
    return nullptr;
#endif
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override;
  void OnViewVisibilityChanged(views::View* observed_view,
                               views::View* starting_view,
                               bool visible) override;
  void OnViewIsDeleting(views::View* observed_view) override;

 public:
  // Fades the caption buttons with the sidebar's width, hidden while it's
  // only the frame's edge. Not in fullscreen, where they're how to leave it,
  // nor while the toolbar shows ("Show the toolbar"), which keeps room for
  // them at its start. The sidebar header asks again when that changes.
  void UpdateCaptionButtons();
  // Has the system lay the caption buttons out again, at the title bar
  // height and shift as they are now (GetWindowTitlebarHeight(),
  // GetCaptionButtonsShift()): after the toolbar shows or hides, which
  // changes both and which the system doesn't notice.
  void RelayoutCaptionButtons();
  // Sets the caption buttons' opacity again, whatever it was last: macOS's
  // auto-hide hid them.
  void ResetCaptionButtonsOpacity();

 private:

  raw_ptr<views::View> region_;
  const raw_ptr<BrowserWindowInterface> browser_;
  // The pages' fade between spaces.
  std::unique_ptr<SpaceFade> space_fade_;
  // Follows the frame's width ("Page frame").
  std::unique_ptr<FrameWidth> frame_width_;
  // Follows the sidebar's side ("Sidebar position").
  std::unique_ptr<SidebarSide> sidebar_side_;
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  // Hides the caption buttons until the pointer is at the top edge, with the
  // setting on (macOS: with the sidebar on the right).
  std::unique_ptr<TitleBarAutoHide> title_bar_auto_hide_;
#endif
  bool caption_buttons_hidden_ = false;
  float caption_buttons_opacity_ = 1.f;
  // GetCaptionButtonsShift(), and with the sidebar on the right, how far
  // the sidebar is from the window's left, as last set.
  int caption_buttons_shift_ = 0;
  // Windows: the widget whose caption buttons were made to ask for their
  // size again (a profile switch brings the view to another widget). Only
  // compared, never followed: that widget may be gone.
  raw_ptr<views::Widget, DisableDanglingPtrDetection>
      sized_caption_buttons_for_ = nullptr;
  base::ScopedObservation<views::View, views::ViewObserver> region_observation_{
      this};
};

// The line the caption buttons (macOS's traffic lights) and the sidebar
// header's top row are centered on, in the window. Upstream (macOS 26 and
// later) puts the 14 DIP lights 13 DIP from the window's leading edge to be
// concentric with its corner; 13 DIP from the top too centers them here.
inline constexpr int kCaptionButtonsCenterY = 13 + 7;

// The title bar height macOS centers the caption buttons of |browser_view|'s
// window on (BrowserNativeWidgetMac::GetWindowFrameTitlebarHeight(), see
// patches/), if the window has the frame and isn't fullscreen. Upstream's
// height comes from the toolbar, which isn't shown; with "Show the toolbar"
// they're centered on its middle, as the sidebar header's row.
std::optional<int> GetWindowTitlebarHeight(views::View* browser_view);

// Windows: the caption buttons' size (minimize, maximize, close), each, in
// |browser_view|'s window if it has the frame: smaller than upstream's 45x29
// DIP, which is a title bar's height, so the strip they leave above the page
// is thin (WindowsCaptionButton::CalculatePreferredSize(), patch). Null
// without the frame.
inline constexpr gfx::Size kCompactCaptionButtonSize(36, 24);
std::optional<gfx::Size> GetCompactCaptionButtonSize(
    views::View* browser_view);

// Windows, Linux, and macOS with the sidebar on the right: whether
// |browser_view|'s window auto-hides its caption buttons now ("Auto-hide the
// title bar",
// prefs::kAutoHideTitleBar; not in fullscreen): the card goes up to the
// frame's top edge, with no strip under the buttons, which show over its top
// corner only while the pointer is at the top (docs/design/window-frame.md,
// "Auto-hiding the title bar"). Upstream's frame view (Windows, Linux) or
// layout delegate (macOS) leaves the buttons out of the layout's exclusions
// (patches). False without the frame and on other platforms.
bool IsTitleBarAutoHidden(const views::View *browser_view);

// Whether the caption buttons of |browser_view|'s window show: not while
// they're auto-hidden and the pointer is away from the top. Upstream's frame
// view lays them out hidden then (Windows; on Linux TitleBarAutoHide makes
// them clear), and doesn't hit-test them (patch). True on other platforms.
bool AreCaptionButtonsShown(const views::View *browser_view);

// Whether |point| (in |browser_view|'s coordinates) is on the frame around
// the page, where nothing else is: it drags the window, as a title bar does.
// On macOS also on a band at the top of the page (kPageDragBandHeight).
bool IsOnWindowFrame(views::View* browser_view, const gfx::Point& point);

// Sets |widget|'s caption buttons' opacity, hidden at 0. Only macOS has any.
void SetCaptionButtonsOpacity(views::Widget* widget, float opacity);

// Fades them to |opacity| over |duration|, shown first and hidden at the end
// at 0 (unless faded in again meanwhile). macOS only.
void FadeCaptionButtons(views::Widget* widget,
                        float opacity,
                        base::TimeDelta duration);

// All of |widget|'s caption buttons, from the window's top left; empty
// without any. macOS only.
gfx::Rect GetCaptionButtonsBounds(views::Widget* widget);

// How far right of where the system puts them |browser_view|'s caption
// buttons go: with the toolbar as the card's top, as far from the card's
// leading edge as from its top when they're on the toolbar (the sidebar
// collapsed; the system's spot is for the window's edge, a few DIPs from
// the card's), and there all along, the sidebar open or not, so they don't
// move as it collapses. 0 otherwise, in fullscreen and off macOS. The
// toolbar's leading inset and the sidebar header's row move by as much
// (SetToolbarLeadingInset(), SidebarHeader).
int GetCaptionButtonsShift(const views::View* browser_view);

// Where |browser_view|'s caption buttons end, from the window's leading
// edge (upstream's BrowserFrameViewMac::GetCaptionButtonBounds(), moved by
// GetCaptionButtonsShift()). 0 off macOS.
int GetCaptionButtonsTrailingEdge(const views::View* browser_view);

// Moves |widget|'s caption buttons |shift| DIPs right of the system's spot.
// Only macOS has any.
void SetCaptionButtonsShift(views::Widget* widget, int shift);

// Has the system lay out |widget|'s caption buttons again. Only macOS has
// any.
void RelayoutCaptionButtons(views::Widget* widget);

// Where the system puts the leading caption button, from the window's
// leading edge. 0 off macOS.
int GetSystemCaptionButtonsInset();

// |widget|'s leading caption button, from the window's top left; empty
// without one. macOS only.
gfx::Rect GetCaptionButtonBoundsForTesting(views::Widget* widget);

// Translucency (docs/design/spaces.md, "Translucency"): where the window
// paints nothing, the system shows what's behind it, blurred (macOS's sidebar
// material, Windows 11's Acrylic backdrop).

// Whether this system can: macOS; Windows 11 22H2 and later, where the window
// has no redirection bitmap and DWM draws a system backdrop under it. Not
// Linux.
bool IsWindowBackdropSupported();

// IsFrameTranslucent() is in content_frame.h, for upstream's layout.

// Makes |browser_view|'s frame translucent or opaque. Turning it on shows the
// backdrop at once; turning it off has the frame painted opaque, and
// RemoveWindowBackdrop() then takes the backdrop away once that frame is on
// screen, so the window doesn't flash what's behind it.
void SetFrameTranslucent(views::View* browser_view, bool translucent);
void RemoveWindowBackdrop(views::Widget* widget);

// The platform's half: the backdrop under |widget|'s window, and the window
// and compositor not opaque, or back to opaque.
void SetWindowBackdrop(views::Widget* widget, bool on);

// A bubble's backdrop: what's behind |widget|'s window, blurred, in the
// material of the sidebar's (the frame's when translucent), under |bounds|
// (in the widget's coordinates, outside the bubble's own shadow) with
// |corner_radius| corners. It keeps its distance from the window's edges as
// the window resizes. Only macOS: Windows draws a system backdrop under a
// whole window, not a bubble's rounded part of one.
bool IsBubbleBackdropSupported();
void AddBubbleBackdrop(views::Widget* widget,
                       const gfx::Rect& bounds,
                       int corner_radius);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_FRAME_WINDOW_FRAME_H_
