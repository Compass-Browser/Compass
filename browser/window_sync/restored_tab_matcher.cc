// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/restored_tab_matcher.h"

#include <algorithm>
#include <utility>

#include "chrome/browser/sessions/session_restore.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "url/gurl.h"

namespace compass {

namespace {

// The first unloaded tab under |node| at |url|, depth first.
SidebarNode* FindUnloaded(const LiveTabRegistry& registry,
                          SidebarNode* node,
                          const GURL& url) {
  if (node->type() == SidebarNode::Type::kTab && node->url() == url &&
      !registry.GetTab(node)) {
    return node;
  }
  for (const auto& child : node->children()) {
    if (SidebarNode* found = FindUnloaded(registry, child.get(), url)) {
      return found;
    }
  }
  return nullptr;
}

// Adds the URLs of the unloaded tabs under |node| to |urls|.
void AddUnloaded(const LiveTabRegistry& registry,
                 const SidebarNode* node,
                 std::vector<GURL>& urls) {
  if (node->type() == SidebarNode::Type::kTab && !registry.GetTab(node)) {
    urls.push_back(node->url());
  }
  for (const auto& child : node->children()) {
    AddUnloaded(registry, child.get(), urls);
  }
}

}  // namespace

RestoredTabMatcher::RestoredTabMatcher(const Profile* profile,
                                       SpaceModel* model,
                                       SpaceList* list,
                                       LiveTabRegistry* registry)
    : profile_(profile), model_(*model), list_(*list), registry_(*registry) {}

RestoredTabMatcher::~RestoredTabMatcher() = default;

SidebarNode* RestoredTabMatcher::FindEntry(const GURL& url) const {
  if (url.is_empty()) {
    return nullptr;
  }
  for (SidebarNode* favorite : GetFavorites(/*own=*/false)) {
    if (SidebarNode* entry = FindUnloaded(*registry_, favorite, url)) {
      return entry;
    }
  }
  return FindOwnEntry(url);
}

SidebarNode* RestoredTabMatcher::FindOwnEntry(const GURL& url) const {
  if (url.is_empty()) {
    return nullptr;
  }
  std::vector<SidebarNode*> roots = GetFavorites(/*own=*/true);
  roots.push_back(model_->pinned_root());
  roots.push_back(model_->today_root());
  for (SidebarNode* root : roots) {
    if (SidebarNode* entry = FindUnloaded(*registry_, root, url)) {
      return entry;
    }
  }
  return nullptr;
}

std::vector<SidebarNode*> RestoredTabMatcher::GetFavorites(bool own) const {
  std::vector<SidebarNode*> favorites;
  for (const auto& favorite : list_->favorites().pinned_root()->children()) {
    if (own ? list_->GetFavoriteSpace(*favorite) == &*model_
            : list_->ShowsFavorite(*model_, *favorite)) {
      favorites.push_back(favorite.get());
    }
  }
  return favorites;
}

size_t RestoredTabMatcher::CountOwnEntries(
    const std::vector<GURL>& urls) const {
  std::vector<GURL> entries;
  for (const SidebarNode* favorite : GetFavorites(/*own=*/true)) {
    AddUnloaded(*registry_, favorite, entries);
  }
  AddUnloaded(*registry_, model_->pinned_root(), entries);
  AddUnloaded(*registry_, model_->today_root(), entries);
  size_t count = 0;
  for (const GURL& url : urls) {
    if (auto it = std::ranges::find(entries, url); it != entries.end()) {
      entries.erase(it);
      ++count;
    }
  }
  return count;
}

bool RestoredTabMatcher::IsWaiting() const {
  return !loaded_ || SessionRestore::IsRestoring(profile_);
}

void RestoredTabMatcher::AddUnmatched(const SidebarNode* node) {
  unmatched_.push_back(node->id());
}

bool RestoredTabMatcher::IsUnmatched(const SidebarNode& node) const {
  return std::ranges::contains(unmatched_, node.id());
}

std::vector<base::Uuid> RestoredTabMatcher::MatchUnmatched() {
  std::vector<base::Uuid> left;
  for (const base::Uuid& id : std::exchange(unmatched_, {})) {
    SidebarNode* node = model_->FindById(id);
    tabs::TabInterface* tab = node ? registry_->GetTab(node) : nullptr;
    if (!tab) {
      continue;
    }
    SidebarNode* entry = FindEntry(node->url());
    if (!entry) {
      left.push_back(id);
      continue;
    }
    // Unregistered first, so removing the node doesn't close the tab.
    registry_->Unregister(tab);
    registry_->Register(tab, entry);
    model_->Remove(node);
  }
  return left;
}

}  // namespace compass
