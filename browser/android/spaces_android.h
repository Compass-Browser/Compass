// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_ANDROID_SPACES_ANDROID_H_
#define COMPASS_BROWSER_ANDROID_SPACES_ANDROID_H_

#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"

#include "base/memory/raw_ptr.h"
#include "base/observer_list.h"
#include "base/scoped_observation.h"
#include "base/supports_user_data.h"
#include "base/timer/timer.h"
#include "base/uuid.h"
#include "base/values.h"
#include "compass/browser/sidebar/link_folders.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/sync/service/sync_service_observer.h"
#include "url/gurl.h"

class Profile;
class TabAndroid;
class TabModel;

namespace syncer {
class SyncService;
}  // namespace syncer

namespace compass {

class SidebarStore;

namespace easels {
class EaselTitleFollower;
}  // namespace easels

// A profile's spaces on Android (docs/design/android.md, C2): the desktop's
// model (SpaceList, saved by SidebarStore to the same "Compass Sidebar.json")
// without its windows. Android's tabs are Chrome's TabModel, in Java; the
// shell reports them here (TabOpened() and so on), and this keeps a tab ->
// node map: an open tab is a Today entry, or a pinned tab or favorite it was
// opened from.
class SpacesAndroid : public base::SupportsUserData::Data,
                      public SpaceList::Observer,
                      public SpaceModel::Observer,
                      public syncer::SyncServiceObserver {
 public:
  // Something changed in any space, the favorites, or the tab map.
  class Observer : public base::CheckedObserver {
   public:
    virtual void OnSpacesChanged() = 0;
    // The archiver archived the entries of these open tabs, which should
    // close now (without undo): they have no entry any more.
    virtual void OnTabsArchived(const std::vector<int>& tab_ids) {}
  };

  // What sync keeps on the spaces (compass_spaces_sync_android.cc).
  class Attachment {
   public:
    virtual ~Attachment() = default;
  };

  // Creates it on first use; it loads the profile's spaces then.
  static SpacesAndroid* Get(Profile* profile);
  static SpacesAndroid* GetIfExists(Profile* profile);

  explicit SpacesAndroid(Profile* profile);
  SpacesAndroid(const SpacesAndroid&) = delete;
  SpacesAndroid& operator=(const SpacesAndroid&) = delete;
  ~SpacesAndroid() override;

  SpaceList& list() { return list_; }
  Profile* profile() const { return profile_; }
  // The name SpaceDirectory uses (the desktop's SpaceService's).
  SpaceList& space_list() { return list_; }
  // SpaceDirectory took the profile off the list. The desktop's SpaceService
  // closes its standby and empty parking windows here; Android has neither.
  void OnUnlisted() {}
  bool loaded() const { return loaded_; }
  // Runs |callback| once the saved spaces are in (now, if they are).
  void RunWhenLoaded(base::OnceClosure callback);
  // For Claude's sidebar services (compass/browser/ui/claude/sidebar_spaces.h).
  base::WeakPtr<SpacesAndroid> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  Attachment* sync_attachment() { return sync_attachment_.get(); }
  void SetSyncAttachment(std::unique_ptr<Attachment> attachment) {
    sync_attachment_ = std::move(attachment);
  }

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // What a window's sidebar shows, as JSON: the spaces (id, name, tint,
  // emoji, "synced"), the one the window shows ("active": |space_id|, or the
  // list's active space if there's no such space), its pinned and Today trees
  // and the favorites it shows; each node has its id, type, title, url, "tab"
  // (its tab, or -1), "saved_url" (a pinned tab's or favorite's pinned URL) and
  // children. "favorites_per_space" is the setting; with it, a favorite only
  // this space shows is "only_here". One whose space isn't in the list (every
  // space shows it) is "space_gone".
  // The shown space's archive comes as "archive" (id, title, url and
  // "archived_at", in milliseconds since the epoch; newest first), with its
  // "archive_after_hours" (0: never).
  std::string Snapshot(const base::Uuid& space_id) const;
  // |space_id|'s space, or the list's active one if there's no such space.
  // Each window shows a space of its own; the list's active space is the
  // last one a window switched to, which new windows start on.
  SpaceModel& SpaceOrActive(const base::Uuid& space_id) const;

  // Drag and drop in the row of spaces (issue #48), as the desktop's
  // MoveSpace(): moves |space_id| to the slot |index| among Snapshot()'s
  // "spaces", counted with it still in place (clamped to the end). With the
  // space directory, that row is its order: any listed profile's space moves
  // there, and its profile's list follows, so sync sends the new order.
  // Else this profile's space moves in its list.
  void MoveSpace(const base::Uuid& space_id, size_t index);

  // Tabs, from the shell's TabModel observer. |restored| tabs come back from
  // the last session: they take the Today entry with their URL that has no
  // tab yet, if there is one, instead of adding one. A tab on the new tab
  // page (the start page) gets no entry until it goes somewhere, as the
  // desktop's empty tab (command-bar.md, "No new tab page"). A new entry
  // goes in |space_id|'s Today (the window's space; SpaceOrActive()). A tab
  // that moved here from another window keeps its entry.
  //
  // A link opened in the background from a page in the sidebar (the link's
  // long-press "Open in new tab", Ctrl+click, middle click) passes its
  // opener's tab as |opener_tab_id| and the window as |window|: it gathers
  // with the opener in a Today folder (docs/design/sidebar.md, "Link
  // folders"; LinkFolders, one per window).
  void TabOpened(int tab_id,
                 const GURL& url,
                 const std::u16string& title,
                 bool restored,
                 const base::Uuid& space_id = base::Uuid(),
                 int opener_tab_id = -1,
                 const void* window = nullptr);
  // A tab the shell opened from |node_id| (a pinned tab, favorite or Today
  // entry with no tab).
  void TabOpenedForNode(int tab_id, const base::Uuid& node_id);
  void TabUpdated(int tab_id, const GURL& url, const std::u16string& title);
  // |window| (any pointer that's the window's) now shows |tab_id|. Stamps
  // the entry it shows, and the one the window showed before, as last
  // active: the archiver's clock starts as an entry leaves the screen
  // (docs/design/sidebar.md, "Today auto-archive").
  void TabSelected(int tab_id, const void* window = nullptr);
  // |window| is gone: what it showed may be archived, and its link folders
  // are forgotten.
  void WindowClosed(const void* window);
  // A Today entry goes to its space's archive when its tab closes
  // (docs/design/android.md, P1); pinned tabs and favorites stay, unloaded,
  // back at their pinned URL.
  void TabClosed(int tab_id);
  // A closed tab came back (undo): its entry comes back out of the archive,
  // at the top of Today, or a new Today entry is made for it.
  void TabClosureUndone(int tab_id,
                        const GURL& url,
                        const std::u16string& title,
                        const base::Uuid& space_id = base::Uuid());

  // Archives the Today entry |node_id| (a tab or split). One with a tab
  // should be archived by closing the tab instead; if it has one anyway, the
  // tab is let go (observers see OnTabsArchived()). With |close_tree| (its
  // close button), a tab tree's head takes the entries under it along
  // (CloseTabTree()); else the next entry heads the tree.
  void ArchiveNode(const base::Uuid& node_id, bool close_tree = false);
  // Closing |head_id|, a tab tree's head, from the sidebar or the tab picker
  // (docs/design/sidebar.md, "Tree-style tabs"): the tree goes to the
  // archive now, and the open tabs of its entries are returned for the
  // caller to close at once in one undoable closure (tabs in other windows
  // close as CloseTabTree() closes them) (an undo of any of them brings
  // the tree back whole, UndoClosedTree()). Nothing for another node, and
  // nothing returned.
  std::vector<int> CloseTabTreeOf(const base::Uuid& head_id);
  // The same for the entry |tab_id| shows; nothing if it heads no tree.
  std::vector<int> CloseTabTreeOfTab(int tab_id);
  // Puts the archived entry |entry_id| (of any space) back at the top of its
  // space's Today, unloaded. Returns the tab node to open (a split's first
  // pane), or null.
  SidebarNode* RestoreArchived(const base::Uuid& entry_id);
  void RemoveArchived(const base::Uuid& entry_id);
  // |hours| 0: never.
  void SetArchiveAfter(const base::Uuid& space_id, int hours);
  // Archives idle Today entries now, as the timer does every 10 minutes
  // (after 30 s for the first time).
  void ArchiveIdleEntries();

  // Makes the pinned tab's or favorite's current page its pinned URL.
  void UseCurrentPageAsSavedUrl(const base::Uuid& node_id);

  // Moves |tab_id|'s entry to the end of its space's pinned tree, or of the
  // favorites; the tab stays open on it.
  void Pin(int tab_id, bool favorite);

  // Ctrl+D: pins |tab_id|'s entry, or unpins it, as the desktop's Cmd+D
  // (TogglePinned()). Returns whether it moved.
  bool TogglePin(int tab_id);

  // Where MoveNode() puts an entry.
  enum class Section { kPinned, kToday, kFavorites };
  // Moves |node_id| (with its tab, if it has one) to |space_id|'s pinned
  // tree (at the end) or Today (at the top), or to the end of the favorites
  // (|space_id| unused).
  void MoveNode(const base::Uuid& node_id,
                const base::Uuid& space_id,
                Section section);

  // Drag and drop (docs/design/android.md, P5): moves |node_id| (with its
  // tab) into |parent_id| (a folder, or a pinned or Today root), before
  // |before_id| (one of its children), or at its end if that's invalid.
  // Across spaces too. Returns whether it moved (CanMove() decides).
  bool MoveNodeTo(const base::Uuid& node_id,
                  const base::Uuid& parent_id,
                  const base::Uuid& before_id);

  // Hands |from|'s tab, if it has one, to |to|, if it has none (sync
  // replaced an entry with another).
  void TransferTab(const base::Uuid& from, const base::Uuid& to);
  // The tab on screen, or -1.
  int current_tab() const { return current_tab_; }

  // The entry |window| goes back to as it shows |space|, as the desktop's
  // SpaceService::GetLastActiveNode(): the one a window of this session
  // showed last, else the tab entry with the latest saved last-used time,
  // else its first open one. |open_only|: only entries with a tab. Never one
  // another window shows. Null if there's none.
  const SidebarNode* LastActiveEntry(const SpaceModel& space,
                                     const void* window,
                                     bool open_only) const;

  // The tab |node_id| is open in, or -1.
  int TabFor(const base::Uuid& node_id) const;
  // The open tabs of |space|'s entries, which forget them: a space moving to
  // another profile (SpacesBridge::MoveSpaceToProfile()) keeps its entries,
  // and its tabs, which can't change profile, close without archiving them.
  // |favorites_move|: also those of its own favorites, which go along to
  // another profile. A deleted space's stay, in every space.
  std::vector<int> ReleaseTabsOf(const SpaceModel& space,
                                 bool favorites_move = false);
  SidebarNode* FindNode(const base::Uuid& id);
  // The node |tab_id| shows, or an invalid UUID.
  base::Uuid NodeFor(int tab_id) const;
  // Makes |space_id|'s space the only one that shows the favorite |node_id|;
  // every space does with an invalid one.
  void SetFavoriteSpace(const base::Uuid& node_id, const base::Uuid& space_id);
  // The space (or the favorites) |node| is in, or null.
  SpaceModel* SpaceOf(const SidebarNode* node);

  // SpaceList::Observer:
  void OnSpaceAdded(SpaceModel& space) override;
  void OnSpaceWillBeRemoved(SpaceModel& space) override;
  void OnSpaceUpdated(const SpaceModel& space) override;
  void OnSpaceMoved(const SpaceModel& space) override;
  void OnActiveSpaceChanged() override;
  void OnFavoritesPerSpaceChanged() override;

  // SpaceModel::Observer:
  void OnNodeAdded(const SidebarNode& node) override;
  void OnNodeMoved(const SidebarNode& node,
                   const SidebarNode& old_parent,
                   size_t old_index) override;
  void OnNodeChanged(const SidebarNode& node) override;
  void OnNodeShortTitleChanged(const SidebarNode& node) override;
  void OnNodeWillBeRemoved(const SidebarNode& node) override;
  void OnSpaceChanged(const SpaceModel& space) override;
  void OnArchiveChanged(const SpaceModel& space) override;

 private:
  // |favorites_of|: |root| holds the favorites, and only those this space
  // shows go in.
  base::ListValue SnapshotSection(
      const SidebarNode& root,
      const SpaceModel* favorites_of = nullptr) const;
  // The space a node of |from| gets as it moves to |target|, if that's the
  // favorites.
  base::Uuid NewFavoriteSpace(const SpaceModel& target,
                              const SpaceModel& from) const;
  // Whether Snapshot()'s row is the space directory's order: it's loaded
  // and lists this profile's spaces.
  bool RowIsDirectory() const;
  // The list takes the order of this profile's spaces in the directory
  // (the desktop's PullOrderFromDirectory(), compass_spaces_sync.cc).
  void PullOrderFromDirectory();
  // The list moved (sync, or a pull): the directory follows, so the row
  // shows the order sync sent (the desktop's PushOrderToDirectory()).
  void PushOrderToDirectory();
  void OnLoaded();
  // Whether |entry| shows a tab that a window shows.
  bool IsShown(const SidebarNode& entry);
  // Whether a tab of |entry| (a tab, or a split's panes) plays sound.
  bool IsPlayingSound(const SidebarNode& entry) const;
  // Tree-style tabs (docs/design/sidebar.md): the head of |tree| closed with
  // its tab |head_tab_id| (-1: it had none here), so the tree's entries go to
  // the archive, and their open tabs close (on a later task: the head's tab
  // may be closing). Those close without undo, which commits the tab model's
  // pending closures, the head's too; CloseTabTreeOf() has the caller close
  // them first, in one undoable closure, and the shell skips tabs already
  // closing. Undo of any of those tabs brings the tree back whole
  // (UndoClosedTree()).
  void CloseTabTree(SpaceModel& space, SidebarNode* tree, int head_tab_id);
  // If |tab_id| closed with a tab tree, brings the tree back out of the
  // archive (once) and gives the tab its entry again. Returns whether it did.
  bool UndoClosedTree(int tab_id);
  // What session sync is told about |tab_id| (unsynced_tabs.h): true for a
  // tab that StaysOnThisDevice(), or that no window has yet.
  bool KeepFromSessionSync(int tab_id);
  // Whether |tab|, one of |model|'s, stays out of the other devices' "Tabs
  // from other devices" (docs/design/sync.md, "Spaces that don't sync"): its
  // entry's space doesn't sync, or it has no entry yet, so its space isn't
  // known (the saved spaces are still loading, or it just left the start
  // page).
  bool StaysOnThisDevice(TabAndroid& tab, const TabModel& model);
  // Has session sync look at the open tabs again if that changed for one: it
  // asks only as a tab changes, and only about that one if it's loaded.
  void UpdateSessionSync();
  // syncer::SyncServiceObserver:
  // Session sync doesn't delete a tab with changes still to upload: it
  // uploads them, and leaves the tab on the server until some tab changes.
  // Has it look again then, for a tab that stays on this device.
  void OnSyncCycleCompleted(syncer::SyncService* service) override;
  void OnSyncShutdown(syncer::SyncService* service) override;
  // Tells observers, once per task however many changes it made.
  void Changed();
  void NotifyChanged();

  SpaceList list_;
  PrefChangeRegistrar favorites_pref_;
  std::unique_ptr<SidebarStore> store_;
  // Set while the list and the directory's order are made to match.
  bool syncing_order_ = false;
  bool loaded_ = false;
  // Tab ID -> node it shows.
  std::map<int, base::Uuid> tabs_;
  // Tabs on the new tab page, with no entry yet.
  std::set<int> empty_tabs_;
  // The open tabs session sync was last told to leave out.
  std::set<int> kept_from_sync_;
  // Once a tab was left out.
  base::ScopedObservation<syncer::SyncService, syncer::SyncServiceObserver>
      sync_observation_{this};
  // Links opened in the background whose tab had no page yet, by tab: their
  // opener's tab, window and its space, for when it gets one (TabUpdated()).
  struct LinkOpener {
    int opener_tab_id;
    raw_ptr<const void> window;
    base::Uuid space_id;
  };
  std::map<int, LinkOpener> link_openers_;
  // Each window's link folders.
  std::map<const void*, std::unique_ptr<LinkFolders>> link_folders_;
  // Tabs reported before the saved spaces were in: they're matched to saved
  // entries once they are (OnLoaded()).
  struct PendingTab {
    int id;
    GURL url;
    std::u16string title;
    base::Uuid space_id;
  };
  std::vector<PendingTab> pending_tabs_;
  // An entry with |url| and no tab: a favorite, then a pinned tab, then a
  // Today tab, in any space (|space|'s before the others').
  SidebarNode* FindUnopenedEntry(const GURL& url, const SpaceModel& space);
  int current_tab_ = -1;
  // The tab each window shows.
  std::map<const void*, int> shown_tabs_;
  // The entry each space showed last in this session.
  std::map<base::Uuid, base::Uuid> last_active_nodes_;
  // Tabs whose Today entry went to the archive as they closed, with the
  // archived entry's ID, for undo. The most recent few.
  std::map<int, base::Uuid> archived_closed_tabs_;
  // Tab trees closed with their head (CloseTabTree()), for undo; the most
  // recent few.
  struct ClosedTree {
    struct Entry {
      // Its entry in the archive; invalid if it wasn't worth archiving.
      base::Uuid archived_id;
      // The entry it was under (its index here), or -1: the tree's head.
      int parent = -1;
      // Its open tabs when it closed, with their pane (0 for a tab).
      std::vector<std::pair<int, size_t>> tabs;
    };
    base::Uuid space_id;
    // Head first, each entry before those under it.
    std::vector<Entry> entries;
    bool restored = false;
    // Once restored: the tab node each closed tab goes back to.
    std::map<int, base::Uuid> restored_tabs;
  };
  std::vector<ClosedTree> closed_trees_;
  base::OneShotTimer first_archive_timer_;
  base::RepeatingTimer archive_timer_;
  std::vector<base::OnceClosure> on_loaded_;
  bool notify_pending_ = false;
  // Destroyed first: sync's holder observes the list.
  // Whose spaces these are.
  const raw_ptr<Profile> profile_;
  std::unique_ptr<Attachment> sync_attachment_;
  // Keeps the saved titles of boards' tabs as the boards'
  // (docs/design/easels.md, "In the sidebar"); from the load on.
  std::unique_ptr<easels::EaselTitleFollower> easel_titles_;
  base::ObserverList<Observer> observers_;
  base::WeakPtrFactory<SpacesAndroid> weak_factory_{this};
};

}  // namespace compass

#endif  // COMPASS_BROWSER_ANDROID_SPACES_ANDROID_H_
