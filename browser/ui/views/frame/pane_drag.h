// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_FRAME_PANE_DRAG_H_
#define COMPASS_BROWSER_UI_VIEWS_FRAME_PANE_DRAG_H_

#include <optional>

#include "base/memory/raw_ptr.h"
#include "ui/base/cursor/cursor.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view_tracker.h"

class BrowserView;
class ContentsContainerView;

namespace ui {
class MouseEvent;
}  // namespace ui

namespace views {
class View;
}  // namespace views

namespace compass {

class SidebarNode;

// Dragging a split's pane by its mini toolbar, on the page
// (docs/design/sidebar.md, "Split layouts", issue #33). Over another pane a
// highlight shows where it goes: before or after that pane, along the
// split's row or column, or in its place in a grid, the two swapping.
// Dropped there, its sidebar entry moves, and the window follows. The mini
// toolbar (patches/) hands its mouse events here.
class PaneDrag {
 public:
  PaneDrag(BrowserView* browser_view, views::View* handle);
  PaneDrag(const PaneDrag&) = delete;
  PaneDrag& operator=(const PaneDrag&) = delete;
  ~PaneDrag();

  // As views::View's; |event| in the handle's coordinates.
  bool OnMousePressed(const ui::MouseEvent& event);
  bool OnMouseDragged(const ui::MouseEvent& event);
  void OnMouseReleased(const ui::MouseEvent& event);
  void OnMouseCaptureLost();
  ui::Cursor GetCursor() const;

 private:
  // Where a drop would go: the place among the split's panes (as
  // SpaceModel::Move() counts it, the dragged one left out), whether the
  // two swap, and the highlight's bounds in the MultiContentsView.
  struct Target {
    raw_ptr<SidebarNode> pane;
    size_t index = 0;
    bool swap = false;
    gfx::Rect highlight;
  };

  // The pane container the handle is in, and its split entry's pane node.
  ContentsContainerView* GetContainer() const;
  SidebarNode* GetNode(ContentsContainerView* container) const;
  std::optional<Target> FindTarget(const gfx::Point& point) const;
  void ShowHighlight(const std::optional<Target>& target);
  void Finish(bool drop);

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<views::View> handle_;
  std::optional<gfx::Point> press_point_;
  bool dragging_ = false;
  std::optional<Target> target_;
  // Over the MultiContentsView while dragging; owned by it.
  views::ViewTracker highlight_;
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_FRAME_PANE_DRAG_H_
