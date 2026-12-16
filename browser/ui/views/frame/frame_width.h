// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_FRAME_FRAME_WIDTH_H_
#define COMPASS_BROWSER_UI_VIEWS_FRAME_FRAME_WIDTH_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/events/event_observer.h"
#include "ui/views/view_observer.h"

class BrowserWindowInterface;

namespace views {
class EventMonitor;
class View;
}  // namespace views

namespace compass {

// The frame's width ("Page frame", prefs::kFrameWidth): lays the window out
// again when it changes, and with a frame thinner than the collapsed
// sidebar, whose trailing part the card then overlaps, keeps the whole
// collapsed sidebar a place to hover: the page under the pointer takes its
// mouse events there, so this watches the window's and tells the region, as
// its own would. Owned by the WindowFrame. See docs/design/window-frame.md,
// "Frame width".
class FrameWidth : public ui::EventObserver, public views::ViewObserver {
 public:
  // |region| is the vertical tab strip region, in the browser view.
  // |on_changed| runs after the window is laid out at a new width.
  FrameWidth(views::View* region,
             BrowserWindowInterface* browser,
             base::RepeatingClosure on_changed);
  FrameWidth(const FrameWidth&) = delete;
  FrameWidth& operator=(const FrameWidth&) = delete;
  ~FrameWidth() override;

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override;

  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* observed_view) override;
  void OnViewBoundsChanged(views::View* observed_view) override;
  void OnViewRemovedFromWidget(views::View* observed_view) override;
  void OnViewIsDeleting(views::View* observed_view) override;

 private:
  void OnPrefChanged();

  // Watches the window's mouse moves while the frame is thinner than the
  // collapsed sidebar, and not otherwise.
  void UpdateEventMonitor();

  raw_ptr<views::View> region_;
  raw_ptr<views::View> browser_view_;
  base::RepeatingClosure on_changed_;
  // The frame's width when last laid out for (GetContentFrameInset()).
  int inset_ = 0;
  PrefChangeRegistrar pref_change_registrar_;
  std::unique_ptr<views::EventMonitor> event_monitor_;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_FRAME_FRAME_WIDTH_H_
