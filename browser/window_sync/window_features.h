// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_WINDOW_FEATURES_H_
#define COMPASS_BROWSER_WINDOW_SYNC_WINDOW_FEATURES_H_

#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/callback_list.h"
#include "base/check.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/functional/function_ref.h"
#include "base/memory/raw_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/mojom/window_show_state.mojom-forward.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

class BrowserWindowInterface;
class Profile;

namespace content {
class WebContents;
}  // namespace content

namespace gfx {
class Rect;
}  // namespace gfx

namespace compass {

// Compass's per-window state: the space the window shows, and the bridge
// between the window's tab strip and that space. Owned by upstream's
// EmbedderBrowserWindowFeatures (see patches/) and created before the window's
// views. The profile's parking window gets these too, without a bridge: its
// tabs keep the nodes they had. See docs/design/spaces.md.
class WindowFeatures : public SpaceList::Observer {
 public:
  DECLARE_USER_DATA(WindowFeatures);

  class Observer : public base::CheckedObserver {
   public:
    // The window is about to show another space (SwitchToSpace()): its tabs
    // still show the space it leaves.
    virtual void OnSpaceWillSwitch() {}
    // The window now shows another space, with a new bridge.
    virtual void OnSpaceSwitched() {}
    // A swipe in the sidebar started, moved or stopped pulling in another
    // space (see SetSpacePreview()).
    virtual void OnSpacePreviewChanged() {}
    // The window is swapping to another profile's space and is about to
    // empty and close (SwitchWindowToSpace()). Its bridge and space can go
    // from now on.
    virtual void OnSwappedAway() {}
  };

  explicit WindowFeatures(BrowserWindowInterface* browser);
  WindowFeatures(const WindowFeatures&) = delete;
  WindowFeatures& operator=(const WindowFeatures&) = delete;
  ~WindowFeatures() override;

  static WindowFeatures* From(BrowserWindowInterface* browser);

  SpaceService& service() { return *service_; }
  // The space this window shows. Shared with the profile's other windows.
  SpaceModel& space_model() { return *space_; }
  LiveTabRegistry& registry() { return service_->registry(); }

  // What closing this window's entries recorded, for Cmd+Z: the profile's,
  // or a blank window's own.
  ClosedEntries& closed_entries();

  bool is_parking_window() const { return is_parking_window_; }
  // A window with a space of its own, apart from the profile's: no favorites,
  // no Pinned, no other spaces, and nothing of it is kept once it closes
  // (docs/design/spaces.md, "Blank windows").
  bool is_blank_window() const { return !!blank_closed_entries_; }
  // Set during SwitchToSpace(), while the window has no bridge for a moment,
  // and for good once the window swapped away.
  bool is_switching() const { return switching_ || swapped_away_; }
  // The window is swapping to another profile's space
  // (SwitchWindowToSpace()): it's about to empty and close, or to be kept as
  // its profile's standby window.
  bool swapped_away() const { return swapped_away_; }
  // Kept, empty and hidden, as its profile's standby window
  // (SpaceService::standby_window()); still swapped_away().
  bool standby() const { return standby_; }
  // Runs |callback| when the layout or pane sizes of a split in this
  // window's space change (docs/design/sidebar.md, "Split layouts"), for
  // MultiContentsView, which draws splits of more than two tabs and grids
  // from their entries (compass::SplitPanesSource).
  base::CallbackListSubscription AddSplitLayoutCallback(
      base::RepeatingClosure callback) {
    return split_layout_callbacks_.Add(std::move(callback));
  }
  void NotifySplitLayoutChanged() { split_layout_callbacks_.Notify(); }

  // Whether its tabs get entries in the sidebar, once they show a page: not
  // the parking window's (they have theirs), nor a Little Window's.
  bool has_entries() const { return !is_parking_window_ && !outside_sidebar_; }

  // False for a moment while the window switches spaces.
  bool has_tab_strip_bridge() const { return !!bridge_; }
  // Not for the parking window.
  TabStripBridge& tab_strip_bridge() {
    CHECK(bridge_);
    return *bridge_;
  }

  // Shows |space| in this window. The live tabs of the space it showed go to
  // another window showing that space, or to the parking window; those of
  // |space| come back from the parking window. See docs/design/spaces.md,
  // "Switching, step by step".
  void SwitchToSpace(SpaceModel& space);
  // The window, just restored, shows |space|: its restored tabs take over
  // |space|'s entries, and those with none in any space become new ones there
  // (PlaceRestoredTabs()). It keeps showing the tab it shows.
  void TakeRestoredTabsTo(SpaceModel& space);

