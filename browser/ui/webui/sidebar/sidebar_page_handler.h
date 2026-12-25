// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_SIDEBAR_SIDEBAR_PAGE_HANDLER_H_
#define COMPASS_BROWSER_UI_WEBUI_SIDEBAR_SIDEBAR_PAGE_HANDLER_H_

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/containers/flat_set.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_attributes_storage_observer.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "compass/browser/claude/claude_activity.h"
#include "compass/browser/rooms/room_service.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/claude/link_folder_namer.h"
#include "compass/browser/ui/claude/short_titler.h"
#include "compass/browser/ui/claude/today_tidier.h"
#include "compass/browser/ui/live_folders/live_folder_service.h"
#include "compass/browser/ui/live_folders/tab_preview_service.h"
#include "compass/browser/ui/send_tab/send_to_devices.h"
#include "compass/browser/ui/webui/sidebar/sidebar.mojom.h"
#include "compass/browser/whats_new/whats_new.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/sync_device_info/remote_device_info.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "ui/menus/simple_menu_model.h"

class BrowserWindowInterface;
class GURL;
class TabStripModel;

namespace send_tab_to_self {
class SendTabToSelfModel;
}  // namespace send_tab_to_self

namespace content {
class WebContents;
}  // namespace content

namespace compass {

class ClosedEntries;
class NowPlayingTracker;
class UpdateNotice;
class SidebarContextMenu;
class SidebarHoverCard;
class TabStripBridge;

// Serves the sidebar page its window's SpaceModel and acts on the page's
// requests. Sends the tree once, then the model's changes as they happen.
// Slice b of docs/design/sidebar.md.
class SidebarPageHandler : public sidebar::mojom::PageHandler,
                           public SpaceModel::Observer,
                           public SpaceList::Observer,
                           public SpaceDirectory::Observer,
                           public ProfileAttributesStorageObserver,
                           public WindowFeatures::Observer,
                           public LiveTabRegistry::Observer,
                           public claude::ClaudeActivity::Observer,
                           public LiveFolderService::Observer,
                           public LinkFolderNamer::Observer,
                           public TodayTidier::Observer,
                           public rooms::RoomService::Observer,
                           public TabPreviewService::Observer,
                           public whats_new::WhatsNew::Observer,
                           public TabStripModelObserver {
 public:
  // What the entries' context menus offer (docs/design/sidebar.md, "Context
  // menus").
  enum MenuCommand {
    kCopyLink = 1,
    kDuplicate,
    kReload,
    kPin,
    kUnpin,
    kAddToFavorites,
    // A favorite, with prefs::kFavoritesPerSpace (docs/design/sidebar.md,
    // "Favorites per space").
    kShowOnlyInThisSpace,
    kShowInEverySpace,
    kNewFolder,
    kRename,
    kMoveToSpace,
    kCloseTab,
    kRemove,
    kOpenInSplit,
    kSeparate,
    kMute,
    kUnmute,
    kSendToDevices,
    // A pinned tab or favorite that left its saved URL: make its page the
    // saved URL, or go back to it (docs/design/sidebar.md, "Pinned URL").
    kSetSavedUrl,
    kBackToSavedUrl,
    // Live folders (docs/design/live-folders.md, "UI").
    kNewLiveFolder,
    kRefreshLiveFolder,
    kEditLiveSource,
    kMarkAllSeen,
    kConvertToPlainFolder,
    // Claude's folder names (docs/design/ai-sidebar.md).
    kUndoName,
    kSuggestName,
    // Sharing with other people (docs/design/sync.md, "Rooms: clients"): a
    // pinned folder's share sheet, or an easel tab's easel's.
    kShare,
    // Asks Claude to make a tab preview plugin for the tab's site
    // (docs/design/claude.md, "Plugins").
    kMakePreview,
    // Asks Claude to make a live folder plugin.
    kDescribeLiveFolder,
    // Discards a live tab in the background; it loads again when shown
    // (docs/design/sidebar.md, "Hibernating").
    kHibernate,
    // A tab never hibernates on its own, or may again: a check item
    // (SidebarNode::keep_active(), docs/design/sidebar.md, "Hibernating").
    kKeepActive,
    // A tab tree's head: its tabs, at every depth, go to its level (#45,
    // docs/design/sidebar.md, "Tree-style tabs").
    kFlattenTabs,
    // A split's Layout submenu and its items (docs/design/sidebar.md,
    // "Split layouts").
    kSplitLayout,
    kLayoutSideBySide,
    kLayoutStacked,
    kLayoutGrid,
    // A folder's Color submenu (#35, docs/design/sidebar.md, "Folder
    // colors").
    kFolderColor,
    // The + menu's own items (docs/design/sidebar.md, "The + menu"); it also
    // has kNewFolder, kNewLiveFolder and kDescribeLiveFolder, for Pinned.
    kNewSpace,
    kNewEasel,
    // Then one per space in the "Move to Space" submenu, in their order.
    kMoveToSpaceFirst = 100,
    // Then one per device in "Send to Your Devices", in their order.
    kSendToDeviceFirst = 200,
    // Then a folder's colors: this plus the palette index (none is 0).
    kFolderColorFirst = 300,
  };

  // At most this many devices in "Send to Your Devices" (as Chromium's page
  // menu).
  static constexpr size_t kMaxSendTargets = send_to_devices::kMaxTargets;

  // Makes "Send to Your Devices" use |model|, as if sync offered it, while
  // set (tests). Null restores the profile's.
  static void SetSendTabModelForTesting(
      send_tab_to_self::SendTabToSelfModel* model);

  // |page_contents| is the sidebar page's, for its hover card and context
  // menus (null in tests).
  SidebarPageHandler(
      mojo::PendingReceiver<sidebar::mojom::PageHandler> receiver,
      mojo::PendingRemote<sidebar::mojom::Page> page,
      BrowserWindowInterface* browser,
      content::WebContents* page_contents = nullptr);
  SidebarPageHandler(const SidebarPageHandler&) = delete;
  SidebarPageHandler& operator=(const SidebarPageHandler&) = delete;
  ~SidebarPageHandler() override;

  BrowserWindowInterface* browser() const { return browser_; }

  // The page's pipes, for the handler of the window the page moves to (a
  // switch to another profile's space keeps the page). Calls the page made
  // since the switch started wait in them.
  std::pair<mojo::PendingReceiver<sidebar::mojom::PageHandler>,
            mojo::PendingRemote<sidebar::mojom::Page>>
  TakePipes();

  // Run whenever the page has taken a tree.
  void set_tree_shown_callback(base::RepeatingClosure callback) {
    tree_shown_callback_ = std::move(callback);
  }

  // sidebar::mojom::PageHandler:
  void RequestTree() override;
  void TreeShown() override;
  void ActivateNode(const std::string& id) override;
  void FocusSidebar() override;
  void CloseNode(const std::string& id) override;
  void ClearToday() override;
  void TidyToday() override;
  void UndoTidy(int32_t undo_tidy_id) override;
  void NewTab() override;
  void SetNodeMuted(const std::string& id, bool muted) override;
  void BackToSavedUrl(const std::string& id) override;
  void SetSelection(const std::vector<std::string>& ids) override;
  void ShowSelectionMenu(const std::vector<std::string>& ids,
                         int32_t x,
                         int32_t y) override;
  void CloseNodes(const std::vector<std::string>& ids) override;
  void MoveNodes(const std::vector<std::string>& ids,
                 const std::string& new_parent_id,
                 uint32_t index) override;
  void MoveNode(const std::string& id,
                const std::string& new_parent_id,
                uint32_t index) override;
  void OpenLink(const GURL& url,
                const std::string& parent_id,
                uint32_t index) override;
  void AddFolder(const std::string& parent_id,
                 uint32_t index,
                 const std::string& title) override;
  void NewEasel() override;
  void RenameFolder(const std::string& id, const std::string& title) override;
  void RenameTab(const std::string& id, const std::string& title) override;
  void SplitNode(const std::string& id,
                 const std::string& target_id,
                 bool first) override;
  void DropNodeOutside(const std::string& id, int32_t x, int32_t y) override;
  void SetFolderCollapsed(const std::string& id, bool collapsed) override;
  void DeleteNode(const std::string& id) override;
  void SwitchSpace(const std::string& id) override;
  void AddSpace() override;
  void ShowNewMenu(int32_t x, int32_t y) override;
  void ShowAppMenu() override;
  void AppMenuButtonMoved(int32_t x,
                          int32_t y,
                          int32_t width,
                          int32_t height) override;
  void SetPinnedCollapsed(bool collapsed) override;
  void RenameSpace(const std::string& id, const std::string& name) override;
  void SetSpaceColor(const std::string& id,
                     sidebar::mojom::SpaceColorPtr color) override;
  void SetSpaceGradient(
      const std::string& id,
      std::vector<sidebar::mojom::SpaceColorPtr> gradient) override;
  void SetSpaceIntensity(const std::string& id, double intensity) override;
  void SetSpaceGrain(const std::string& id, double grain) override;
  void SetSpaceTranslucency(const std::string& id,
                            double translucency) override;
  void SetSpaceAppearance(const std::string& id,
                          sidebar::mojom::SpaceAppearance appearance) override;
  void SetSpaceIcon(const std::string& id,
                    sidebar::mojom::SpaceIconPtr icon) override;
  void SetSpaceProfile(const std::string& id,
                       const std::optional<std::string>& profile_id) override;
  void DeleteSpace(const std::string& id) override;
  void MoveSpace(const std::string& id, uint32_t index) override;
  void MoveNodeToSpace(const std::string& id,
                       const std::string& space_id) override;
  void GetSpaceTree(const std::string& id,
                    GetSpaceTreeCallback callback) override;
  void PreviewSpace(const std::optional<std::string>& id,
                    double progress) override;
  void SetArchiveAfter(const std::string& space_id, uint32_t hours) override;
  void SetSpaceSynced(const std::string& space_id, bool synced) override;
  void EditSpace(const std::string& space_id,
                  int32_t x,
                  int32_t y,
                  int32_t width,
                  int32_t height) override;
  void GetRoomNotices(GetRoomNoticesCallback callback) override;
  void DismissRoomNotice(const std::string& room_id) override;

  // rooms::RoomService::Observer:
  void OnRoomsChanged() override;
  void ToggleArchive(int32_t x,
                     int32_t y,
                     int32_t width,
                     int32_t height) override;
  void ShowHoverCard(const std::string& id,
                     int32_t row_top,
                     int32_t row_height) override;
  void HideHoverCard() override;
  void ReleaseHoverCard() override;
  void PrefetchHoverPreview(const std::string& id) override;
  void ShowContextMenu(const std::string& id, int32_t x, int32_t y) override;
  void ActOnNowPlaying(const std::string& id,
                       sidebar::mojom::NowPlayingAction action) override;
  void SetNowPlayingVolume(const std::string& id, double volume) override;
  void ActOnUpdateNotice(sidebar::mojom::UpdateNoticeAction action) override;
  void ActOnWhatsNewNotice(
      sidebar::mojom::WhatsNewNoticeAction action) override;
  void EditLiveFolder(const std::optional<std::string>& parent_id,
                      const std::optional<std::string>& folder_id,
                      int32_t x,
                      int32_t y,
                      int32_t width,
                      int32_t height) override;
  void RefreshLiveFolder(const std::string& id) override;

  // LiveFolderService::Observer:
  void OnLiveFolderStateChanged(const base::Uuid& folder_id) override;

  // LinkFolderNamer::Observer:
  void OnFolderNamed(const base::Uuid& folder_id) override;

  // TodayTidier::Observer:
  void OnTidyBusyChanged(const base::Uuid& space_id) override;
  void OnTidied(const base::Uuid& space_id,
                int undo_id,
                size_t folders) override;
  void OnTidyFailed(const base::Uuid& space_id,
                    const std::string& message) override;

  // Tells the page about a swipe across the sidebar (CompassSidebarView).
  void SendSwipe(sidebar::mojom::SwipePhase phase, float delta_x);

  // Node |id|'s context menu, or null if it has none. Its commands act on the
  // node, if it's still there, while this handler lives.
  std::unique_ptr<ui::SimpleMenuModel> CreateContextMenu(const std::string& id);
  // The + menu (docs/design/sidebar.md, "The + menu"). Its commands act
  // while this handler lives.
  std::unique_ptr<ui::SimpleMenuModel> CreateNewMenu();
  // Carries out the + menu's |command|.
  void ExecuteNewMenuCommand(int command);
  // Whether folder menus offer "Suggest a Name": "Name Link Folders" is on
  // and Claude set up (docs/design/ai-sidebar.md), and the window isn't
  // incognito.
  bool CanSuggestNames();
  // Carries out |command|, other than a move to a space or a send, on node
  // |id|.
  void ExecuteMenuCommand(const std::string& id, int command);
  // Gives the folder |id| the palette color |color| (kFolderColorNone for
  // none).
  void SetFolderColor(const std::string& id, int color);
  // The menu of several selected entries (docs/design/sidebar.md,
  // "Selecting several entries"), or null when fewer than two of |ids| are
  // still entries of the window's space. Its commands act on those still
  // there, while this handler lives.
  std::unique_ptr<ui::SimpleMenuModel> CreateSelectionMenu(
      const std::vector<std::string>& ids);
  // Carries out the selection menu's |command| (kCloseTab, kPin, kUnpin,
  // kMute, kUnmute or kNewFolder) on |ids|.
  void ExecuteSelectionCommand(const std::vector<std::string>& ids,
                               int command);
  // The selection menu's "Move to Space": |ids|, in order, to |space_id|.
  void MoveNodesToSpace(const std::vector<std::string>& ids,
                        const std::string& space_id);
  // Sends node |id|'s page to |device| (send tab to self,
  // docs/design/send-tab.md).
  void SendNodeToDevice(const std::string& id,
                        const syncer::RemoteDeviceInfo& device);

  // SpaceModel::Observer:
  void OnNodeAdded(const SidebarNode& node) override;
  void OnNodeMoved(const SidebarNode& node,
                   const SidebarNode& old_parent,
                   size_t old_index) override;
  void OnNodeChanged(const SidebarNode& node) override;
  void OnNodeShortTitleChanged(const SidebarNode& node) override;
  void OnNodeWillBeRemoved(const SidebarNode& node) override;
  void OnNodeWillMoveToSpace(const SidebarNode& node) override;
  void OnPinnedCollapsedChanged(const SpaceModel& space) override;

  // SpaceList::Observer:
  void OnSpaceAdded(SpaceModel& space) override;
  void OnSpaceUpdated(const SpaceModel& space) override;
  void OnSpaceWillBeRemoved(SpaceModel& space) override;
  void OnSpaceMoved(const SpaceModel& space) override;
  void OnSpaceRemoved() override;
  void OnFavoritesPerSpaceChanged() override;

  // SpaceDirectory::Observer:
  void OnDirectoryChanged() override;

  // ProfileAttributesStorageObserver, for the profiles a space can be
  // assigned to:
  void OnProfileAdded(const base::FilePath& profile_path) override;
  void OnProfileWasRemoved(const base::FilePath& profile_path,
                           const std::u16string& profile_name) override;
  void OnProfileNameChanged(const base::FilePath& profile_path,
                            const std::u16string& old_profile_name) override;
  void OnProfileIsOmittedChanged(const base::FilePath& profile_path) override;

  // WindowFeatures::Observer:
  void OnSpaceSwitched() override;
  void OnSwappedAway() override;

  // LiveTabRegistry::Observer:
  void OnNodeLiveChanged(const SidebarNode& node, bool live) override;
  void OnNodeAudioChanged(const SidebarNode& node) override;
  void OnNodeHibernatedChanged(const SidebarNode& node) override;
  void OnNodeFaviconChanged(const SidebarNode& node) override;

  // claude::ClaudeActivity::Observer:
  void OnClaudeActingChanged(content::WebContents* contents) override;

  // TabPreviewService::Observer:
  void OnTabCountsChanged() override;

  // whats_new::WhatsNew::Observer:
  void OnWhatsNewChanged() override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

 private:
  // Sharing (docs/design/sync.md, "Rooms: clients"): whether this profile
  // can share, whether |node| is shared, and whether it's a viewer's (whose
  // edits the handler refuses).
  bool CanShare();
  bool IsShared(const SidebarNode* node);
  // The spaces "Move to Space" lists for |entries|, of the window's space: the
  // profile's others, then, each profile's together, other listed profiles'
  // that at least one of |entries| can move to.
  std::vector<SpaceDirectory::Entry> GetSpacesToMoveTo(
      const std::vector<SidebarNode*>& entries);
  // Whether |node|, an entry of the window's space, can move to a space of
  // |profile|, another one (docs/design/spaces.md, "Moving entries to another
  // profile").
  bool CanMoveToProfile(const SidebarNode& node, Profile* profile);
  // Moves |node| to the listed space |space_id|, of any profile.
  void MoveNodeToAnySpace(SidebarNode* node, const std::string& space_id);
  bool IsViewOnly(const SidebarNode* node);
  // The space with |id|, of any profile, unless it's a viewer's.
  SpaceModel* FindEditableSpace(const std::string& id);
  TabStripModel* tab_strip_model();
  SpaceModel& space_model();
  // The profile's, shown in every window.
  SpaceModel& favorites();
  // The favorites if they hold |node|, else the window's space.
  SpaceModel& GetModelOf(const SidebarNode* node);
  TabStripBridge& bridge();
  LiveTabRegistry& registry();
  // The profile's, for Cmd+Z.
  ClosedEntries& closed_entries();

  // Stops following the models and the window, for good: on destruction, or
  // once the window swapped away.
  void StopObserving();

  sidebar::mojom::NodePtr ToMojo(const SidebarNode& node);
  // With |registry|'s live tabs: another profile's, for its spaces.
  sidebar::mojom::NodePtr ToMojo(const SidebarNode& node,
                                 const LiveTabRegistry& registry);
  // The root of |service|'s favorites with those |space| shows.
  sidebar::mojom::NodePtr FavoritesToMojo(SpaceService& service,
                                          const SpaceModel& space);
  // The page has, or gets, the favorites the window's space shows.
  void ResetSentFavorites();
  // Adds or removes favorites in the page as the window's space shows them
  // or not (docs/design/sidebar.md, "Favorites per space").
  void UpdateFavorites();
  void UpdateFavorite(const SidebarNode& favorite);
  // The page counts only the favorites it has: the place of |favorite| there,
  // and the place in |parent| (any node) of the page's |page_index|, more
  // than its children for one past the page's.
  size_t ToPageIndex(const SidebarNode& favorite);
  size_t ToModelIndex(const SidebarNode& parent, size_t page_index);
  // MoveNode(), with |index| counted in the model.
  void MoveNodeTo(SidebarNode* node, SidebarNode* new_parent, size_t index);
  // Node.badge_count for |node|'s live tab in |registry|.
  int32_t BadgeCount(const SidebarNode& node, const LiveTabRegistry& registry);
  void SendSpaces();
  // The devices |url| can be sent to, most recently active first, or none
  // if sync doesn't offer sending it.
  std::vector<syncer::RemoteDeviceInfo> GetSendTargets(
      const GURL& url);
  void SendNowPlaying();
  void SendUpdateReady();
  // The "Compass updated" card (docs/design/whats-new.md).
  void SendCompactFavorites();
  // prefs::kActiveTabLook, kCompactMiniPlayers and kMiniPlayersOnTop.
  void SendActiveTabLook();
  void SendMiniPlayersLook();
  // The page's menu button: Page.SetAppMenuShown() and SetAppMenuState().
  void SendAppMenuShown();
  void SendAppMenuState(bool focused, bool open);
  void SendWhatsNew();
  // Both cards, which follow the same switch on the About page.
  void SendUpdateCards();
  // Whether Today's header offers Tidy, and whether one is on its way
  // (Page.TidyChanged()); sent when it changed, or with |force|.
  void SendTidyState(bool force = false);

  // The node with |id| in the window's space or the favorites, or null if
  // there is none (the page can be behind).
  SidebarNode* FindNode(const std::string& id);
  // The entries of |ids| a selection acts on: tabs and splits of the
  // window's space (a pane counts as its split), once each, in order, and
  // none a viewer can't change.
  std::vector<SidebarNode*> FindSelectedEntries(
      const std::vector<std::string>& ids);
  // The window's profile's space with |id|, or null.
  SpaceModel* FindSpace(const std::string& id);
  // The space with |id| of any profile the switcher lists, or an empty entry.
  SpaceDirectory::Entry FindAnySpace(const std::string& id);
  // Null if the page lists only the profile's spaces.
  SpaceDirectory* directory();

  // The node of the window's active tab, as an ID for the page.
  std::optional<std::string> GetActiveNodeId();
  // Tells the page, if it's another than the last one sent.
  void SendActiveNode();

  // Closes |tab_node|'s live tab through the strip of the window that has it,
  // or removes the node if it has none. Recorded for Cmd+Z, unless
  // |recorded|: the caller recorded the step it belongs to.
  void CloseTabNode(SidebarNode* tab_node, bool recorded = false);

  // Whether Hibernate Tab can discard |node|'s live tab: it's loaded, and not
  // on screen (shown in its window, or a pane of the split it shows).
  bool CanHibernate(const SidebarNode* node);

  // Opens a copy of tab node |node| in the foreground, as a Today entry.
  void DuplicateNode(SidebarNode* node);

  // A click on a row of a plugin's preview in tab node |id|'s hover card
  // (docs/design/live-folders.md, "Tab previews").
  void OnHoverPreviewClicked(const std::string& id,
                             const LivePreviewItem& item,
                             int event_flags);

  // The page's hover card, or null without one (in tests).
  SidebarHoverCard* hover_card();
  // Runs the page's context menus, or null without one (in tests).
  SidebarContextMenu* context_menu();

  const raw_ptr<BrowserWindowInterface> browser_;
  const raw_ptr<WindowFeatures> features_;
  const raw_ptr<content::WebContents> page_contents_;
  // The space whose changes the page gets: the window's, except while it
  // switches. Null once the handler stopped observing.
  raw_ptr<SpaceModel> observed_space_ = nullptr;
  // Whether the page lists every profile's spaces: not in off-the-record
  // windows.
  bool uses_directory_ = false;
  base::ScopedObservation<ProfileAttributesStorage,
                          ProfileAttributesStorageObserver>
      profiles_observation_{this};
  base::RepeatingClosure tree_shown_callback_;
  base::ScopedObservation<LiveFolderService, LiveFolderService::Observer>
      live_folders_observation_{this};
  base::ScopedObservation<TabPreviewService, TabPreviewService::Observer>
      previews_observation_{this};
  base::ScopedObservation<LinkFolderNamer, LinkFolderNamer::Observer>
      namer_observation_{this};
  base::ScopedObservation<TodayTidier, TodayTidier::Observer>
      tidier_observation_{this};
  base::ScopedObservation<rooms::RoomService, rooms::RoomService::Observer>
      rooms_observation_{this};
  // Tidy Today's switch and the key: whether Today's header offers Tidy.
  PrefChangeRegistrar tidy_prefs_;
  // prefs::kCompactFavorites and kFavoritesPerRow, sent to the page.
  PrefChangeRegistrar look_prefs_;
  base::CallbackListSubscription app_menu_subscription_;
  // The favorites the page has: those the window's space shows.
  base::flat_set<base::Uuid> sent_favorites_;
  // The active node the page last heard of (the tree, or
  // Page.ActiveNodeChanged()).
  std::optional<std::string> sent_active_id_;
  // What Page.TidyChanged() last said: available, busy.
  std::optional<std::pair<bool, bool>> tidy_state_;
  // The window's now playing widgets. Only with a page: unit tests have no
  // media session service.
  std::unique_ptr<NowPlayingTracker> now_playing_;
  // The "update ready" card. Only with a page, as the now playing widgets.
  std::unique_ptr<UpdateNotice> update_notice_;
  // The "Compass updated" card's news. Only with a page, as above.
  base::ScopedObservation<whats_new::WhatsNew, whats_new::WhatsNew::Observer>
      whats_new_observation_{this};
  mojo::Receiver<sidebar::mojom::PageHandler> receiver_;
  mojo::Remote<sidebar::mojom::Page> page_;

  base::WeakPtrFactory<SidebarPageHandler> weak_factory_{this};
};

// Cmd+W (Ctrl+W) with two or more entries selected in |browser|'s sidebar
// (docs/design/sidebar.md, "Selecting several entries", issue #53): closes
// them all, as Delete does (CloseNodes()), as one step for Cmd+Z. Returns
// false, closing nothing, without such a selection.
bool CloseSidebarSelection(BrowserWindowInterface* browser);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_WEBUI_SIDEBAR_SIDEBAR_PAGE_HANDLER_H_
