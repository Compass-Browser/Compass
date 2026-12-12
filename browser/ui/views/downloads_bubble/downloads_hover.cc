// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/downloads_bubble/downloads_hover.h"

#include "base/functional/bind.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/download/bubble/download_toolbar_ui_controller.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "components/prefs/pref_service.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/menu/menu_controller.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

namespace compass::downloads_bubble {

namespace {

// How long to wait for a bubble that opens asynchronously (Compass's own
// anchors through PinnedToolbarActions::GetBubbleAnchorAsync()).
constexpr base::TimeDelta kOpeningGrace = base::Seconds(1);
constexpr base::TimeDelta kWatchInterval = base::Milliseconds(100);

}  // namespace

DownloadsHoverOpener::DownloadsHoverOpener(BrowserWindowInterface* browser,
                                           PrefService* prefs,
                                           views::View* host,
                                           ButtonGetter downloads_button)
    : browser_(browser),
      prefs_(prefs),
      host_(host),
      downloads_button_(std::move(downloads_button)) {
  host_->AddPreTargetHandler(this);
}

DownloadsHoverOpener::~DownloadsHoverOpener() {
  host_->RemovePreTargetHandler(this);
}

// static
views::Widget* DownloadsHoverOpener::FindBubble(views::View* button) {
  if (!button || !button->GetWidget()) {
    return nullptr;
  }
  for (views::Widget* widget : views::Widget::GetAllOwnedWidgets(
           button->GetWidget()->GetNativeView())) {
    if (widget->IsClosed() || !widget->widget_delegate()) {
      continue;
    }
    views::BubbleDialogDelegate* bubble =
        widget->widget_delegate()->AsBubbleDialogDelegate();
    if (bubble && bubble->GetAnchorView() &&
        button->Contains(bubble->GetAnchorView())) {
      return widget;
    }
  }
  return nullptr;
}

gfx::Point DownloadsHoverOpener::CursorPoint() const {
  return cursor_point_ ? cursor_point_.Run()
                       : display::Screen::Get()->GetCursorScreenPoint();
}

bool DownloadsHoverOpener::Enabled() const {
  return prefs_->GetBoolean(prefs::kDownloadsOpenOnHover);
}

void DownloadsHoverOpener::OnMouseEvent(ui::MouseEvent* event) {
  views::View* button = downloads_button_.Run();
  if (!button || !Enabled()) {
    open_timer_.Stop();
    return;
  }
  auto* target = static_cast<views::View*>(event->target());
  const bool over = target && button->Contains(target);
  switch (event->type()) {
    case ui::EventType::kMouseEntered:
    case ui::EventType::kMouseMoved:
      if (!over) {
        open_timer_.Stop();
      } else if (!open_timer_.IsRunning() && !FindBubble(button)) {
        open_timer_.Start(FROM_HERE, kOpenDelay,
                          base::BindOnce(&DownloadsHoverOpener::Open,
                                         base::Unretained(this)));
      }
      break;
    case ui::EventType::kMouseExited:
      if (over) {
        open_timer_.Stop();
      }
      break;
    case ui::EventType::kMousePressed:
      // A click opens or closes it as usual, and keeps it.
      open_timer_.Stop();
      watch_timer_.Stop();
      break;
    default:
      break;
  }
}

void DownloadsHoverOpener::Open() {
  views::View* button = downloads_button_.Run();
  if (!button || !button->IsDrawn() || FindBubble(button) ||
      !button->GetBoundsInScreen().Contains(
          CursorPoint())) {
    return;
  }
  DownloadToolbarUIController* controller =
      DownloadToolbarUIController::From(browser_);
  if (!controller) {
    return;
  }
  controller->InvokeUI();
  opened_at_ = base::TimeTicks::Now();
  away_since_.reset();
  watch_timer_.Start(FROM_HERE, kWatchInterval,
                     base::BindRepeating(&DownloadsHoverOpener::Watch,
                                         base::Unretained(this)));
}

void DownloadsHoverOpener::Watch() {
  views::View* button = downloads_button_.Run();
  views::Widget* bubble = FindBubble(button);
  if (!bubble) {
    if (base::TimeTicks::Now() - opened_at_ > kOpeningGrace) {
      watch_timer_.Stop();
    }
    return;
  }
  // A drag out of it, or one of its menus, keeps it while they last.
  if (bubble->dragged_view() || views::MenuController::GetActiveInstance()) {
    away_since_.reset();
    return;
  }
  // The button, the bubble, and the gap between them.
  gfx::Rect zone = button->GetBoundsInScreen();
  zone.Union(bubble->GetWindowBoundsInScreen());
  if (zone.Contains(CursorPoint())) {
    away_since_.reset();
    return;
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  if (!away_since_) {
    away_since_ = now;
    return;
  }
  if (now - *away_since_ >= kCloseDelay) {
    watch_timer_.Stop();
    bubble->Close();
  }
}

}  // namespace compass::downloads_bubble
