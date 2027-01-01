// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/space_service.h"

#include <optional>
#include <utility>

#include "base/auto_reset.h"
#include "base/check.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sync/session_sync_service_factory.h"
#include "chrome/browser/sync/sessions/sync_sessions_web_contents_router.h"
#include "chrome/browser/sync/sessions/sync_sessions_web_contents_router_factory.h"
#include "chrome/browser/sync/sync_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/desktop_browser_window_capabilities.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "compass/browser/easels/easel_store.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/sidebar_store.h"
#include "compass/browser/ui/easels/easel_titles.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sync/service/sync_service.h"
#include "components/sync_sessions/open_tabs_ui_delegate.h"
#include "components/sync_sessions/session_sync_service.h"
#include "components/sync_sessions/synced_session.h"
#include "ui/base/base_window.h"

namespace compass {

namespace {

const char kUserDataKey[] = "compass_space_service";

constexpr base::FilePath::CharType kStoreFileName[] =
    FILE_PATH_LITERAL("Compass Sidebar.json");

// The first auto-archive pass waits for session restore to hand its tabs
// their saved entries.
constexpr base::TimeDelta kFirstArchiveDelay = base::Seconds(30);
// Delays are hours or more, so this is precise enough.
constexpr base::TimeDelta kArchiveInterval = base::Minutes(10);

BrowserWindowInterface* CreateParkingWindow(Profile* profile) {
  // A popup, so upstream never picks it for new tabs or links from other
  // apps, and never restored as a window.
  BrowserWindowCreateParams params(BrowserWindowInterface::TYPE_POPUP, profile,
                                   /*from_user_gesture=*/false);
  params.omit_from_session_restore = true;
  return CreateBrowserWindow(std::move(params));
}

// Set by --compass-archive-hour-seconds.
std::optional<base::TimeDelta> GetShortArchiveHour() {
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  int seconds = 0;
  if (!command_line->HasSwitch(kArchiveHourSecondsSwitch) ||
      !base::StringToInt(
          command_line->GetSwitchValueASCII(kArchiveHourSecondsSwitch),
          &seconds) ||
      seconds <= 0) {
    return std::nullopt;
  }
  return base::Seconds(seconds);
}

// The tab entry under |node| (itself included) used most recently, by its
// saved time, or null if none has been used.
SidebarNode* FindMostRecentTab(SidebarNode* node) {
  if (node->type() == SidebarNode::Type::kTab) {
    return node->last_active().is_null() ? nullptr : node;
  }
  SidebarNode* latest = nullptr;
  for (const auto& child : node->children()) {
    SidebarNode* tab = FindMostRecentTab(child.get());
    if (tab && (!latest || tab->last_active() > latest->last_active())) {
      latest = tab;
    }
  }
  return latest;
}

}  // namespace

base::TimeDelta GetArchiveHour() {
  return GetShortArchiveHour().value_or(base::Hours(1));
}

SpaceService::SpaceService(Profile* profile)
    : profile_(profile),
      parking_window_factory_(base::BindRepeating(&CreateParkingWindow)) {
  // Incognito keeps nothing past its windows, so it has no Pinned
  // (docs/design/sidebar.md, "Incognito").
  if (profile->IsOffTheRecord()) {
    space_list_.RemovePinnedSections();
  }
  favorites_pref_.Init(profile->GetPrefs());
  favorites_pref_.Add(
      prefs::kFavoritesPerSpace,
      base::BindRepeating(&SpaceService::OnFavoritesPerSpacePrefChanged,
                          base::Unretained(this)));
  space_list_.SetFavoritesPerSpace(
      profile->GetPrefs()->GetBoolean(prefs::kFavoritesPerSpace));
  space_list_.AddObserver(this);
  registry_.AddObserver(this);
  space_observations_.AddObservation(&space_list_.favorites());
  for (const auto& space : space_list_.spaces()) {
    OnSpaceAdded(*space);
  }
  if (!profile->IsOffTheRecord()) {
    store_ = std::make_unique<SidebarStore>(
        profile->GetPath().Append(kStoreFileName), &space_list_);
    session_restored_subscription_ =
        SessionRestore::RegisterOnSessionRestoredCallback(base::BindRepeating(
            &SpaceService::OnSessionRestored, base::Unretained(this)));
    // The service lives as long as the profile, and so does its store.
    store_->Load(
        base::BindOnce(&SpaceService::OnLoaded, base::Unretained(this)));
  } else {
    OnLoaded();
  }
  if (SpaceDirectory::IsListable(profile)) {
    if (SpaceDirectory* directory = SpaceDirectory::Get()) {
      directory->OnServiceCreated(profile, this);
    }
  }
}

SpaceService::~SpaceService() {
  if (SpaceDirectory* directory = SpaceDirectory::GetIfExists()) {
    directory->OnServiceDestroyed(this);
  }
  // These observe the list, so they go first.
  easel_titles_.reset();
  sync_attachment_.reset();
  store_.reset();
  space_observations_.RemoveAllObservations();
  registry_.RemoveObserver(this);
  space_list_.RemoveObserver(this);
}

// static
SpaceService* SpaceService::Get(Profile* profile) {
  auto* service =
      static_cast<SpaceService*>(profile->GetUserData(kUserDataKey));
  if (!service) {
    service = new SpaceService(profile);
    profile->SetUserData(kUserDataKey, base::WrapUnique(service));
  }
  return service;
}

// static
SpaceService* SpaceService::GetIfExists(Profile* profile) {
  return static_cast<SpaceService*>(profile->GetUserData(kUserDataKey));
}

void SpaceService::SetSyncAttachment(std::unique_ptr<Attachment> attachment) {
  // The old one goes first: both may observe the list.
  sync_attachment_.reset();
  sync_attachment_ = std::move(attachment);
}

RestoredTabMatcher& SpaceService::restored_tab_matcher(
    const SpaceModel& space) {
  auto it = matchers_.find(&space);
  CHECK(it != matchers_.end());
  return *it->second;
}

SidebarNode* SpaceService::GetLastActiveNode(SpaceModel& space) {
  auto it = last_active_nodes_.find(&space);
  if (it != last_active_nodes_.end()) {
    if (SidebarNode* node = space.FindById(it->second)) {
      return node;
    }
    if (SidebarNode* favorite = space_list_.favorites().FindById(it->second);
        favorite && space_list_.GetFavoriteSpace(*favorite) == &space) {
      return favorite;
    }
  }
  SidebarNode* latest = nullptr;
  auto consider = [&latest](SidebarNode* root) {
    SidebarNode* tab = FindMostRecentTab(root);
    if (tab && (!latest || tab->last_active() > latest->last_active())) {
      latest = tab;
    }
  };
  consider(space.pinned_root());
  consider(space.today_root());
  // Those of the favorites only it shows.
  for (const auto& favorite :
       space_list_.favorites().pinned_root()->children()) {
    if (space_list_.GetFavoriteSpace(*favorite) == &space) {
      consider(favorite.get());
    }
  }
  return latest;
}

void SpaceService::SetLastActiveNode(const SpaceModel& space,
                                     const SidebarNode& node) {
  last_active_nodes_[&space] = node.id();
}

void SpaceService::RunWhenLoaded(base::OnceClosure callback) {
  if (loaded_) {
    std::move(callback).Run();
  } else {
    when_loaded_.push_back(std::move(callback));
  }
}

BrowserWindowInterface* SpaceService::GetOrCreateParkingWindow() {
  if (!parking_window()) {
    base::AutoReset<bool> creating(&creating_parking_window_, true);
    parking_window_ = parking_window_factory_.Run(profile_);
    CHECK(parking_window_);
  }
  return parking_window_;
}

BrowserWindowInterface* SpaceService::parking_window() const {
  return parking_window_ && !parking_window_->IsDeleteScheduled()
             ? parking_window_.get()
             : nullptr;
}

void SpaceService::SetWindowOwner(const base::Uuid& space_id,
                                  const BrowserWindowInterface* window) {
  window_owners_[space_id] = window;
}

const BrowserWindowInterface* SpaceService::GetWindowOwner(
    const base::Uuid& space_id) const {
  auto it = window_owners_.find(space_id);
  return it == window_owners_.end() ? nullptr : it->second.get();
}

std::vector<base::Uuid> SpaceService::ReleaseWindowSpaces(
    const BrowserWindowInterface* window) {
  std::vector<base::Uuid> released;
  for (const auto& [id, owner] : window_owners_) {
    if (owner == window) {
      released.push_back(id);
    }
  }
  for (const base::Uuid& id : released) {
    window_owners_.erase(id);
  }
  return released;
}

SpaceModel* SpaceService::AddWindowSpace() {
  const SpaceModel& active = space_list_.active_space();
  SpaceModel* space = space_list_.AddWindowSpace();
  space->SetColor(active.color());
  space->SetGradient(active.gradient());
  space->SetIntensity(active.intensity());
  space->SetGrain(active.grain());
  space->SetTranslucency(active.translucency());
  space->SetAppearance(active.appearance());
  OnSpaceAdded(*space);
  return space;
}

void SpaceService::RemoveWindowSpace(const base::Uuid& id) {
  SpaceModel* space = space_list_.FindSpace(id);
  if (!space || !space_list_.IsWindowSpace(*space)) {
    return;
  }
  OnSpaceWillBeRemoved(*space);
  space_list_.RemoveWindowSpace(*space);
}

bool SpaceService::IsParkingWindow(const BrowserWindowInterface* browser) const {
  return browser && browser == parking_window_;
}

void SpaceService::OnParkingWindowDestroyed(
    const BrowserWindowInterface* browser) {
  // A newer one may have replaced it already.
  if (parking_window_ == browser) {
    parking_window_ = nullptr;
  }
}

void SpaceService::CloseParkingWindow() {
  BrowserWindowInterface* parking = parking_window();
  if (!parking) {
    return;
  }
  // It stays open while empty (KeepWindowWithNoTabs()), so an empty one is
  // closed here; one with tabs closes on its own once they all have.
  if (parking->GetTabStripModel()->empty()) {
    parking->GetWindow()->Close();
  } else {
    parking->GetTabStripModel()->CloseAllTabs();
  }
}

BrowserWindowInterface* SpaceService::standby_window() const {
  return standby_window_ && !standby_window_->IsDeleteScheduled() &&
                 !standby_window_->capabilities()->IsAttemptingToCloseBrowser()
             ? standby_window_.get()
             : nullptr;
}

bool SpaceService::OfferStandbyWindow(BrowserWindowInterface* browser) {
  if (standby_window()) {
    return false;
  }
  standby_window_ = browser;
  return true;
}

BrowserWindowInterface* SpaceService::TakeStandbyWindow() {
  BrowserWindowInterface* standby = standby_window();
  standby_window_ = nullptr;
  return standby;
}

void SpaceService::OnStandbyWindowGone(const BrowserWindowInterface* browser) {
  if (standby_window_ == browser) {
    standby_window_ = nullptr;
  }
}

void SpaceService::CloseStandbyWindow() {
  // Empty: kept open only as the standby window (KeepWindowWithNoTabs()).
  if (BrowserWindowInterface* standby = TakeStandbyWindow()) {
    standby->GetWindow()->Close();
  }
}

void SpaceService::OnUnlisted() {
  CloseStandbyWindow();
  if (BrowserWindowInterface* parking = parking_window();
      parking && parking->GetTabStripModel()->empty()) {
    CloseParkingWindow();
  }
}

void SpaceService::SetParkingWindowFactoryForTesting(
    ParkingWindowFactory factory) {
  parking_window_factory_ = std::move(factory);
}

void SpaceService::ArchiveIdleEntries() {
  ArchiveIdleTodayEntries(profile_, base::Time::Now());
}

void SpaceService::OnSpaceAdded(SpaceModel& space) {
  auto matcher = std::make_unique<RestoredTabMatcher>(profile_, &space,
                                                      &space_list_, &registry_);
  if (loaded_) {
    matcher->OnLoaded();
  }
  matchers_[&space] = std::move(matcher);
  space_observations_.AddObservation(&space);
  // Favorites that came before their space (sync) showed in every one.
  SendFavoriteTabsHomeSoon();
}

void SpaceService::OnSpaceWillBeRemoved(SpaceModel& space) {
  // Its nodes go with it, without OnNodeWillBeRemoved(). DeleteSpace()
  // closed its parked tabs already; a space sync removes hasn't.
  CloseParkedTabsUnder(space.today_root());
  if (space.pinned_root()) {
    CloseParkedTabsUnder(space.pinned_root());
  }
  if (space_observations_.IsObservingSource(&space)) {
    space_observations_.RemoveObservation(&space);
  }
  matchers_.erase(&space);
  last_active_nodes_.erase(&space);
  window_owners_.erase(space.id());
}

void SpaceService::OnNodeWillBeRemoved(const SidebarNode& node) {
  CloseParkedTabsUnder(&node);
}

void SpaceService::OnNodeChanged(const SidebarNode& node) {
  if (!registry_.GetTab(&node)) {
    return;
  }
  if (space_list_.GetFavoriteSpace(node)) {
    SendFavoriteTabsHomeSoon();
  }
  if (space_list_.favorites().pinned_root()->Contains(&node)) {
    // Perhaps its space.
    UpdateSessionSyncSoon();
  }
}

void SpaceService::OnNodeWillMoveToSpace(const SidebarNode& node) {
  UpdateSessionSyncSoon();
}

void SpaceService::OnSpaceChanged(const SpaceModel& space) {
  if (!space.synced() || !kept_from_sync_.empty()) {
    UpdateSessionSyncSoon();
  }
}

void SpaceService::OnNodeLiveChanged(const SidebarNode& node, bool live) {
  if (live) {
    UpdateSessionSyncSoon();
  }
}

bool SpaceService::KeepFromSessionSync(tabs::TabInterface* tab) {
  if (!StaysOnThisDevice(tab)) {
    return false;
  }
  kept_from_sync_.insert(tab->GetHandle());
  // Only session sync asks, so this doesn't create the sync service.
  if (!sync_observation_.IsObserving() && !profile_->ShutdownStarted()) {
    if (syncer::SyncService* sync =
            SyncServiceFactory::GetForProfile(profile_)) {
      sync_observation_.Observe(sync);
    }
  }
  return true;
}

bool SpaceService::StaysOnThisDevice(tabs::TabInterface* tab) const {
  if (const SidebarNode* node = registry_.GetNode(tab); node && loaded_) {
    return space_list_.StaysOnThisDevice(*node);
  }
  // Tabs outside the sidebar (a Little Window's) never have an entry.
  BrowserWindowInterface* browser = tab->GetBrowserWindowInterface();
  const WindowFeatures* features =
      browser ? WindowFeatures::From(browser) : nullptr;
  return features && features->has_entries();
}

void SpaceService::UpdateSessionSyncSoon() {
  if (updating_session_sync_) {
    return;
  }
  updating_session_sync_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SpaceService::UpdateSessionSync,
                                weak_factory_.GetWeakPtr()));
}

