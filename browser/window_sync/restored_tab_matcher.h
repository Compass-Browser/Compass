// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_RESTORED_TAB_MATCHER_H_
#define COMPASS_BROWSER_WINDOW_SYNC_RESTORED_TAB_MATCHER_H_

#include <stddef.h>

#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/uuid.h"

class GURL;
class Profile;

namespace compass {

class LiveTabRegistry;
class SidebarNode;
class SpaceList;
class SpaceModel;

// Ties tabs that Chrome restores (session restore, reopening a closed tab) to
// the saved sidebar entries they were open on. The sidebar file brings entries
// back unloaded, and Chrome brings back tabs with their history; a restored
// tab takes over the first unloaded entry with its URL (favorites, then
// pinned, then Today) instead of becoming a new Today entry. The file may load
// after Chrome has started restoring, and a restored window may be another
// space's than the one it opened on, so tabs restored before the load, or by a
// session restore, are matched once both are done (PlaceRestoredTabs(),
// window_features.h). See docs/design/sidebar.md, "Today persistence".
class RestoredTabMatcher {
 public:
  // Restored tabs go to the entries of |model|, one of |list|'s spaces, or to
  // the favorites it shows, which come first.
  RestoredTabMatcher(const Profile* profile,
                     SpaceModel* model,
                     SpaceList* list,
                     LiveTabRegistry* registry);
  RestoredTabMatcher(const RestoredTabMatcher&) = delete;
  RestoredTabMatcher& operator=(const RestoredTabMatcher&) = delete;
  ~RestoredTabMatcher();

  // The unloaded entry a tab restored at |url| should take over, or null.
  SidebarNode* FindEntry(const GURL& url) const;

  // The unloaded entry of the space itself at |url|, or null. A favorite only
  // this space shows is one (docs/design/sidebar.md, "Favorites per space").
  SidebarNode* FindOwnEntry(const GURL& url) const;
  // How many of |urls| have an unloaded entry of the space itself, each entry
  // counted once.
  size_t CountOwnEntries(const std::vector<GURL>& urls) const;

  // Whether restored tabs wait for MatchUnmatched(): the saved entries aren't
  // in yet, or Chrome is restoring a session.
  bool IsWaiting() const;
  // |node| was made for a restored tab while IsWaiting().
  void AddUnmatched(const SidebarNode* node);
  bool IsUnmatched(const SidebarNode& node) const;

  // The saved entries are in.
  void OnLoaded() { loaded_ = true; }
  // Hands each unmatched tab to its entry, and drops the node it had. Returns
  // the nodes that keep their tabs, having no entry here.
  std::vector<base::Uuid> MatchUnmatched();

 private:
  // The favorites this space shows, or only the ones no other does.
  std::vector<SidebarNode*> GetFavorites(bool own) const;

  const raw_ptr<const Profile> profile_;
  const raw_ref<SpaceModel> model_;
  const raw_ref<SpaceList> list_;
  const raw_ref<LiveTabRegistry> registry_;
  bool loaded_ = false;
  std::vector<base::Uuid> unmatched_;
};

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_RESTORED_TAB_MATCHER_H_
