// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/frame/pane_drag.h"

#include <algorithm>
#include <cstdlib>
#include <memory>

#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/sidebar/split_layout.h"
#include "compass/browser/ui/views/corner_radius.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/tabs/public/tab_interface.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/cursor/mojom/cursor_type.mojom-shared.h"
#include "ui/color/color_id.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/views/background.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"

namespace compass {

namespace {

// How far the pointer goes before a press becomes a drag.
constexpr int kDragThreshold = 6;
constexpr float kHighlightRadius = radius::kSm;

}  // namespace

PaneDrag::PaneDrag(BrowserView* browser_view, views::View* handle)
    : browser_view_(browser_view), handle_(handle) {}

PaneDrag::~PaneDrag() = default;

bool PaneDrag::OnMousePressed(const ui::MouseEvent& event) {
  if (!event.IsOnlyLeftMouseButton() || !GetNode(GetContainer())) {
    return false;
  }
  press_point_ = event.location();
  return true;
}

bool PaneDrag::OnMouseDragged(const ui::MouseEvent& event) {
  if (!press_point_) {
    return false;
  }
  if (!dragging_) {
    const gfx::Vector2d moved = event.location() - *press_point_;
    if (std::abs(moved.x()) < kDragThreshold &&
        std::abs(moved.y()) < kDragThreshold) {
      return true;
    }
    dragging_ = true;
  }
  MultiContentsView* view = browser_view_->multi_contents_view();
  gfx::Point point = event.location();
  views::View::ConvertPointToTarget(handle_, view, &point);
  target_ = FindTarget(point);
  ShowHighlight(target_);
  return true;
}

void PaneDrag::OnMouseReleased(const ui::MouseEvent& event) {
  Finish(/*drop=*/dragging_);
}

void PaneDrag::OnMouseCaptureLost() {
  Finish(/*drop=*/false);
}

ui::Cursor PaneDrag::GetCursor() const {
  if (dragging_) {
    return ui::Cursor(ui::mojom::CursorType::kGrabbing);
  }
  return GetNode(GetContainer()) ? ui::Cursor(ui::mojom::CursorType::kGrab)
                                 : ui::Cursor();
}

ContentsContainerView* PaneDrag::GetContainer() const {
  MultiContentsView* view = browser_view_->multi_contents_view();
  if (!view || !view->IsInSplitView()) {
    return nullptr;
  }
  for (ContentsContainerView* container : view->contents_container_views()) {
    if (container->GetVisible() && container->Contains(handle_)) {
      return container;
    }
  }
  return nullptr;
}

SidebarNode* PaneDrag::GetNode(ContentsContainerView* container) const {
  content::WebContents* contents =
      container ? container->contents_view()->web_contents() : nullptr;
  tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  WindowFeatures* features = WindowFeatures::From(browser_view_->browser());
  if (!tab || !features || !features->has_tab_strip_bridge()) {
    return nullptr;
  }
  SidebarNode* node = features->tab_strip_bridge().GetShownNode(tab);
  if (!node || !node->parent() ||
      node->parent()->type() != SidebarNode::Type::kSplit ||
      !features->space_model().Contains(node)) {
    return nullptr;
  }
  return node;
}

std::optional<PaneDrag::Target> PaneDrag::FindTarget(
    const gfx::Point& point) const {
  ContentsContainerView* dragged_container = GetContainer();
  SidebarNode* dragged = GetNode(dragged_container);
  if (!dragged) {
    return std::nullopt;
  }
  MultiContentsView* view = browser_view_->multi_contents_view();
  for (ContentsContainerView* container : view->contents_container_views()) {
    if (container == dragged_container || !container->GetVisible() ||
        !container->bounds().Contains(point)) {
      continue;
    }
    SidebarNode* pane = GetNode(container);
    if (!pane || pane->parent() != dragged->parent()) {
      return std::nullopt;
    }
    const SidebarNode& split = *pane->parent();
    Target target;
    target.pane = pane;
    const gfx::Rect bounds = container->bounds();
    switch (GetSplitLayout(split)) {
      case SidebarNode::SplitLayout::kGrid:
        // In its place, the two swapping.
        target.swap = true;
        target.highlight = bounds;
        return target;
      case SidebarNode::SplitLayout::kSideBySide:
      case SidebarNode::SplitLayout::kStacked: {
        const bool row = GetSplitLayout(split) ==
                         SidebarNode::SplitLayout::kSideBySide;
        // Bounds and the point are mirrored alike right to left, so the
        // first half is the leading one.
        const bool before = row ? point.x() < bounds.CenterPoint().x()
                                : point.y() < bounds.CenterPoint().y();
        // As SpaceModel::Move() counts: without the dragged pane.
        size_t index = split.GetIndexOf(pane);
        if (split.GetIndexOf(dragged) < index) {
          --index;
        }
        target.index = before ? index : index + 1;
        gfx::Rect half = bounds;
        if (row) {
          half.set_width(bounds.width() / 2);
          if (!before) {
            half.set_x(bounds.x() + bounds.width() - half.width());
          }
        } else {
          half.set_height(bounds.height() / 2);
          if (!before) {
            half.set_y(bounds.y() + bounds.height() - half.height());
          }
        }
        target.highlight = half;
        return target;
      }
    }
  }
  return std::nullopt;
}

void PaneDrag::ShowHighlight(const std::optional<Target>& target) {
  MultiContentsView* view = browser_view_->multi_contents_view();
  if (!target) {
    if (highlight_.view()) {
      highlight_.view()->SetVisible(false);
    }
    return;
  }
  if (!highlight_.view()) {
    auto highlight = std::make_unique<views::View>();
    highlight->SetProperty(views::kViewIgnoredByLayoutKey, true);
    highlight->SetCanProcessEventsWithinSubtree(false);
    highlight->SetPaintToLayer();
    highlight->layer()->SetFillsBoundsOpaquely(false);
    highlight->SetBackground(views::CreateRoundedRectBackground(
        ui::kColorFocusableBorderFocused, kHighlightRadius));
    highlight->layer()->SetOpacity(0.25f);
    highlight_.SetView(view->AddChildView(std::move(highlight)));
  }
  highlight_.view()->SetBoundsRect(target->highlight);
  highlight_.view()->SetVisible(true);
}

void PaneDrag::Finish(bool drop) {
  const std::optional<Target> target = drop ? target_ : std::nullopt;
  SidebarNode* dragged = drop ? GetNode(GetContainer()) : nullptr;
  press_point_.reset();
  dragging_ = false;
  target_.reset();
  if (views::View* highlight = highlight_.view()) {
    highlight_.SetView(nullptr);
    if (highlight->parent()) {
      highlight->parent()->RemoveChildViewT(highlight);
    }
  }
  WindowFeatures* features =
      dragged ? WindowFeatures::From(browser_view_->browser()) : nullptr;
  if (!target || !features) {
    return;
  }
  SpaceModel& space = features->space_model();
  SidebarNode* split = dragged->parent();
  SidebarNode* pane = target->pane;
  if (!space.Contains(pane) || pane->parent() != split) {
    return;
  }
  if (target->swap) {
    // Each where the other was: the later one goes to the earlier place,
    // then the earlier one to the later place.
    const size_t a = split->GetIndexOf(dragged);
    const size_t b = split->GetIndexOf(pane);
    SidebarNode* first = a < b ? dragged : pane;
    SidebarNode* second = a < b ? pane : dragged;
    space.Move(second, split, std::min(a, b));
    space.Move(first, split, std::max(a, b));
    return;
  }
  space.Move(dragged, split,
             std::min(target->index, split->children().size() - 1));
}

}  // namespace compass