void SpaceService::UpdateSessionSync() {
  updating_session_sync_ = false;
  if (profile_->ShutdownStarted()) {
    return;
  }
  std::vector<tabs::TabHandle> kept;
  std::vector<content::WebContents*> back;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetProfile() != profile_) {
          return true;
        }
        for (tabs::TabInterface* tab : *browser->GetTabStripModel()) {
          if (StaysOnThisDevice(tab)) {
            kept.push_back(tab->GetHandle());
          } else if (kept_from_sync_.contains(tab->GetHandle())) {
            back.push_back(tab->GetContents());
          }
        }
        return true;
      });
  base::flat_set<tabs::TabHandle> now_kept(std::move(kept));
  if (now_kept == kept_from_sync_) {
    return;
  }
  kept_from_sync_ = std::move(now_kept);
  // Null off the record; does nothing while sessions don't sync.
  sync_sessions::SyncSessionsWebContentsRouter* router =
      sync_sessions::SyncSessionsWebContentsRouterFactory::GetForProfile(
          profile_);
  if (!router) {
    return;
  }
  for (content::WebContents* contents : back) {
    router->NotifyTabModified(contents, /*page_load_completed=*/false);
  }
  // It goes through the windows, and finds the tabs left out.
  router->NotifyTabModified(nullptr, /*page_load_completed=*/false);
}

