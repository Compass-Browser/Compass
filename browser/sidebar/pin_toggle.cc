// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sidebar/pin_toggle.h"

#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_model.h"

namespace compass {

bool TogglePinned(SpaceModel& space, SidebarNode* node) {
  // Favorites stay favorites.
  if (!node || space.kind() == SpaceModel::Kind::kFavorites ||
      !space.Contains(node)) {
    return false;
  }
  // A split acts as one entry (as in its menu).
  if (node->parent() && node->parent()->type() == SidebarNode::Type::kSplit) {
    node = node->parent();
  }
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
