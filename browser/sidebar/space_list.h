// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_SIDEBAR_SPACE_LIST_H_
#define COMPASS_BROWSER_SIDEBAR_SPACE_LIST_H_

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/uuid.h"
#include "compass/browser/sidebar/link_rules.h"
#include "compass/browser/sidebar/space_model.h"

class GURL;

namespace compass {

// The name of the space a new profile starts with ("Home"), and of the one
// added when the last space goes.
std::u16string DefaultSpaceName();

// Whether |name| is that name in any language: Compass's may have changed
// since the space was made.
bool IsDefaultSpaceName(std::u16string_view name);

// A profile's spaces, in the switcher's order, and the active one: the space
// new windows open in. Never empty. Also holds the profile's Favorites and
// its link rules. See docs/design/spaces.md.
class SpaceList : public SpaceModel::Observer {
 public:
  class Observer : public base::CheckedObserver {
   public:
    virtual void OnSpaceAdded(SpaceModel& space) {}
    // |space|'s name or color changed.
    virtual void OnSpaceUpdated(const SpaceModel& space) {}
    // Called before |space| is destroyed. It's no longer active.
    virtual void OnSpaceWillBeRemoved(SpaceModel& space) {}
    // A space was removed and destroyed.
    virtual void OnSpaceRemoved() {}
    // |space| moved to another place in the list.
    virtual void OnSpaceMoved(const SpaceModel& space) {}
    virtual void OnActiveSpaceChanged() {}
    // A link rule was set or removed (docs/design/link-routing.md).
    virtual void OnLinkRulesChanged() {}
    // SetFavoritesPerSpace() changed favorites_per_space().
    virtual void OnFavoritesPerSpaceChanged() {}
  };

  // Starts with one space, "Home", which is active.
  SpaceList();
  SpaceList(const SpaceList&) = delete;
  SpaceList& operator=(const SpaceList&) = delete;
  ~SpaceList() override;

  const std::vector<std::unique_ptr<SpaceModel>>& spaces() const {
    return spaces_;
  }
  SpaceModel* FindSpace(const base::Uuid& id) const;
  // The space that holds |node|, or null. Never the favorites.
  SpaceModel* FindSpaceOf(const SidebarNode* node) const;

  // Adds a space at |index| (clamped to the end). |id| is for spaces loaded
  // from disk; new spaces get a fresh one.
  SpaceModel* AddSpace(size_t index,
                       std::u16string name,
                       std::optional<base::Uuid> id = std::nullopt);

  // A space of one window only, beside the list (a blank window's,
  // docs/design/spaces.md, "Blank windows"): FindSpace() and FindSpaceOf()
  // find it, but it isn't in spaces(), so nothing lists, saves, syncs or
  // archives it, and observers don't hear of it. It has no Pinned, shows no
  // favorites and is never active.
  SpaceModel* AddWindowSpace();
  void RemoveWindowSpace(const SpaceModel& space);
  bool IsWindowSpace(const SpaceModel& space) const;

  // Removes and destroys |space|, which mustn't be the only one. If it's
  // active, the space after it becomes active (the one before, if it's last).
  void RemoveSpace(SpaceModel& space);

  // Moves |space| to the slot |index| among the spaces, counted with it still
  // in place (clamped to the end).
  void MoveSpace(SpaceModel& space, size_t index);

  SpaceModel& active_space() const { return *active_space_; }

  // For an off-the-record profile: its spaces, and those added later, have
  // no Pinned section (SpaceModel::RemovePinnedSection()).
  void RemovePinnedSections();
  bool has_pinned() const { return has_pinned_; }

  // The profile's Favorites, shared by its spaces (see SpaceModel::Kind).
  SpaceModel& favorites() { return favorites_; }
  const SpaceModel& favorites() const { return favorites_; }
  void SetActiveSpace(SpaceModel& space);

  // "Separate favorites for each space" (docs/design/sidebar.md, "Favorites
  // per space"): whether a favorite with a space of its own shows only there.
  // SpaceService keeps it as prefs::kFavoritesPerSpace has it.
  bool favorites_per_space() const { return favorites_per_space_; }
  void SetFavoritesPerSpace(bool per_space);
  // The only space that shows |favorite|, or null if every space does: the
  // setting is off, it has none, or its space isn't in the list. Also null
  // for entries that aren't favorites.
  SpaceModel* GetFavoriteSpace(const SidebarNode& favorite) const;
  bool ShowsFavorite(const SpaceModel& space,
                     const SidebarNode& favorite) const;
  // The only space that shows |node|: the one that holds it, or
  // GetFavoriteSpace().
  SpaceModel* FindOnlySpaceShowing(const SidebarNode& node) const;
  // Whether |node|'s open tab stays out of session sync: its space doesn't
  // sync (docs/design/sync.md, "Spaces that don't sync"). A favorite goes by
  // the space it has, whatever the setting says now; one whose space isn't in
  // the list may be of a deleted space that stayed on this device.
  bool StaysOnThisDevice(const SidebarNode& node) const;
  // The space a favorite made in |space| gets
  // (SpaceModel::SetFavoriteSpace()).
  base::Uuid GetNewFavoriteSpace(const SpaceModel& space) const;
  // |space| is about to be deleted: its own favorites become every space's.
  // Those of a space that stays on this device keep its ID, so that they stay
  // here too (docs/design/sync.md, "Spaces that don't sync").
  void ReleaseFavoritesOf(const SpaceModel& space);
  // Whether the favorites have the spaces sync gave them. The sidebar's file
  // says so, and a version from before favorites had spaces drops that from it
  // along with them (CompassSpacesSyncBridge::AdoptFavoriteSpaces()).
  bool has_synced_favorite_spaces() const {
    return has_synced_favorite_spaces_;
  }
  void set_has_synced_favorite_spaces(bool has) {
    has_synced_favorite_spaces_ = has;
  }

  // Link routing (docs/design/link-routing.md): the profile's rules, which
  // send links from other apps on a domain to a space. Rules outlive their
  // spaces; a rule whose space is gone routes nothing.
  const LinkRules& link_rules() const { return link_rules_; }
  // Sets |domain|'s rule (|domain| normalized, see NormalizeLinkRuleDomain())
  // and returns whether it changed anything.
  bool SetLinkRule(std::string_view domain, const base::Uuid& space_id);
  bool RemoveLinkRule(std::string_view domain);
  // The space |url| goes to: the most specific rule's whose space exists.
  // Null if none does. The desktop looks through every profile's rules
  // (compass/browser/window_sync/link_routing.h).
  SpaceModel* FindRoutedSpace(const GURL& url) const;

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // SpaceModel::Observer:
  void OnSpaceChanged(const SpaceModel& space) override;

 private:
  SpaceModel favorites_{SpaceModel::Kind::kFavorites};
  std::vector<std::unique_ptr<SpaceModel>> spaces_;
  std::vector<std::unique_ptr<SpaceModel>> window_spaces_;
  raw_ptr<SpaceModel> active_space_;
  bool has_pinned_ = true;
  bool favorites_per_space_ = false;
  bool has_synced_favorite_spaces_ = false;
  LinkRules link_rules_;
  base::ObserverList<Observer> observers_;
};

}  // namespace compass

#endif  // COMPASS_BROWSER_SIDEBAR_SPACE_LIST_H_
