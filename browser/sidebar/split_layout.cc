// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sidebar/split_layout.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "compass/browser/sidebar/space_model.h"

namespace compass {

using Layout = SidebarNode::SplitLayout;

Layout GetSplitLayout(const SidebarNode& split) {
  if (split.type() != SidebarNode::Type::kSplit) {
    return Layout::kSideBySide;
  }
  if (split.split_layout() == Layout::kGrid && split.children().size() < 3) {
    return Layout::kSideBySide;
  }
  return split.split_layout();
}

std::vector<double> GetSplitFractions(const SidebarNode& split) {
  const Layout layout = GetSplitLayout(split);
  const size_t count =
      layout == Layout::kGrid ? 2 : std::max<size_t>(split.children().size(), 1);
  // A grid's layout came from a split of three or more, so its shares are
  // its own; a row's or column's fit only as many panes as they were set
  // for.
  std::vector<double> shares =
      split.split_layout() == layout ? split.split_shares()
                                     : std::vector<double>();
  if (shares.size() != count) {
    return std::vector<double>(count, 1.0 / count);
  }
  const double total = std::accumulate(shares.begin(), shares.end(), 0.0);
  for (double& share : shares) {
    share /= layout == Layout::kGrid ? 100 : total;
  }
  return shares;
}

std::vector<double> NormalizeSplitShares(Layout layout,
                                         std::vector<double> shares) {
  for (double share : shares) {
    if (!std::isfinite(share) || share <= 0) {
      return {};
    }
  }
  if (layout == Layout::kGrid) {
    if (shares.size() != 2) {
      return {};
    }
    for (double share : shares) {
      if (share < kMinSplitShare || share > 100 - kMinSplitShare) {
        return {};
      }
    }
    return shares;
  }
  if (shares.size() < 2 || shares.size() > kMaxSplitPanes) {
    return {};
  }
  // Shares that already add up to 100 (give or take a float's error, as
  // they come from sync) stay as they are.
  const double total = std::accumulate(shares.begin(), shares.end(), 0.0);
  const double scale = std::abs(total - 100) < 0.01 ? 1 : 100 / total;
  for (double& share : shares) {
    share *= scale;
    // Shares rounded to a tenth may leave one a hair under the limit.
    if (share < kMinSplitShare - 0.05) {
      return {};
    }
  }
  return shares;
}

std::vector<double> SplitSharesFromFractions(
    const std::vector<double>& fractions) {
  std::vector<double> shares;
  for (double fraction : fractions) {
    shares.push_back(std::round(fraction * 1000) / 10);
  }
  return shares;
}

}  // namespace compass
