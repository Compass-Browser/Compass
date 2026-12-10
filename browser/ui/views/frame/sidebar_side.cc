// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/frame/sidebar_side.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/side_panel/side_panel.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/views/sidebar/compass_sidebar_view.h"
#include "components/prefs/pref_service.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/base/class_property.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace compass {

namespace {

// On the region: SetSidebarTrailingCaptionWidth().
DEFINE_UI_CLASS_PROPERTY_KEY(int, kTrailingCaptionWidthKey, 0)

// Mirrors |view|, and puts its children where that shows them now: views
// place their layers and native views (the pages) as their bounds change,
// and a child's bounds in |view| stay the same mirrored or not.
bool SetMirrored(views::View* view, bool mirrored) {
  if (!view || view->GetMirrored() == mirrored) {
    return false;
  }
  view->SetMirrored(mirrored);
  for (views::View* child : view->children()) {
    const gfx::Rect bounds = child->bounds();
    child->SetBoundsRect(bounds + gfx::Vector2d(1, 0));
    child->SetBoundsRect(bounds);
  }
  view->SchedulePaint();
  return true;
}

// |view| and its resize areas: they turn a drag into a width by the
// direction their view is laid out in (views::ResizeArea, patch).
bool SetMirroredWithResizeAreas(views::View* view, bool mirrored) {
  if (!view) {
    return false;
  }
  bool changed = SetMirrored(view, mirrored);
  for (views::View* child : view->children()) {
    if (views::IsViewClass<views::ResizeArea>(child)) {
      changed |= SetMirrored(child, mirrored);
    }
  }
  return changed;
}

// The sidebar's page leaves the resize area's edge to it (Aura).
void UpdateResizeEdges(views::View* view) {
  if (auto* sidebar = views::AsViewClass<CompassSidebarView>(view)) {
    sidebar->UpdateResizeEdge();
    return;
  }
  for (views::View* child : view->children()) {
    UpdateResizeEdges(child);
  }
}

}  // namespace

SidebarSide::SidebarSide(views::View* region,
                         BrowserWindowInterface* browser,
                         base::RepeatingClosure on_changed)
    : region_(region),
      browser_view_(region->parent()),
      on_changed_(std::move(on_changed)) {
  pref_change_registrar_.Init(browser->GetProfile()->GetPrefs());
  pref_change_registrar_.Add(
      prefs::kSidebarOnRight,
      base::BindRepeating(&SidebarSide::OnPrefChanged, base::Unretained(this)));
  // The side panel may come later.
  view_observation_.Observe(browser_view_);
  Apply();
}

SidebarSide::~SidebarSide() = default;

void SidebarSide::OnChildViewAdded(views::View* observed_view,
                                   views::View* child) {
  if (views::IsViewClass<SidePanel>(child)) {
    Apply();
  }
}

void SidebarSide::OnViewIsDeleting(views::View* observed_view) {
  view_observation_.Reset();
  browser_view_ = nullptr;
  region_ = nullptr;
}

void SidebarSide::OnPrefChanged() {
  if (!Apply()) {
    return;
  }
  browser_view_->InvalidateLayout();
  region_->InvalidateLayout();
  browser_view_->SchedulePaint();
  on_changed_.Run();
}

bool SidebarSide::Apply() {
  auto* browser_view = views::AsViewClass<BrowserView>(browser_view_.get());
  if (!browser_view || !region_) {
    return false;
  }
  const bool on_other_side =
      browser_view->GetProfile()->GetPrefs()->GetBoolean(
          prefs::kSidebarOnRight);
  // Against the UI's direction for the other side; as the UI otherwise,
  // which is the default for views that were never set.
  const bool mirrored = base::i18n::IsRTL() != on_other_side;
  bool changed = SetMirrored(browser_view, mirrored);
  changed |= SetMirroredWithResizeAreas(region_, mirrored);
  changed |= SetMirroredWithResizeAreas(browser_view->side_panel(), mirrored);
  if (changed) {
    UpdateResizeEdges(region_);
  }
  return changed;
}

bool IsSidebarOnOtherSide(const views::View* view) {
  for (; view; view = view->parent()) {
    if (views::IsViewClass<BrowserView>(view)) {
      return view->GetMirrored() != base::i18n::IsRTL();
    }
  }
  return false;
}

void SetSidebarTrailingCaptionWidth(views::View* region, int width) {
  if (region->GetProperty(kTrailingCaptionWidthKey) == width) {
    return;
  }
  region->SetProperty(kTrailingCaptionWidthKey, width);
  // The header lays its top row out again; during layout, as upstream's
  // SetCaptionButtonWidthForLayout().
  for (views::View* child : region->children()) {
    child->InvalidateLayout(/*avoid_propagate_during_layout=*/true);
  }
}

int GetSidebarTrailingCaptionWidth(const views::View* region) {
  return region ? region->GetProperty(kTrailingCaptionWidthKey) : 0;
}

views::BubbleBorder::Arrow GetArrowTowardPage(
    const views::View* view,
    views::BubbleBorder::Arrow arrow) {
  return IsSidebarOnOtherSide(view)
             ? views::BubbleBorder::horizontal_mirror(arrow)
             : arrow;
}

}  // namespace compass
