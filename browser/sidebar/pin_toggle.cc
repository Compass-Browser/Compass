// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sidebar/pin_toggle.h"

#include <algorithm>

#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_model.h"

namespace compass {

namespace {

// |node|'s entry: a split's pane counts as its split.
SidebarNode* EntryOf(SidebarNode* node) {
  return node->parent() && node->parent()->type() == SidebarNode::Type::kSplit
             ? node->parent()
             : node;
}

// |nodes|' entries that |space| holds, once each, in order; none for the
// favorites.
std::vector<SidebarNode*> EntriesOf(const SpaceModel& space,
                                    const std::vector<SidebarNode*>& nodes) {
  std::vector<SidebarNode*> entries;
  if (space.kind() == SpaceModel::Kind::kFavorites) {
    return entries;
  }
  for (SidebarNode* node : nodes) {
    if (!node || !space.Contains(node)) {
      continue;
    }
    SidebarNode* entry = EntryOf(node);
    if (!std::ranges::contains(entries, entry)) {
      entries.push_back(entry);
    }
  }
  return entries;
}

}  // namespace

bool ArePinned(const SpaceModel& space,
               const std::vector<SidebarNode*>& nodes) {
  const std::vector<SidebarNode*> entries = EntriesOf(space, nodes);
  return !entries.empty() &&
         std::ranges::all_of(entries, [&](const SidebarNode* entry) {
           return space.pinned_root()->Contains(entry);
         });
}

bool TogglePinnedAll(SpaceModel& space,
                     const std::vector<SidebarNode*>& nodes) {
  const std::vector<SidebarNode*> entries = EntriesOf(space, nodes);
  if (entries.empty()) {
    return false;
  }
  SidebarNode* pinned = space.pinned_root();
  SidebarNode* today = space.today_root();
  bool moved = false;
  if (ArePinned(space, entries)) {
    // Last first, each to the top: they keep their order.
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
      if (space.CanMove(*it, today)) {
        space.Move(*it, today, 0);
        moved = true;
      }
    }
    return moved;
  }
  if (!space.has_pinned()) {
    return false;
  }
  for (SidebarNode* entry : entries) {
    if (!pinned->Contains(entry) && space.CanMove(entry, pinned)) {
      space.Move(entry, pinned, pinned->children().size());
      moved = true;
    }
  }
  return moved;
}

bool TogglePinned(SpaceModel& space, SidebarNode* node) {
  // Favorites stay favorites.
  if (!node || space.kind() == SpaceModel::Kind::kFavorites ||
      !space.Contains(node)) {
    return false;
  }
  // A split acts as one entry (as in its menu).
  node = EntryOf(node);
  SidebarNode* pinned = space.pinned_root();
  SidebarNode* today = space.today_root();
  if (pinned->Contains(node)) {
    // To the top of Today, next to where it was.
    if (!space.CanMove(node, today)) {
      return false;
    }
    space.Move(node, today, 0);
    return true;
  }
  if (!space.has_pinned() || !space.CanMove(node, pinned)) {
    return false;
  }
  space.Move(node, pinned, pinned->children().size());
  return true;
}

}  // namespace compass