void SpaceService::OnSyncCycleCompleted(syncer::SyncService* sync) {
  sync_sessions::SessionSyncService* session_sync =
      SessionSyncServiceFactory::GetForProfile(profile_);
  sync_sessions::OpenTabsUIDelegate* synced_tabs =
      session_sync ? session_sync->GetOpenTabsUIDelegate() : nullptr;
  const sync_sessions::SyncedSession* session = nullptr;
  if (!synced_tabs || !synced_tabs->GetLocalSession(&session)) {
    return;
  }
  for (const tabs::TabHandle& handle : kept_from_sync_) {
    tabs::TabInterface* tab = handle.Get();
    const SidebarNode* node = tab ? registry_.GetNode(tab) : nullptr;
    const sessions::SessionTab* synced_tab = nullptr;
    if (node && space_list_.StaysOnThisDevice(*node) &&
        synced_tabs->GetForeignTab(
            session->GetSessionTag(),
            sessions::SessionTabHelper::IdForTab(tab->GetContents()),
            &synced_tab)) {
      sync_sessions::SyncSessionsWebContentsRouterFactory::GetForProfile(
          profile_)
          ->NotifyTabModified(nullptr, /*page_load_completed=*/false);
      return;
    }
  }
}

void SpaceService::OnSyncShutdown(syncer::SyncService* sync) {
  sync_observation_.Reset();
}

