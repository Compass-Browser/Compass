// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_TOOLBAR_ICON_CONTAINER_LAYOUT_H_
#define COMPASS_BROWSER_UI_VIEWS_TOOLBAR_ICON_CONTAINER_LAYOUT_H_

#include "ui/base/class_property.h"
#include "ui/views/layout/flex_layout.h"

namespace compass {

// Set on a toolbar icon container (upstream's ToolbarIconContainerView, e.g.
// the extensions) to wrap its icons onto more lines when they don't fit the
// width it's given, instead of dropping the ones that don't fit. The
// sidebar's row of pinned extensions under the address pill sets it
// (docs/design/command-bar.md, "Pinned extensions' row"). Invalidate the
// container's layout after changing it.
extern const ui::ClassProperty<bool>* const kWrapsIconsKey;

// The layout upstream's ToolbarIconContainerView gives its icons (see
// patches/chrome-browser-ui-views-toolbar-toolbar_icon_container_view.cc.patch):
// upstream's FlexLayout, which it configures, unless the container has
// kWrapsIconsKey and its icons don't fit on one line. Then every icon shows,
// in its order, in lines as wide as the width allows, each line aligned to
// the trailing edge, with the gaps and insets the one-line layout has.
class IconContainerLayout : public views::FlexLayout {
 public:
  IconContainerLayout();
  IconContainerLayout(const IconContainerLayout&) = delete;
  IconContainerLayout& operator=(const IconContainerLayout&) = delete;
  ~IconContainerLayout() override;

 protected:
  // views::FlexLayout:
  views::ProposedLayout CalculateProposedLayout(
      const views::SizeBounds& size_bounds) const override;
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_TOOLBAR_ICON_CONTAINER_LAYOUT_H_
