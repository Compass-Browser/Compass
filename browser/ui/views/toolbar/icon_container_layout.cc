// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/toolbar/icon_container_layout.h"

#include <algorithm>
#include <vector>

#include "ui/views/view.h"

namespace compass {

DEFINE_UI_CLASS_PROPERTY_KEY(bool, kWrapsIconsKey, false)

IconContainerLayout::IconContainerLayout() = default;
IconContainerLayout::~IconContainerLayout() = default;

views::ProposedLayout IconContainerLayout::CalculateProposedLayout(
    const views::SizeBounds& size_bounds) const {
  const views::View* host = host_view();
  if (!host || !host->GetProperty(kWrapsIconsKey) ||
      !size_bounds.width().is_bounded()) {
    return FlexLayout::CalculateProposedLayout(size_bounds);
  }
  // Every icon at its size, on one line: its gaps and insets are the ones
  // upstream's settings give.
  views::ProposedLayout line =
      FlexLayout::CalculateProposedLayout(views::SizeBounds());
  const int width = size_bounds.width().value();
  std::vector<views::ChildLayout*> icons;
  for (views::ChildLayout& child : line.child_layouts) {
    if (child.visible && !child.bounds.IsEmpty()) {
      icons.push_back(&child);
    }
  }
  if (icons.empty() || line.host_size.width() <= width) {
    return FlexLayout::CalculateProposedLayout(size_bounds);
  }

  const int leading = icons.front()->bounds.x();
  const int trailing = line.host_size.width() - icons.back()->bounds.right();
  const int top = icons.front()->bounds.y();
  int bottom_inset = line.host_size.height();
  for (const views::ChildLayout* icon : icons) {
    bottom_inset = std::min(bottom_inset,
                            line.host_size.height() - icon->bounds.bottom());
  }
  // The gap before each icon on the line; between lines, the first one.
  std::vector<int> gaps(icons.size(), 0);
  for (size_t i = 1; i < icons.size(); ++i) {
    gaps[i] =
        std::max(0, icons[i]->bounds.x() - icons[i - 1]->bounds.right());
  }
  const int line_gap = icons.size() > 1 ? gaps[1] : 0;
  const int available = std::max(0, width - leading - trailing);

  // Fill lines in order; an icon too wide for any line still gets one.
  struct Line {
    size_t begin;
    size_t end;
    int width;
    int height;
  };
  std::vector<Line> lines;
  for (size_t i = 0; i < icons.size(); ++i) {
    const gfx::Size size = icons[i]->bounds.size();
    if (!lines.empty() &&
        lines.back().width + gaps[i] + size.width() <= available) {
      Line& current = lines.back();
      current.width += gaps[i] + size.width();
      current.height = std::max(current.height, size.height());
      current.end = i + 1;
    } else {
      lines.push_back({i, i + 1, size.width(), size.height()});
    }
  }

  int widest = 0;
  for (const Line& current : lines) {
    widest = std::max(widest, current.width);
  }
  int y = top;
  for (const Line& current : lines) {
    // Aligned to the trailing edge, as the one line is in the row.
    int x = leading + widest - current.width;
    for (size_t i = current.begin; i < current.end; ++i) {
      if (i > current.begin) {
        x += gaps[i];
      }
      gfx::Rect& bounds = icons[i]->bounds;
      bounds.set_origin(
          {x, y + (current.height - bounds.height()) / 2});
      x += bounds.width();
    }
    y += current.height + line_gap;
  }
  line.host_size =
      gfx::Size(leading + widest + trailing, y - line_gap + bottom_inset);
  return line;
}

}  // namespace compass
