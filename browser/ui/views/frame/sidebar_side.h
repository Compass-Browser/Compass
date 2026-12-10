// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_FRAME_SIDEBAR_SIDE_H_
#define COMPASS_BROWSER_UI_VIEWS_FRAME_SIDEBAR_SIDE_H_

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "components/prefs/pref_change_registrar.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/view_observer.h"

class BrowserWindowInterface;

namespace views {
class View;
}  // namespace views

namespace compass {

// Which side of the window the sidebar is on (prefs::kSidebarOnRight; #25).
// On the right, the browser view is mirrored, as it is in a right-to-left
// language, but only where its parts go, not what they show: upstream's
// layout, written in leading and trailing terms, then puts the sidebar on the
// right, the card on its left and the side panel on the window's left, with
// their animations, corners and resize handles, while the toolbar, the
// sidebar's page and the pages read as always. The region, the side panel
// and their resize areas are mirrored too, so their handles face the page
// and dragging them goes the right way. Owned by the WindowFrame. See
// docs/design/window-frame.md, "Sidebar on the right".
class SidebarSide : public views::ViewObserver {
 public:
  // |region| is the vertical tab strip region, in the browser view.
  // |on_changed| runs after the window is laid out on its new side.
  SidebarSide(views::View* region,
              BrowserWindowInterface* browser,
              base::RepeatingClosure on_changed);
  SidebarSide(const SidebarSide&) = delete;
  SidebarSide& operator=(const SidebarSide&) = delete;
  ~SidebarSide() override;

  // views::ViewObserver:
  void OnChildViewAdded(views::View* observed_view,
                        views::View* child) override;
  void OnViewIsDeleting(views::View* observed_view) override;

 private:
  void OnPrefChanged();
  // Mirrors the browser view and its parts, or not, as the setting says.
  // Returns whether anything changed.
  bool Apply();

  raw_ptr<views::View> region_;
  raw_ptr<views::View> browser_view_;
  base::RepeatingClosure on_changed_;
  PrefChangeRegistrar pref_change_registrar_;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
};

// IsSidebarOnOtherSide() and the caption buttons' width over the sidebar are
// in content_frame.h, for upstream's layout.

// |arrow|, for a bubble from the sidebar (or the toolbar's address field) in
// |view|'s window, which opens toward the page: mirrored while the sidebar is
// on the other side, so it opens leftward from a sidebar on the right.
views::BubbleBorder::Arrow GetArrowTowardPage(const views::View* view,
                                              views::BubbleBorder::Arrow arrow);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_FRAME_SIDEBAR_SIDE_H_
