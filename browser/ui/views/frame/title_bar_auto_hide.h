// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_FRAME_TITLE_BAR_AUTO_HIDE_H_
#define COMPASS_BROWSER_UI_VIEWS_FRAME_TITLE_BAR_AUTO_HIDE_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/events/event_observer.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserWindowInterface;

namespace gfx {
class Point;
}  // namespace gfx

namespace views {
class EventMonitor;
class View;
}  // namespace views

namespace compass {

// "Auto-hide the title bar" (prefs::kAutoHideTitleBar): Windows, and macOS
// with the sidebar on the right, where the traffic lights are over the card
// too. The page's card goes up to the frame's top edge, where the strip
// under the caption buttons was, and the buttons hide; at the window's top
// edge, beside the sidebar, they fade in over the card's top corner on a
// panel of the frame's color, as the collapsed sidebar shows on hover over
// the page, and fade out once the pointer has left them. Not in fullscreen,
// where upstream hides them anyway. Owned by the WindowFrame. See
// docs/design/window-frame.md, "Auto-hiding the title bar".
class TitleBarAutoHide : public ui::EventObserver,
                         public views::ViewObserver,
                         public views::WidgetObserver {
 public:
  // |region| is the vertical tab strip region, in the browser view.
  TitleBarAutoHide(views::View* region, BrowserWindowInterface* browser);
  TitleBarAutoHide(const TitleBarAutoHide&) = delete;
  TitleBarAutoHide& operator=(const TitleBarAutoHide&) = delete;
  ~TitleBarAutoHide() override;

  // Whether the setting is on for this window (and it isn't fullscreen; on
  // macOS, the sidebar is on the right and the toolbar isn't shown).
  bool IsEnabled() const;

  // Whether the caption buttons show: always with the setting off; with it
  // on, only while revealed (or fading out).
  bool AreCaptionButtonsShown() const;

  // Windows: gives the frame view's button container the panel (with the
  // setting on) or none, and its opacity while hidden, if it doesn't have
  // them yet: the frame view may make it after this attaches. macOS: places
  // the panel under the traffic lights, and hides both while hidden. Cheap;
  // the WindowFrame calls it as the region lays out.
  void UpdateContainer();

  // Shows or hides them at once, as the pointer would, without the delays
  // and fades.
  void SetRevealedForTesting(bool revealed);

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override;

  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* observed_view) override;
  void OnViewRemovedFromWidget(views::View* observed_view) override;
  void OnViewIsDeleting(views::View* observed_view) override;

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  void OnPrefChanged();

  // Follows the browser view to its widget (a profile switch brings it to
  // another one).
  void AttachToWidget();
  void DetachFromWidget();

  // Whether |screen_point| is where the buttons show: the top edge beside
  // the sidebar, or, while they show, the buttons themselves.
  bool IsInRevealZone(const gfx::Point& screen_point) const;

  // The pointer's checks: whether to reveal after a moment at the edge, and
  // whether to hide once it's been away a moment.
  void OnRevealTimer();
  void OnPollTimer();

  void Reveal(bool animate);
  void Hide(bool animate);
  void OnHidden();

  // The upstream frame view's caption button container, in |widget_|.
  views::View* GetCaptionButtonContainer() const;

  // What fades: the container (Windows) or the panel (macOS).
  views::View* GetFadeView() const;

#if BUILDFLAG(IS_MAC)
  // UpdateContainer().
  void UpdatePanel();
#endif

  // UpdateContainer(), and has the frame view and the browser view lay out
  // again: the card's top and the buttons' visibility follow.
  void UpdateFrame();

  raw_ptr<views::View> region_;
  raw_ptr<views::View> browser_view_;
  const raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<views::Widget> widget_ = nullptr;
  PrefChangeRegistrar pref_change_registrar_;
  bool enabled_pref_ = false;
  // Shown, or fading out.
  bool revealed_ = false;
  // Polls since the pointer left the zone.
  int polls_outside_ = 0;
#if BUILDFLAG(IS_MAC)
  // Under the traffic lights while they show, in the browser view (the
  // system draws them over the window's views).
  raw_ptr<views::View> panel_ = nullptr;
  // Whether the traffic lights were left hidden, for the WindowFrame to set
  // again once the setting no longer applies.
  bool hid_caption_buttons_ = false;
#endif
  std::unique_ptr<views::EventMonitor> event_monitor_;
  base::OneShotTimer reveal_timer_;
  base::RepeatingTimer poll_timer_;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::WeakPtrFactory<TitleBarAutoHide> weak_factory_{this};
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_FRAME_TITLE_BAR_AUTO_HIDE_H_