  // Adds "Space N" at the end of the profile's spaces and shows it: the
  // sidebar's +, the command bar's "New space" and the macOS Spaces menu.
  // |synced| false makes a space that stays on this device ("New space on
  // this device").
  void AddSpaceAndSwitch(bool synced = true);

  // For a window just opened on its space, with no tabs, by a swap (see
  // SwitchWindowToSpace()): steps 3 to 5 of a switch. The space's parked tabs
  // come in, and the entry it showed last is shown. With nothing open, the
  // empty tab shows, unless |reopen_last_entry|: the space moved here from
  // another profile, whose tabs closed, and its last entry loads again.
  void EnterSpace(bool reopen_last_entry = false);
  // The other half of a swap, in two steps. BeginSwap(): the window is
  // swapping away; its page stops taking requests (OnSwappedAway()), and it
  // can't swap again. It shows its tabs until the new window has taken its
  // place. LeaveForSwap(): every tab leaves, favorites' too, as in step 6 of a
  // switch, and the emptied window closes, unless its profile keeps it as
  // the standby window.
  void BeginSwap();
  void LeaveForSwap();
  // The standby window takes |space|'s side of a swap again, as a window just
  // opened on it would (SwitchWindowToSpace()); EnterSpace() follows.
  void ReturnFromStandby(SpaceModel& space);
  // Something other than a switch used the standby window (a tab put in it,
  // or it was shown): it becomes an ordinary window of its profile, on the
  // space used last, with the tabs it was given.
  void WakeFromStandby();

  // A swipe in the sidebar is pulling in |space|, |progress| (0 to 1) of the
  // way, before it switches; null ends it. SwitchToSpace() ends it too,
  // without OnSpacePreviewChanged(). See docs/design/spaces.md, "Swiping".
  void SetSpacePreview(SpaceModel* space, double progress);
  // The space being pulled in, or null; gone spaces aren't.
  SpaceModel* preview_space();
  double preview_progress() const { return preview_progress_; }

  // The entries selected in this window's sidebar (docs/design/sidebar.md,
  // "Selecting several entries"), as its page last sent them, in its order;
  // empty for none. Cmd+D acts on them (TogglePinActiveEntry()). Their
  // nodes may have gone since: look them up.
  const std::vector<base::Uuid>& sidebar_selection() const {
    return sidebar_selection_;
  }
  void set_sidebar_selection(std::vector<base::Uuid> selection) {
    sidebar_selection_ = std::move(selection);
  }

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // SpaceList::Observer:
  void OnSpaceWillBeRemoved(SpaceModel& space) override;

 private:
  void OnActiveTabChanged(BrowserWindowInterface* browser);
  // Notes the entry the window shows as the one its space shows again. Also as
  // the space leaves: a new tab is active before it has its entry.
  void RememberShownEntry();
  void OnWindowBecameActive(BrowserWindowInterface* browser);

  // SwitchToSpace(), running |hand_over| while the window has no bridge: it
  // may give some of the window's tabs to |space|'s entries. With
  // |keep_shown_favorite|, a favorite it shows that |space| has too stays on
  // screen.
  void SwitchToSpaceWith(SpaceModel& space,
                         bool keep_shown_favorite,
                         base::FunctionRef<void()> hand_over);
  // Steps 3 to 5 of a switch, for the space the window now shows. See
  // EnterSpace() for |reopen_last_entry|, and SwitchToSpaceWith() for
  // |keep_shown_favorite|.
  void EnterCurrentSpace(bool reopen_last_entry = false,
                         bool keep_shown_favorite = false);
  // Step 6 of a switch: |leaving| go to another window showing their space
  // (favorites' to the parking window), else to the parking window; blank
  // Today tabs and placeholders close. |keep_one| keeps the strip from
  // emptying.
  void MoveTabsOut(const std::vector<tabs::TabHandle>& leaving,
                   SpaceModel& leaving_space,
                   bool keep_one);
  // |arrived|, tabs of the window's space, came from a window that swapped
  // away from it after this one entered it (a quick swap back, before the
  // old window had parked them). If the window still shows the empty tab it
  // opened on entering, the space's last active tab shows instead, else the
  // first of them, as if they had been there to enter.
  void OnSpaceTabsArrived(const std::vector<tabs::TabInterface*>& arrived);

