// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_SIDEBAR_SPLIT_LAYOUT_H_
#define COMPASS_BROWSER_SIDEBAR_SPLIT_LAYOUT_H_

#include <vector>

#include "compass/browser/sidebar/sidebar_node.h"

namespace compass {

// Split layouts (docs/design/sidebar.md, "Split layouts", issue #33): how a
// split's panes are laid out, and their sizes, shared by the desktop and
// Android. iOS has the same rules in SplitLayout.swift.

// The smallest share a pane, a grid's column or a grid's row gets, in
// percent.
inline constexpr double kMinSplitShare = 10;

// The layout |split| shows: its own, but a grid of two panes shows side by
// side.
SidebarNode::SplitLayout GetSplitLayout(const SidebarNode& split);

// |split|'s pane sizes for the layout it shows, as fractions of its length
// that add up to 1: one per pane in a row or a column; the first column's
// width and the first row's height in a grid. Equal sizes when it has none,
// or none that fit its panes.
std::vector<double> GetSplitFractions(const SidebarNode& split);

// |shares| (in percent) cleaned up for |layout|: a row's or column's scaled
// to add up to 100, with each at least kMinSplitShare. Empty when they
// can't be: not finite or not positive, too few, too many (more than
// kMaxSplitPanes, or other than two for a grid), or one too small.
std::vector<double> NormalizeSplitShares(SidebarNode::SplitLayout layout,
                                         std::vector<double> shares);

// |fractions| (as GetSplitFractions() gives them) as shares in percent,
// rounded to a tenth.
std::vector<double> SplitSharesFromFractions(
    const std::vector<double>& fractions);

}  // namespace compass

#endif  // COMPASS_BROWSER_SIDEBAR_SPLIT_LAYOUT_H_
