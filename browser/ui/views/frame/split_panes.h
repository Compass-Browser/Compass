// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_FRAME_SPLIT_PANES_H_
#define COMPASS_BROWSER_UI_VIEWS_FRAME_SPLIT_PANES_H_

#include <optional>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "compass/browser/sidebar/sidebar_node.h"

class BrowserWindowInterface;

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace compass {

// How a split's panes are laid out in the window (docs/design/sidebar.md,
// "Split layouts"): its sidebar entry's layout and pane sizes, as
// GetSplitLayout() and GetSplitFractions() give them.
struct SplitPanes {
  SplitPanes();
  SplitPanes(const SplitPanes&);
  SplitPanes& operator=(const SplitPanes&);
  ~SplitPanes();

  SidebarNode::SplitLayout layout = SidebarNode::SplitLayout::kSideBySide;
  // One per pane in a row or a column; the first column's width and the
  // first row's height in a grid.
  std::vector<double> fractions;
  // How many panes the entry has (the window may be a moment behind).
  size_t panes = 0;
};

// MultiContentsView's (patches/) way to the sidebar model: it draws splits
// of more than two tabs, and grids, from their entries, and tells them how
// the user resized the panes. Splits of two tabs show through upstream's
// visual data, which TabStripBridge keeps in step with the entry.
class SplitPanesSource {
 public:
  // |on_change| runs when a split's layout or pane sizes change in the
  // window, from here or from another device.
  SplitPanesSource(BrowserWindowInterface* browser,
                   base::RepeatingClosure on_change);
  SplitPanesSource(const SplitPanesSource&) = delete;
  SplitPanesSource& operator=(const SplitPanesSource&) = delete;
  ~SplitPanesSource();

  // The layout of the split |tab| shows in, or nullopt if it's not a pane of
  // a split in the sidebar (a window without Compass's sidebar, or a split
  // the bridge hasn't mirrored yet).
  std::optional<SplitPanes> Get(const tabs::TabInterface* tab) const;

  // Keeps |fractions| (as SplitPanes has them) as the pane sizes of the
  // split |tab| shows in, in the layout it shows.
  void SetFractions(const tabs::TabInterface* tab,
                    const std::vector<double>& fractions);

 private:
  // Listens to the window's split changes, once it has its features.
  void Subscribe() const;

  raw_ptr<BrowserWindowInterface> browser_;
  base::RepeatingClosure on_change_;
  mutable base::CallbackListSubscription subscription_;
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_FRAME_SPLIT_PANES_H_