void SpaceService::OnFavoritesPerSpacePrefChanged() {
  space_list_.SetFavoritesPerSpace(
      profile_->GetPrefs()->GetBoolean(prefs::kFavoritesPerSpace));
  SendFavoriteTabsHomeSoon();
}

void SpaceService::SendFavoriteTabsHomeSoon() {
  if (!space_list_.favorites_per_space() || sending_favorites_home_) {
    return;
  }
  sending_favorites_home_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SpaceService::SendFavoriteTabsHome,
                                weak_factory_.GetWeakPtr()));
}

void SpaceService::SendFavoriteTabsHome() {
  sending_favorites_home_ = false;
  for (const auto& favorite :
       space_list_.favorites().pinned_root()->children()) {
    SendFavoriteTabHome(*this, *favorite);
  }
}

void SpaceService::CloseParkedTabsUnder(const SidebarNode* node) {
  std::vector<tabs::TabHandle> parked;
  std::vector<const SidebarNode*> pending = {node};
  while (!pending.empty()) {
    const SidebarNode* next = pending.back();
    pending.pop_back();
    tabs::TabInterface* tab = registry_.GetTab(next);
    // A tab in a window is its TabStripBridge's
    // (TabStripBridge::OnNodeWillBeRemoved()); parked ones have no bridge.
    if (tab && IsParkingWindow(tab->GetBrowserWindowInterface())) {
      parked.push_back(tab->GetHandle());
    }
    for (const auto& child : next->children()) {
      pending.push_back(child.get());
    }
  }
  if (parked.empty()) {
    return;
  }
  for (const tabs::TabHandle& handle : parked) {
    registry_.Unregister(handle.Get());
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SpaceService::CloseParkedTabs,
                                weak_factory_.GetWeakPtr(), std::move(parked)));
}

