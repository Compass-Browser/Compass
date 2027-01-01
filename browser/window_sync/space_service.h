// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_SPACE_SERVICE_H_
#define COMPASS_BROWSER_WINDOW_SYNC_SPACE_SERVICE_H_

#include <memory>
#include <vector>

#include "base/callback_list.h"
#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/supports_user_data.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/uuid.h"
#include "compass/browser/sidebar/closed_entries.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/restored_tab_matcher.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/sync/service/sync_service_observer.h"
#include "components/tabs/public/tab_interface.h"

class BrowserWindowInterface;
class Profile;

namespace syncer {
class SyncService;
}  // namespace syncer

namespace compass {

class SidebarStore;

namespace easels {
class EaselTitleFollower;
}  // namespace easels

// For end-to-end runs (tools/sync_e2e/README.md): with
// --compass-archive-hour-seconds=N, an "hour" of a space's archive delay, as
// the sidebar's menu sets it, is N seconds, and the archiver runs every N
// seconds. Debug aid; without the switch, an hour is an hour.
inline constexpr char kArchiveHourSecondsSwitch[] =
    "compass-archive-hour-seconds";
base::TimeDelta GetArchiveHour();

// A profile's sidebar state, shared by all its windows: its spaces, which
// nodes are live where, the store that persists them (none for off-the-record
// profiles), a matcher per space that ties restored tabs to saved entries,
// the parking window that holds the live tabs of spaces no window shows, and
// the timer that auto-archives idle Today entries.
// Attached to the Profile as user data, so it outlives the profile's windows.
// See docs/design/sidebar.md, slice d, and docs/design/spaces.md.
class SpaceService : public base::SupportsUserData::Data,
                     public SpaceList::Observer,
                     public SpaceModel::Observer,
                     public LiveTabRegistry::Observer,
                     public syncer::SyncServiceObserver {
 public:
  // Creates the parking window for a profile. Tests can't create real
  // windows, so they set their own.
  using ParkingWindowFactory =
      base::RepeatingCallback<BrowserWindowInterface*(Profile*)>;

  SpaceService(const SpaceService&) = delete;
  SpaceService& operator=(const SpaceService&) = delete;
  ~SpaceService() override;

  // Something that follows the profile's spaces for as long as the service
  // lives: the spaces' sync bridge (compass/browser/sync). It goes before the
  // spaces do.
  class Attachment {
   public:
    virtual ~Attachment() = default;
  };

  // Creates the service, and starts loading, on first use.
  static SpaceService* Get(Profile* profile);
  // Doesn't create it.
  static SpaceService* GetIfExists(Profile* profile);

  SpaceList& space_list() { return space_list_; }
  LiveTabRegistry& registry() { return registry_; }
  RestoredTabMatcher& restored_tab_matcher(const SpaceModel& space);
  // The entries the user closed, for Cmd+Z (undo_close.h).
  ClosedEntries& closed_entries() { return closed_entries_; }
  SidebarStore* store() { return store_.get(); }
  // Whether its file has loaded (always, off the record).
  bool loaded() const { return loaded_; }
  // Runs |callback| once the file has loaded: now, if it has.
  void RunWhenLoaded(base::OnceClosure callback);

  // The entry |space| showed last, if it still exists: one of its own, or a
  // favorite only it shows. Before any window of
  // this session has shown one (after a restart, or a space only swapped
  // through), the tab entry used most recently, by its saved time, if any.
  SidebarNode* GetLastActiveNode(SpaceModel& space);
  void SetLastActiveNode(const SpaceModel& space, const SidebarNode& node);

  // The parking window, created on first use. Never shown. It stays open
  // while empty (KeepWindowWithNoTabs()), until CloseParkingWindow().
  BrowserWindowInterface* GetOrCreateParkingWindow();
  // Null if there's none, or it's closing.
  BrowserWindowInterface* parking_window() const;
  // Set while the parking window is being created, so its WindowFeatures
  // know what they're for.
  bool creating_parking_window() const { return creating_parking_window_; }
  Profile* profile() const { return profile_; }

  // Spaces that belong to one incognito window (prefs::IncognitoWindows::
  // kSeparate): no other window lists them, and they go with it.
  void SetWindowOwner(const base::Uuid& space_id,
                      const BrowserWindowInterface* window);
  // The window |space_id| belongs to, or null.
  const BrowserWindowInterface* GetWindowOwner(
      const base::Uuid& space_id) const;
  // Forgets the spaces of |window|, and returns them.
  std::vector<base::Uuid> ReleaseWindowSpaces(
      const BrowserWindowInterface* window);
  // The space of a blank window (SpaceList::AddWindowSpace()), with the look
  // of the active one.
  SpaceModel* AddWindowSpace();
  // As its window goes, once its tabs are gone. Does nothing if |id| isn't
  // one.
  void RemoveWindowSpace(const base::Uuid& id);
  bool IsParkingWindow(const BrowserWindowInterface* browser) const;
  // Called by a parking window's WindowFeatures as it goes away.
  void OnParkingWindowDestroyed(const BrowserWindowInterface* browser);
  // Closes the parking window, and with it the tabs it holds. It stays
  // open while empty, for the next switch, until this.
  void CloseParkingWindow();

  void SetParkingWindowFactoryForTesting(ParkingWindowFactory factory);

  // The standby window: a normal window of this profile that swapped away to
  // another profile's space (SwitchWindowToSpace()) and was kept, empty and
  // hidden, so a switch back takes it instead of building a window, which
  // cost about 55 ms of every switch across profiles. At most one per
  // profile. Null if there's none, or it's closing.
  BrowserWindowInterface* standby_window() const;
  // Keeps |browser| as the standby window, unless there's one already.
  // Returns whether it was kept.
  bool OfferStandbyWindow(BrowserWindowInterface* browser);
  // Hands over the standby window, which stops being one, or null.
  BrowserWindowInterface* TakeStandbyWindow();
  // Called by a window's WindowFeatures as it goes away, or stops being the
  // standby window on its own (WindowFeatures::WakeFromStandby()).
  void OnStandbyWindowGone(const BrowserWindowInterface* browser);
  // Closes the standby window, with what nothing can switch to any more:
  // when the parking window closes, or the profile leaves the switcher.
  void CloseStandbyWindow();
  // The profile left the switcher (SpaceDirectory::Unlist()): no window of
  // another profile can switch to its spaces, so the windows kept for that
  // close, which would otherwise keep the profile loaded: the standby window,
  // and the parking window if empty (its own windows may still show what it
  // holds).
  void OnUnlisted();

  // Archives idle Today entries now (see ArchiveIdleTodayEntries()). Also
  // runs on its own, shortly after the file loads and then periodically.
  void ArchiveIdleEntries();

  Attachment* sync_attachment() { return sync_attachment_.get(); }
  // Replaces the attachment; null destroys it.
  void SetSyncAttachment(std::unique_ptr<Attachment> attachment);

  base::WeakPtr<SpaceService> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // SpaceList::Observer:
  void OnSpaceAdded(SpaceModel& space) override;
  void OnSpaceWillBeRemoved(SpaceModel& space) override;

  // SpaceModel::Observer, for every space and the favorites: a parked tab's
  // entry can go while no window shows its space (idle archiving, sync,
  // Claude), and no TabStripBridge then hears of it. Its tab closes, so the
  // registry never keeps the removed node.
  void OnNodeWillBeRemoved(const SidebarNode& node) override;
  // A favorite got a space of its own: its tab leaves the windows showing
  // another (SendFavoriteTabHome()).
  void OnNodeChanged(const SidebarNode& node) override;
  // What session sync leaves out may change with these (UpdateSessionSync()).
  void OnNodeWillMoveToSpace(const SidebarNode& node) override;
  void OnSpaceChanged(const SpaceModel& space) override;

  // What session sync is told about |tab|, one of the profile's: true for a
  // tab that StaysOnThisDevice().
  bool KeepFromSessionSync(tabs::TabInterface* tab);

  // LiveTabRegistry::Observer: a tab got its entry, and with it its space.
  void OnNodeLiveChanged(const SidebarNode& node, bool live) override;
  // Keeps each tab node's muted() in step with
  // its live tab (the registry mutes a muted node's tab when it opens).
  void OnNodeMutingChanged(const SidebarNode& node, bool muted) override;

 private:
  explicit SpaceService(Profile* profile);

  void OnLoaded();
  // Chrome restored a session (SessionRestore), of any profile.
  void OnSessionRestored(Profile* profile, int tabs);

  void OnFavoritesPerSpacePrefChanged();
  // Sends the live tabs of the favorites with a space of their own to it, in
  // a task (a model or a strip may be notifying).
  void SendFavoriteTabsHomeSoon();
  void SendFavoriteTabsHome();

  // Sets the muted() of the node |id|, if it's still there.
  void SetNodeMuted(const base::Uuid& id, bool muted);

  // Whether |tab| stays out of the other devices' "Tabs from other devices"
  // (docs/design/sync.md, "Spaces that don't sync"): its entry's space doesn't
  // sync, or its space isn't known yet (the saved spaces are still loading, or
  // it just left the empty page, whose entry comes a moment later).
  bool StaysOnThisDevice(tabs::TabInterface* tab) const;
  // Has session sync look at the open tabs again if that changed for one: it
  // asks only as a tab changes, and only about that one. Soon: in a task, once
  // for all of a change.
  void UpdateSessionSyncSoon();
  void UpdateSessionSync();
  // syncer::SyncServiceObserver:
  // Session sync doesn't delete a tab with changes still to upload: it uploads
  // them, and leaves the tab on the server until some tab changes. Has it look
  // again then, for a tab that stays on this device.
  void OnSyncCycleCompleted(syncer::SyncService* sync) override;
  void OnSyncShutdown(syncer::SyncService* sync) override;

  // Unregisters the parked tabs of |node| and the nodes under it, and closes
  // them in a task (the strip may be notifying).
  void CloseParkedTabsUnder(const SidebarNode* node);
  void CloseParkedTabs(std::vector<tabs::TabHandle> tabs);

  const raw_ptr<Profile> profile_;
  SpaceList space_list_;
  LiveTabRegistry registry_;
  ClosedEntries closed_entries_;
  // By space. Spaces stay put in memory, but the active space's ID can change
  // while the file loads.
  base::flat_map<const SpaceModel*, std::unique_ptr<RestoredTabMatcher>>
      matchers_;
  base::flat_map<const SpaceModel*, base::Uuid> last_active_nodes_;
  // The open tabs session sync was last told to leave out.
  base::flat_set<tabs::TabHandle> kept_from_sync_;
  bool updating_session_sync_ = false;
  // Once a tab was left out.
  base::ScopedObservation<syncer::SyncService, syncer::SyncServiceObserver>
      sync_observation_{this};
  bool loaded_ = false;
  // OnSessionRestored() came before OnLoaded().
  bool session_restored_ = false;
  base::CallbackListSubscription session_restored_subscription_;
  // prefs::kFavoritesPerSpace.
  PrefChangeRegistrar favorites_pref_;
  bool sending_favorites_home_ = false;
  std::vector<base::OnceClosure> when_loaded_;
  base::OneShotTimer first_archive_timer_;
  base::RepeatingTimer archive_timer_;

  raw_ptr<BrowserWindowInterface> parking_window_ = nullptr;
  bool creating_parking_window_ = false;
  base::flat_map<base::Uuid, raw_ptr<const BrowserWindowInterface>>
      window_owners_;
  ParkingWindowFactory parking_window_factory_;
  raw_ptr<BrowserWindowInterface> standby_window_ = nullptr;

  // It observes the spaces, and flushes when destroyed.
  std::unique_ptr<SidebarStore> store_;

  // Observes the spaces too.
  std::unique_ptr<Attachment> sync_attachment_;

  // Keeps the saved titles of boards' tabs as the boards'
  // (docs/design/easels.md, "In the sidebar"). From the load on; none off
  // the record.
  std::unique_ptr<easels::EaselTitleFollower> easel_titles_;

  // The spaces and the favorites (see OnNodeWillBeRemoved()).
  base::ScopedMultiSourceObservation<SpaceModel, SpaceModel::Observer>
      space_observations_{this};

  base::WeakPtrFactory<SpaceService> weak_factory_{this};
};

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_SPACE_SERVICE_H_
