// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sidebar/space_list.h"

#include <algorithm>
#include <utility>

#include "base/check.h"
#include "base/check_op.h"
#include "compass/strings/grit/compass_strings.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"

namespace compass {

std::u16string DefaultSpaceName() {
  return l10n_util::GetStringUTF16(IDS_COMPASS_DEFAULT_SPACE_NAME);
}

bool IsDefaultSpaceName(std::u16string_view name) {
  // Every translation of the name, as in iOS's Space.defaultNames
  // (tools/tests/test_default_space_name.py checks both).
  static constexpr std::u16string_view kNames[] = {
      u"Home",
      u"\u4E3B\u9875",  // Simplified Chinese.
      u"\u9996\u9801",  // Traditional Chinese.
  };
  return std::ranges::contains(kNames, name) || name == DefaultSpaceName();
}

SpaceList::SpaceList() {
  spaces_.push_back(std::make_unique<SpaceModel>());
  active_space_ = spaces_.front().get();
  active_space_->SetName(DefaultSpaceName());
  active_space_->AddObserver(this);
}

SpaceList::~SpaceList() {
  for (const auto& space : spaces_) {
    space->RemoveObserver(this);
  }
  // |active_space_| points into |spaces_|.
  active_space_ = nullptr;
}

SpaceModel* SpaceList::FindSpace(const base::Uuid& id) const {
  for (const auto& space : spaces_) {
    if (space->id() == id) {
      return space.get();
    }
  }
  for (const auto& space : window_spaces_) {
    if (space->id() == id) {
      return space.get();
    }
  }
  return nullptr;
}

SpaceModel* SpaceList::FindSpaceOf(const SidebarNode* node) const {
  for (const auto& space : spaces_) {
    if (space->Contains(node)) {
      return space.get();
    }
  }
  for (const auto& space : window_spaces_) {
    if (space->Contains(node)) {
      return space.get();
    }
  }
  return nullptr;
}

SpaceModel* SpaceList::AddSpace(size_t index,
                                std::u16string name,
                                std::optional<base::Uuid> id) {
  CHECK(!id || !FindSpace(*id));
  auto space = std::make_unique<SpaceModel>();
  if (id) {
    space->set_id(*id);
  }
  space->SetName(std::move(name));
  if (!has_pinned_) {
    space->RemovePinnedSection();
  }
  SpaceModel* added =
      spaces_
          .insert(spaces_.begin() + std::min(index, spaces_.size()),
                  std::move(space))
          ->get();
  added->AddObserver(this);
  for (Observer& observer : observers_) {
    observer.OnSpaceAdded(*added);
  }
  return added;
}

void SpaceList::RemovePinnedSections() {
  has_pinned_ = false;
  for (const auto& space : spaces_) {
    space->RemovePinnedSection();
  }
}

SpaceModel* SpaceList::AddWindowSpace() {
  auto space = std::make_unique<SpaceModel>();
  space->RemovePinnedSection();
  // Its tabs stay out of the other devices' lists too (StaysOnThisDevice()).
  space->SetSynced(false);
  window_spaces_.push_back(std::move(space));
  return window_spaces_.back().get();
}

void SpaceList::RemoveWindowSpace(const SpaceModel& space) {
  std::erase_if(window_spaces_,
                [&](const auto& other) { return other.get() == &space; });
}

bool SpaceList::IsWindowSpace(const SpaceModel& space) const {
  return std::ranges::contains(window_spaces_, &space,
                               &std::unique_ptr<SpaceModel>::get);
}

void SpaceList::RemoveSpace(SpaceModel& space) {
  CHECK_GT(spaces_.size(), 1u);
  auto it =
      std::ranges::find(spaces_, &space, &std::unique_ptr<SpaceModel>::get);
  CHECK(it != spaces_.end());
  if (active_space_ == &space) {
    SetActiveSpace(it + 1 != spaces_.end() ? **(it + 1) : **(it - 1));
  }
  for (Observer& observer : observers_) {
    observer.OnSpaceWillBeRemoved(space);
  }
  space.RemoveObserver(this);
  // Observers may have changed the list.
  std::erase_if(spaces_,
                [&](const auto& entry) { return entry.get() == &space; });
  for (Observer& observer : observers_) {
    observer.OnSpaceRemoved();
  }
}

void SpaceList::MoveSpace(SpaceModel& space, size_t index) {
  auto it =
      std::ranges::find(spaces_, &space, &std::unique_ptr<SpaceModel>::get);
  CHECK(it != spaces_.end());
  const size_t from = it - spaces_.begin();
  index = std::min(index, spaces_.size());
  // The slots right before and after it leave it in place.
  if (index == from || index == from + 1) {
    return;
  }
  std::unique_ptr<SpaceModel> moved = std::move(*it);
  spaces_.erase(it);
  spaces_.insert(spaces_.begin() + (index > from ? index - 1 : index),
                 std::move(moved));
  for (Observer& observer : observers_) {
    observer.OnSpaceMoved(space);
  }
}

void SpaceList::SetActiveSpace(SpaceModel& space) {
  CHECK(FindSpace(space.id()) == &space);
  CHECK(!IsWindowSpace(space));
  if (active_space_ == &space) {
    return;
  }
  active_space_ = &space;
  for (Observer& observer : observers_) {
    observer.OnActiveSpaceChanged();
  }
}

void SpaceList::SetFavoritesPerSpace(bool per_space) {
  if (favorites_per_space_ == per_space) {
    return;
  }
  favorites_per_space_ = per_space;
  for (Observer& observer : observers_) {
    observer.OnFavoritesPerSpaceChanged();
  }
}

SpaceModel* SpaceList::GetFavoriteSpace(const SidebarNode& favorite) const {
  return favorites_per_space_ && favorite.favorite_space().is_valid()
             ? FindSpace(favorite.favorite_space())
             : nullptr;
}

bool SpaceList::ShowsFavorite(const SpaceModel& space,
                              const SidebarNode& favorite) const {
  if (IsWindowSpace(space)) {
    return false;
  }
  const SpaceModel* own = GetFavoriteSpace(favorite);
  return !own || own == &space;
}

SpaceModel* SpaceList::FindOnlySpaceShowing(const SidebarNode& node) const {
  SpaceModel* space = FindSpaceOf(&node);
  return space ? space : GetFavoriteSpace(node);
}

bool SpaceList::StaysOnThisDevice(const SidebarNode& node) const {
  const SpaceModel* space = FindSpaceOf(&node);
  if (!space) {
    space = FindSpace(node.favorite_space());
  }
  return space ? !space->synced() : node.favorite_space().is_valid();
}

base::Uuid SpaceList::GetNewFavoriteSpace(const SpaceModel& space) const {
  return favorites_per_space_ && space.kind() == SpaceModel::Kind::kSpace
             ? space.id()
             : base::Uuid();
}

void SpaceList::ReleaseFavoritesOf(const SpaceModel& space) {
  if (!space.synced()) {
    return;
  }
  for (const auto& favorite : favorites_.pinned_root()->children()) {
    if (favorite->favorite_space() == space.id()) {
      favorites_.SetFavoriteSpace(favorite.get(), base::Uuid());
    }
  }
}

bool SpaceList::SetLinkRule(std::string_view domain,
                            const base::Uuid& space_id) {
  const base::Uuid* existing = link_rules_.Find(domain);
  if ((existing && *existing == space_id) ||
      !link_rules_.Set(domain, space_id)) {
    return false;
  }
  for (Observer& observer : observers_) {
    observer.OnLinkRulesChanged();
  }
  return true;
}

bool SpaceList::RemoveLinkRule(std::string_view domain) {
  if (!link_rules_.Remove(domain)) {
    return false;
  }
  for (Observer& observer : observers_) {
    observer.OnLinkRulesChanged();
  }
  return true;
}

SpaceModel* SpaceList::FindRoutedSpace(const GURL& url) const {
  for (const LinkRule& rule : link_rules_.MatchAll(url)) {
    if (SpaceModel* space = FindSpace(rule.space_id)) {
      return space;
    }
  }
  return nullptr;
}

void SpaceList::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void SpaceList::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void SpaceList::OnSpaceChanged(const SpaceModel& space) {
  for (Observer& observer : observers_) {
    observer.OnSpaceUpdated(space);
  }
}

}  // namespace compass