void SpaceService::CloseParkedTabs(std::vector<tabs::TabHandle> tabs) {
  BrowserWindowInterface* parking = parking_window();
  if (!parking) {
    return;
  }
  TabStripModel* strip = parking->GetTabStripModel();
  for (const tabs::TabHandle& handle : tabs) {
    tabs::TabInterface* tab = handle.Get();
    // Still parked and still without an entry: one that moved on, or that
    // took another entry since, stays.
    const int index = tab ? strip->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (index != TabStripModel::kNoTab && !registry_.GetNode(tab)) {
      strip->CloseWebContentsAt(index, CLOSE_NONE);
    }
  }
}

void SpaceService::OnNodeMutingChanged(const SidebarNode& node, bool muted) {
  if (node.type() != SidebarNode::Type::kTab || node.muted() == muted) {
    return;
  }
  // Later: this can come in the middle of the registry's or a model's
  // notifications (a tab opening for a node), which don't allow nesting.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SpaceService::SetNodeMuted,
                                weak_factory_.GetWeakPtr(), node.id(), muted));
}

void SpaceService::SetNodeMuted(const base::Uuid& id, bool muted) {
  std::vector<SpaceModel*> spaces = {&space_list_.favorites()};
  for (const auto& space : space_list_.spaces()) {
    spaces.push_back(space.get());
  }
  for (SpaceModel* space : spaces) {
    if (SidebarNode* node = space->FindById(id)) {
      if (node->type() == SidebarNode::Type::kTab) {
        space->SetMuted(node, muted);
      }
      return;
    }
  }
}