  // Another normal window of the profile that shows |space|, or null.
  BrowserWindowInterface* FindOtherWindowShowing(const SpaceModel& space);

  // As the window goes, the spaces that were its own (an incognito window
  // with prefs::IncognitoWindows::kSeparate) go too, once it's gone and if
  // no other window shows them: their tabs with them.
  void RemoveOwnSpaces();

  const raw_ptr<BrowserWindowInterface> browser_;
  // Outlives the window: it belongs to the profile.
  const raw_ptr<SpaceService> service_;
  raw_ptr<SpaceModel> space_;
  const bool is_parking_window_;
  // A little window (see CreatingWindowOutsideSidebar()) or undocked
  // DevTools: its tabs aren't the sidebar's.
  const bool outside_sidebar_;
  // Set for a blank window only.
  const std::unique_ptr<ClosedEntries> blank_closed_entries_;
  bool switching_ = false;
  bool swapped_away_ = false;
  bool standby_ = false;
  // By ID: the space can be deleted mid-swipe.
  base::Uuid preview_space_id_;
  double preview_progress_ = 0;
  // Null for the parking window.
  std::unique_ptr<TabStripBridge> bridge_;
  // The empty tab the window opened on entering its space, having nothing of
  // it to show (EnterCurrentSpace()). See OnSpaceTabsArrived().
  tabs::TabHandle entered_empty_tab_;
  std::vector<base::Uuid> sidebar_selection_;

  base::ObserverList<Observer> observers_;
  base::RepeatingClosureList split_layout_callbacks_;
  base::CallbackListSubscription active_tab_subscription_;
  base::CallbackListSubscription did_become_active_subscription_;

