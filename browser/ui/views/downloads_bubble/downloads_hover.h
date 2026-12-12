// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_DOWNLOADS_BUBBLE_DOWNLOADS_HOVER_H_
#define COMPASS_BROWSER_UI_VIEWS_DOWNLOADS_BUBBLE_DOWNLOADS_HOVER_H_

#include <optional>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "ui/events/event_handler.h"
#include "ui/gfx/geometry/point.h"

class BrowserWindowInterface;
class PrefService;

namespace views {
class View;
class Widget;
}  // namespace views

namespace compass::downloads_bubble {

// Resting the pointer on the downloads button opens the downloads bubble, so
// a file can be dragged out without a click (docs/design/downloads-bubble.md,
// "On hover", #23). A bubble opened that way closes once the pointer has
// left the button and the bubble for a moment, unless a file is being dragged
// out of it or one of its menus is open. One opened by a click stays, as
// before. Installed on the view holding the button (the sidebar
// header's pinned actions), whose descendants' mouse events it sees.
class DownloadsHoverOpener : public ui::EventHandler {
 public:
  // How long the pointer rests on the button before the bubble opens, and
  // how long it can be away from both before one opened that way closes.
  static constexpr base::TimeDelta kOpenDelay = base::Milliseconds(500);
  static constexpr base::TimeDelta kCloseDelay = base::Milliseconds(400);

  using ButtonGetter = base::RepeatingCallback<views::View*()>;

  DownloadsHoverOpener(BrowserWindowInterface* browser,
                       PrefService* prefs,
                       views::View* host,
                       ButtonGetter downloads_button);
  DownloadsHoverOpener(const DownloadsHoverOpener&) = delete;
  DownloadsHoverOpener& operator=(const DownloadsHoverOpener&) = delete;
  ~DownloadsHoverOpener() override;

  // The downloads bubble anchored to |button|, upstream's or Compass's with
  // no recent downloads, if one is showing.
  static views::Widget* FindBubble(views::View* button);

  // ui::EventHandler:
  void OnMouseEvent(ui::MouseEvent* event) override;

  // Where tests say the pointer is (headless, there's no real one).
  void SetCursorPointForTesting(
      base::RepeatingCallback<gfx::Point()> cursor_point) {
    cursor_point_ = std::move(cursor_point);
  }

 private:
  bool Enabled() const;
  void Open();
  // While a bubble opened by hovering shows: closes it once the pointer has
  // been away long enough.
  void Watch();
  gfx::Point CursorPoint() const;

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<PrefService> prefs_;
  raw_ptr<views::View> host_;
  ButtonGetter downloads_button_;
  base::OneShotTimer open_timer_;
  base::RepeatingTimer watch_timer_;
  base::TimeTicks opened_at_;
  std::optional<base::TimeTicks> away_since_;
  base::RepeatingCallback<gfx::Point()> cursor_point_;
};

}  // namespace compass::downloads_bubble

#endif  // COMPASS_BROWSER_UI_VIEWS_DOWNLOADS_BUBBLE_DOWNLOADS_HOVER_H_
