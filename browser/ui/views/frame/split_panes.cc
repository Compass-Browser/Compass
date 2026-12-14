// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/frame/split_panes.h"

#include <utility>

#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/sidebar/split_layout.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/tabs/public/tab_interface.h"

namespace compass {

namespace {

// The split entry |tab| shows in, in |browser|'s space, or null.
SidebarNode* FindSplit(BrowserWindowInterface* browser,
                       const tabs::TabInterface* tab) {
  WindowFeatures* features = browser ? WindowFeatures::From(browser) : nullptr;
  if (!tab || !features || !features->has_tab_strip_bridge()) {
    return nullptr;
  }
  SidebarNode* node = features->tab_strip_bridge().GetShownNode(tab);
  SidebarNode* split = node ? node->parent() : nullptr;
  if (!split || split->type() != SidebarNode::Type::kSplit ||
      !features->space_model().Contains(split)) {
    return nullptr;
  }
  return split;
}

}  // namespace

SplitPanes::SplitPanes() = default;
SplitPanes::SplitPanes(const SplitPanes&) = default;
SplitPanes& SplitPanes::operator=(const SplitPanes&) = default;
SplitPanes::~SplitPanes() = default;

SplitPanesSource::SplitPanesSource(BrowserWindowInterface* browser,
                                   base::RepeatingClosure on_change)
    : browser_(browser), on_change_(std::move(on_change)) {}

SplitPanesSource::~SplitPanesSource() = default;

std::optional<SplitPanes> SplitPanesSource::Get(
    const tabs::TabInterface* tab) const {
  Subscribe();
  const SidebarNode* split = FindSplit(browser_, tab);
  if (!split) {
    return std::nullopt;
  }
  SplitPanes panes;
  panes.layout = GetSplitLayout(*split);
  panes.fractions = GetSplitFractions(*split);
  panes.panes = split->children().size();
  return panes;
}

void SplitPanesSource::SetFractions(const tabs::TabInterface* tab,
                                    const std::vector<double>& fractions) {
  SidebarNode* split = FindSplit(browser_, tab);
  // A grid down to two panes shows as a row; its sizes aren't a grid's.
  if (!split || split->split_layout() != GetSplitLayout(*split)) {
    return;
  }
  WindowFeatures::From(browser_)->space_model().SetSplitLayout(
      split, GetSplitLayout(*split), SplitSharesFromFractions(fractions));
}

void SplitPanesSource::Subscribe() const {
  if (subscription_) {
    return;
  }
  if (WindowFeatures* features = WindowFeatures::From(browser_)) {
    subscription_ = features->AddSplitLayoutCallback(on_change_);
  }
}

}  // namespace compass