  // Makes From() work. Upstream's EmbedderBrowserWindowFeatures::From() can't
  // be used: it never registers itself.
  ui::ScopedUnownedUserData<WindowFeatures> scoped_data_holder_;
};

// The entry a window switching to |space| would show, as far as can be told
// beforehand (SwitchToSpace(), step 5): its last active entry, open or not
// (the switch loads it), else its first entry with a tab. Null when it has
// neither: the window then shows the empty tab, which has no entry. For the
// sidebar's previews.
SidebarNode* PredictShownEntry(SpaceService& service, SpaceModel& space);

// Moves |node|, an entry of one of |profile|'s spaces, to |target|: a pinned
// entry to the end of |target|'s Pinned, a Today entry to the end of its
// Today. Its live tabs go with it, out of windows showing the space it left,
// to a window showing |target| or to the parking window. A window whose
// active tab leaves shows another one. Entries that can't go there (a folder
// into Today) stay. See docs/design/spaces.md, "Moving entries".
void MoveEntryToSpace(Profile* profile, SidebarNode* node, SpaceModel& target);

// Moves |node|, an entry of one of |profile|'s spaces or one of its favorites,
// into |new_parent| at |index| in |target|: another space or the favorites.
// Into the favorites, its live tab stays where it is (docs/design/
// command-bar.md, "Slice 4"); into a space, its live tabs move as for
// MoveEntryToSpace(). Moves |target| can't take are ignored.
void MoveEntry(Profile* profile,
               SidebarNode* node,
               SpaceModel& target,
               SidebarNode* new_parent,
               size_t index);

// Each window that shows one of |leaving| shows another of its tabs: the
// nearest before it that isn't leaving, else the first after it, else an empty
// one.
void ShowTabsOtherThan(const std::vector<tabs::TabHandle>& leaving);

// Moves the live tab of |favorite|, if only one space shows it, out of a window
// that shows another space: to one showing that space, else to the parking
// window. Not the tab a window shows. See docs/design/sidebar.md, "Favorites
// per space".
void SendFavoriteTabHome(SpaceService& service, const SidebarNode& favorite);

// Chrome restored a session of |service|'s profile, and its sidebar file
// loaded: each restored window goes to the space it showed, and its tabs take
// over that space's entries instead of being new ones (RestoredTabMatcher). See
// docs/design/spaces.md, "Startup".
// With |send_to_other_spaces|, a tab only another space has an entry for goes
// there.
void PlaceRestoredTabs(SpaceService& service, bool send_to_other_spaces);

// Deletes |space|, one of |profile|'s, unless it's the switcher's only space.
// Windows showing it switch to the space after it in the switcher (before it,
// if it's last), swapping if that's another profile's; then its tabs close
// and its entries go. A profile whose last space goes leaves the switcher.
// See docs/design/spaces.md, "Deleting a space".
void DeleteSpace(Profile* profile, SpaceModel& space);

// Assigns |space|, one of |from|'s, to |to|, as Arc does: a space of |to|
// takes its place in the switcher with its ID (so sync sees the same space
// move between the profiles' accounts), name, color, entries and archive.
// Its live tabs can't change profile: they close, their entries stay, and
// windows showing it swap to a window of |to| that loads the entry it showed.
// Link rules for it go along (MoveLinkRulesToProfile()).
// |from| leaves the switcher if that was its last space. See
// docs/design/spaces.md, "Assigning a profile".
// |new_profile|: |to| was just made for it, so its empty starting spaces go
// even if it's listed already.
void MoveSpaceToProfile(Profile* from,
                        SpaceModel& space,
                        Profile* to,
                        bool new_profile = false);

// MoveSpaceToProfile() for space |space_id| and the profile at
// |profile_path|, or a new profile if there's none, once that profile and its
// sidebar file have loaded. Does nothing if either is gone by then.
void AssignSpaceToProfile(const base::Uuid& space_id,
                          std::optional<base::FilePath> profile_path);

// Makes the new profile AssignSpaceToProfile() asks for, and runs |loaded|
// with it (null if that failed); returns false, without taking |loaded|, to
// leave it to a plain CreateMultiProfileAsync(). Sync sets one
// (CompassSyncService::CreateProfileInChain()), so that a profile made while
// the chain runs is made in it and syncs without a restart.
using NewProfileMaker = bool (*)(base::OnceCallback<void(Profile*)>& loaded);
void SetNewProfileMaker(NewProfileMaker maker);

// Makes a new profile, as AssignSpaceToProfile() does (in the sync chain when
// it runs), and runs |loaded| with it, or with null if that failed.
void CreateProfileForSpaces(base::OnceCallback<void(Profile*)> loaded);

// Adds a space at the end of |profile|'s, once its sidebar file has loaded.
// A profile that isn't in the switcher joins it with the spaces it has
// instead (a new profile's starting space).
void AddSpaceToProfile(Profile* profile);

// Shows |space|, one of |profile|'s spaces, in |browser|'s window. A space of
// the window's profile rebinds the window (SwitchToSpace()). One of another
// profile swaps it: a window of that profile opens on |space| at the same
// bounds, and |browser| empties and closes. Returns the window now showing
// |space|, or null if it couldn't. See docs/design/spaces.md, slice 3. See
// EnterSpace() for |reopen_last_entry|, which only a swap uses.
BrowserWindowInterface* SwitchWindowToSpace(BrowserWindowInterface* browser,
                                            Profile* profile,
                                            SpaceModel& space,
                                            bool reopen_last_entry = false);

// The spaces |browser|'s window can switch to, in the switcher's order: every
// listed profile's (SpaceDirectory), or only its profile's in an
// off-the-record window.
std::vector<SpaceDirectory::Entry> GetSwitchableSpaces(
    BrowserWindowInterface* browser);
// The one of those with |id|, or an empty entry.
SpaceDirectory::Entry FindSwitchableSpace(BrowserWindowInterface* browser,
                                          const base::Uuid& id);

// Opens the windows of swaps. Tests can't create real windows.
using SwapWindowFactory = base::RepeatingCallback<BrowserWindowInterface*(
    Profile*,
    const gfx::Rect& bounds,
    ui::mojom::WindowShowState show_state)>;
void SetSwapWindowFactoryForTesting(SwapWindowFactory factory);

// Whether the window being built is a swap's, which opens hidden and only
// shows once it has taken the old window's place.
bool IsCreatingSwapWindow();

// Builds |profile|'s standby window ahead (SpaceService::standby_window()),
// hidden and empty, as a swap from |like| would, so the first switch to one
// of its spaces takes it rather than building a window (about 65 ms of the
// switch). Null if the profile has one already, is |like|'s, or isn't
// listed, or while quitting.
BrowserWindowInterface* BuildStandbyWindow(Profile* profile,
                                           BrowserWindowInterface* like);

// Puts |window|, which a swap just opened with its tabs, in |old|'s place:
// shows it without a flicker once it has painted, then runs |leave|, which
// empties |old|. Set by the views layer (docs/design/spaces.md, "Swapping
// the window"); without one, |window| shows at once.
using SwapPresenter =
    base::RepeatingCallback<void(BrowserWindowInterface* old,
                                 BrowserWindowInterface* window,
                                 base::OnceClosure leave)>;
void SetSwapPresenter(SwapPresenter presenter);

// Called when |browser|'s window is asked to close, before beforeunload
// handlers run. Hands its tabs to the most recently active other window of
// the profile that shows the same space, unless the app is quitting. Returns
// true if it did; the emptied window then closes on its own, and the caller
// must not go on closing it. See docs/design/sidebar.md, "Window sync".
bool HandOffTabsBeforeClose(BrowserWindowInterface* browser);

// Called by Browser::TabStripEmpty() and UnloadController::TabStripEmpty()
// (see patches/) when |browser|'s last tab has gone, unless the window is
// closing; both get the same answer. Returns true if the window stays
// open: its last tab was closed (not moved to another window), and an empty
// tab with the command bar follows in a moment. The caller must then not close
// the window. See docs/design/command-bar.md, "No new tab page".
bool KeepWindowWithNoTabs(BrowserWindowInterface* browser);

// Whether |contents| is a tab in its profile's parking window: alive, but in
// no window the user can see. Upstream's auto picture-in-picture counts a tab
// moved there as switched away from (see docs/design/picture-in-picture.md).
bool IsInParkingWindow(content::WebContents* contents);

// Whether |contents| is the live tab of an entry in a space that stays on
// this device (SpaceModel::synced() off), or its space isn't known yet.
// Upstream's session sync asks, and leaves such tabs out of this device's open
// tabs (docs/design/sync.md, "Spaces that don't sync").
bool IsInUnsyncedSpace(content::WebContents* contents);

// |profile|'s most recently active window the user can see tabs in (normal,
// not parking, not closing or swapped away), or null. Not a blank window:
// links and entries from elsewhere don't go there.
BrowserWindowInterface* FindLastActiveWindow(Profile* profile);

// The same among all windows that can switch to a space of |profile|: its own
// and, if it can be listed in the switcher (SpaceDirectory), other such
// profiles'. Never an off-the-record one.
BrowserWindowInterface* FindLastActiveWindowFor(Profile* profile);

// Held while creating a window whose tabs stay out of the sidebar (a little
// window, docs/design/little-window.md): its bridge mirrors nothing, so its
// page becomes an entry only when it moves into a window of a space.
[[nodiscard]] base::AutoReset<bool> CreatingWindowOutsideSidebar();
// Opens a blank window (WindowFeatures::is_blank_window()) of |from|'s
// profile beside it, on an empty tab and with the sidebar hidden.
BrowserWindowInterface* OpenBlankWindow(BrowserWindowInterface* from);
// Whether |browser| is one: closing it leaves nothing to reopen
// (UnloadController, see patches/).
bool IsBlankWindow(BrowserWindowInterface* browser);

// The most recently active usable normal window of |profile| that shows
// |space|, or null.
BrowserWindowInterface* FindLastActiveWindowShowing(Profile* profile,
                                                    const SpaceModel& space);

// Shows |contents|, a tab in its profile's parking window, as a click on its
// entry would: the window the user was in last switches to the tab's space
// (another profile's too) and activates it. For pages and picture-in-picture
// windows asking to focus their tab (BrowserWebContentsDelegate::
// ActivateContents()), which would otherwise show the parking window. Returns
// false for any other tab. See docs/design/picture-in-picture.md, "Back to
// tab".
bool RevealParkedTab(content::WebContents* contents);

// Archives the Today entries of |profile|'s spaces that have gone unseen for
// their space's delay, as of |now| (see SpaceModel::ArchiveIdleEntries()).
// Entries shown in a window, or playing sound, stay. See
// docs/design/sidebar.md, "Today auto-archive".
void ArchiveIdleTodayEntries(Profile* profile, base::Time now);

// Whether |entry|, one of |profile|'s, shows in one of its windows (a
// placeholder counts) or one of its tabs plays sound: what the archiver
// spares.
bool IsEntryInUse(Profile* profile, const SidebarNode& entry);

// Whether |entry| (or a pane of it) is the shown tab of the window that has
// the focus. Sync keeps such an entry when another device closes it
// (docs/design/sync.md, "Today across devices").
bool IsEntryShownInFocusedWindow(Profile* profile, const SidebarNode& entry);

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_WINDOW_FEATURES_H_
