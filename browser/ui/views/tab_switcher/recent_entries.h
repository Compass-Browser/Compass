// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_TAB_SWITCHER_RECENT_ENTRIES_H_
#define COMPASS_BROWSER_UI_VIEWS_TAB_SWITCHER_RECENT_ENTRIES_H_

#include <vector>

#include "base/functional/function_ref.h"
#include "base/memory/raw_ptr.h"
#include "base/time/time.h"

namespace compass {

class SidebarNode;
class SpaceModel;

// An entry Ctrl+Tab can switch to: a tab, or a split as one entry.
struct RecentEntry {
  // The tab or split node.
  raw_ptr<SidebarNode> entry;
  // What switching to it opens: the tab, or the split's most recent pane.
  raw_ptr<SidebarNode> tab;
  base::Time last_active;
  bool favorite = false;
};

// The window's entries in recently used order (docs/design/sidebar.md,
// "Recent tabs"): its space's Pinned and Today, and the favorites, those
// that were ever shown (SidebarNode::last_active()) and are open
// (|is_open|: a pinned entry or favorite closed with its × stays, unloaded,
// and isn't listed), newest first, with |shown| (the window's entry, a tab
// or a split's pane) first whatever its time. Folders are walked into; a
// split is one entry, of its open panes.
std::vector<RecentEntry> GetRecentEntries(
    SpaceModel& space,
    SpaceModel& favorites,
    const SidebarNode* shown,
    base::FunctionRef<bool(const SidebarNode&)> is_open);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_TAB_SWITCHER_RECENT_ENTRIES_H_