void SpaceService::OnSessionRestored(Profile* profile, int tabs) {
  if (profile != profile_) {
    return;
  }
  if (!loaded_) {
    // OnLoaded() does it.
    session_restored_ = true;
    return;
  }
  // A single one is a tab of another device's, opened from the history page:
  // it stays where the user opened it. (A session of one tab shows it.)
  PlaceRestoredTabs(*this, /*send_to_other_spaces=*/tabs != 1);
}

void SpaceService::OnLoaded() {
  loaded_ = true;
  for (auto& [space, matcher] : matchers_) {
    matcher->OnLoaded();
  }
  // It counts as restoring for a moment after OnSessionRestored().
  if (session_restored_ || !SessionRestore::IsRestoring(profile_)) {
    PlaceRestoredTabs(*this, /*send_to_other_spaces=*/true);
  }
  const std::optional<base::TimeDelta> short_hour = GetShortArchiveHour();
  first_archive_timer_.Start(FROM_HERE,
                             short_hour.value_or(kFirstArchiveDelay), this,
                             &SpaceService::ArchiveIdleEntries);
  archive_timer_.Start(FROM_HERE, short_hour.value_or(kArchiveInterval), this,
                       &SpaceService::ArchiveIdleEntries);
  if (SpaceDirectory* directory = SpaceDirectory::GetIfExists()) {
    directory->OnServiceLoaded(this);
  }
  if (easels::EaselStore* easels = easels::EaselStore::Get(profile_)) {
    easel_titles_ = std::make_unique<easels::EaselTitleFollower>(
        easels, base::BindRepeating(
                    [](SpaceService* service) {
                      std::vector<SpaceModel*> models;
                      for (const auto& space :
                           service->space_list().spaces()) {
                        models.push_back(space.get());
                      }
                      models.push_back(&service->space_list().favorites());
                      return models;
                    },
                    base::Unretained(this)));
  }
  // Tabs were left out until now.
  UpdateSessionSyncSoon();
  for (base::OnceClosure& callback : std::exchange(when_loaded_, {})) {
    std::move(callback).Run();
  }
}

}  // namespace compass
