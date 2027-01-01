// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/claude/claude_activity.h"
#include "compass/browser/ui/webui/sidebar/sidebar_page_handler.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_util.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/recently_audible_helper.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/testing_profile.h"
#include "chrome/test/base/testing_profile_manager.h"
#include "compass/browser/claude/claude_prefs.h"
#include "compass/browser/easels/easel_store.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/command_bar/command_bar.h"
#include "compass/browser/window_sync/pin_tab.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/undo_close.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/test/compass_browser_window_test.h"
#include "components/prefs/pref_service.h"
#include "components/send_tab_to_self/fake_send_tab_to_self_model.h"
#include "components/send_tab_to_self/send_tab_to_self_entry.h"
#include "components/sync_device_info/device_info.h"
#include "components/sync_device_info/remote_device_info.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/restore_type.h"
#include "content/public/browser/web_contents.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/test/test_clipboard.h"
#include "ui/base/models/menu_model.h"
#include "ui/base/mojom/window_show_state.mojom.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/menus/simple_menu_model.h"
#include "url/gurl.h"

namespace compass {
namespace {

using ::testing::AllOf;
using ::testing::Contains;
using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::IsSupersetOf;
using ::testing::Not;

using Command = SidebarPageHandler::MenuCommand;

// Records what the browser pushes to the page, one line per call. Nodes are
// named by their URL's host, which the tests keep unique.
class FakePage : public sidebar::mojom::Page {
 public:
  mojo::PendingRemote<sidebar::mojom::Page> BindAndPassRemote() {
    return receiver_.BindNewPipeAndPassRemote();
  }

  // sidebar::mojom::Page:
  void SetSpaces(std::vector<sidebar::mojom::SpacePtr> spaces,
                 const std::string& active_id,
                 std::vector<sidebar::mojom::ProfileOptionPtr> profiles)
      override {
    profiles_ = std::move(profiles);
    spaces_.clear();
    for (size_t i = 0; i < spaces.size(); ++i) {
      if (spaces[i]->id == active_id) {
        archive_after_hours_ = spaces[i]->archive_after_hours;
        synced_ = spaces[i]->synced;
      }
      // Another profile's are starred.
      const std::string name =
          spaces[i]->name + (spaces[i]->own_profile ? "" : "*");
      spaces_ += (i ? "," : "") +
                 (spaces[i]->id == active_id ? "[" + name + "]" : name);
    }
  }
  void SetTree(sidebar::mojom::TreePtr tree) override {
    Learn(*tree->favorites);
    Learn(*tree->pinned);
    Learn(*tree->today);
    tree_ = std::move(tree);
  }
  void NodeAdded(const std::string& parent_id,
                 uint32_t index,
                 sidebar::mojom::NodePtr node) override {
    hosts_[node->id] = std::string(node->url.host());
    events_.push_back("added " + std::string(node->url.host()) + " at " +
                      std::to_string(index));
  }
  void NodeMoved(const std::string& id,
                 const std::string& new_parent_id,
                 uint32_t index) override {
    events_.push_back("moved " + hosts_[id] + " to " + std::to_string(index));
  }
  void NodeChanged(const std::string& id,
                   const std::string& title,
                   const std::string& custom_title,
                   const GURL& url,
                   bool collapsed,
                   bool tab_tree,
                   const GURL& saved_url,
                   bool off_saved_site) override {
    hosts_[id] = std::string(url.host());
    saved_urls_[id] = saved_url;
    off_saved_site_[id] = off_saved_site;
    // Folders have no host: their title, and whether they're collapsed.
    events_.push_back("changed " +
                      (url.is_empty() ? title + (collapsed ? " collapsed" : "") +
                                            (tab_tree ? " tree" : "")
                                      : hosts_[id]));
  }
  void NodeRemoved(const std::string& id) override {
    events_.push_back("removed " + hosts_[id]);
  }
  void NodeLiveChanged(const std::string& id, bool live) override {
    events_.push_back(hosts_[id] + (live ? " live" : " unloaded"));
  }
  void NodeFaviconChanged(const std::string& id) override {}
  void NodeHibernatedChanged(const std::string& id, bool hibernated) override {
    events_.push_back(hosts_[id] + (hibernated ? " hibernated" : " awake"));
  }
  void NodeAudioChanged(const std::string& id,
                        sidebar::mojom::AudioState audio) override {
    switch (audio) {
      case sidebar::mojom::AudioState::kNone:
        events_.push_back(hosts_[id] + " silent");
        break;
      case sidebar::mojom::AudioState::kAudible:
        events_.push_back(hosts_[id] + " audible");
        break;
      case sidebar::mojom::AudioState::kMuted:
        events_.push_back(hosts_[id] + " muted");
        break;
    }
  }
  void NodeClaudeChanged(const std::string& id, bool claude) override {
    events_.push_back(hosts_[id] + (claude ? " claude" : " no claude"));
  }
  // Plugins' badges: not recorded, so the other tests' sequences stay as
  // they were.
  void NodeBadgeChanged(const std::string& id, int32_t count) override {}
  // Short titles: kept, not recorded, so the other tests' sequences stay as
  // they were.
  void NodeShortTitleChanged(const std::string& id,
                             const std::string& short_title) override {
    short_titles_[id] = short_title;
  }
  // Live folders: not recorded, so the other tests' sequences stay as they
  // were.
  void NodeLiveItemChanged(const std::string& id,
                           bool live_item,
                           bool unseen) override {}
  void LiveFolderChanged(const std::string& id,
                         sidebar::mojom::LiveFolderPtr live_folder) override {}
  void NodeLookChanged(const std::string& id,
                       const std::string& color,
                       sidebar::mojom::SpaceIconPtr icon) override {
    events_.push_back(
        "look " + color +
        (icon ? " " + (icon->is_symbol() ? icon->get_symbol()
                                         : icon->get_emoji())
              : ""));
  }
  void LiveFolderStateChanged(
      const std::string& id,
      sidebar::mojom::LiveFolderStatePtr state) override {}
  void ShowLiveFolderEditor(const std::optional<std::string>& parent_id,
                            const std::optional<std::string>& folder_id)
      override {
    events_.push_back("live folder editor");
  }
  void PinnedCollapsedChanged(bool collapsed) override {
    events_.push_back(collapsed ? "pinned folded" : "pinned unfolded");
  }
  void ActiveNodeChanged(const std::optional<std::string>& id) override {
    events_.push_back("active " + (id ? hosts_[*id] : "none"));
  }
  void StartRename(const std::string& id) override {
    events_.push_back("rename " + id);
  }
  void FolderNamed(const std::string& id) override {
    events_.push_back("named " + id);
  }
  // Tidy Today: kept apart from the events, which other tests compare whole.
  void TidyChanged(bool available, bool busy) override {
    tidy_available_ = available;
    tidy_busy_ = busy;
  }
  void ShowToast(const std::string& text,
                 int32_t undo_tidy_id,
                 const std::optional<std::string>& undo_delete_id) override {
    toasts_.push_back(text +
                      (undo_tidy_id || undo_delete_id ? " (Undo)" : ""));
    last_undo_tidy_id_ = undo_tidy_id;
    last_undo_delete_id_ = undo_delete_id.value_or("");
  }
  // No tracker without a page: see now_playing_browsertest.cc.
  void SetNowPlaying(
      std::vector<sidebar::mojom::NowPlayingPtr> items) override {}
  // Nor an update notice: see update_notice_browsertest.cc.
  void SetUpdateReady(bool ready) override {}
  void SetWhatsNew(const std::optional<std::string>& lead) override {}
  // Nor an app menu: see compass_sidebar_browsertest.cc.
  void SetAppMenuShown(bool shown) override {}
  void SetAppMenuState(bool focused, bool open) override {}
  void SetCompactFavorites(bool compact) override {
    events_.push_back(std::string("compact favorites ") +
                      (compact ? "on" : "off"));
  }
  void SetFavoritesPerRow(int32_t per_row) override {
    events_.push_back("favorites per row " + base::NumberToString(per_row));
  }
  void SetActiveTabLook(sidebar::mojom::ActiveTabLook look) override {
    events_.push_back("active tab look " +
                      base::NumberToString(static_cast<int>(look)));
  }
  void SetFolderStyle(sidebar::mojom::FolderStyle style) override {
    events_.push_back("folder style " +
                      base::NumberToString(static_cast<int>(style)));
  }
  void SetMiniPlayersLook(bool compact, bool on_top) override {
    events_.push_back(std::string("mini players ") +
                      (compact ? "compact " : "regular ") +
                      (on_top ? "top" : "bottom"));
  }
  void Swipe(sidebar::mojom::SwipePhase phase, float delta_x) override {}

  sidebar::mojom::TreePtr TakeTree() { return std::move(tree_); }
  std::vector<std::string> TakeEvents() { return std::move(events_); }
  // Space names, comma separated, the window's in brackets, other profiles'
  // starred.
  const std::string& spaces() const { return spaces_; }
  uint32_t archive_after_hours() const { return archive_after_hours_; }
  bool synced() const { return synced_; }
  bool tidy_available() const { return tidy_available_; }
  std::string short_title(const std::string& id) { return short_titles_[id]; }
  GURL saved_url(const std::string& id) { return saved_urls_[id]; }
  bool off_saved_site(const std::string& id) { return off_saved_site_[id]; }
  bool tidy_busy() const { return tidy_busy_; }
  std::vector<std::string> TakeToasts() { return std::move(toasts_); }
  int32_t last_undo_tidy_id() const { return last_undo_tidy_id_; }
  const std::string& last_undo_delete_id() const {
    return last_undo_delete_id_;
  }
  const std::vector<sidebar::mojom::ProfileOptionPtr>& profiles() const {
    return profiles_;
  }

 private:
  void Learn(const sidebar::mojom::Node& node) {
    hosts_[node.id] = std::string(node.url.host());
    for (const auto& child : node.children) {
      Learn(*child);
    }
  }

  mojo::Receiver<sidebar::mojom::Page> receiver_{this};
  sidebar::mojom::TreePtr tree_;
  std::map<std::string, std::string> hosts_;
  // Short titles by node id (NodeShortTitleChanged()).
  std::map<std::string, std::string> short_titles_;
  std::map<std::string, GURL> saved_urls_;
  std::map<std::string, bool> off_saved_site_;
  std::vector<std::string> events_;
  std::string spaces_;
  uint32_t archive_after_hours_ = 0;
  bool synced_ = true;
  bool tidy_available_ = false;
  bool tidy_busy_ = false;
  std::vector<std::string> toasts_;
  int32_t last_undo_tidy_id_ = 0;
  std::string last_undo_delete_id_;
  std::vector<sidebar::mojom::ProfileOptionPtr> profiles_;
};

std::vector<std::string> Hosts(const sidebar::mojom::Node& parent) {
  std::vector<std::string> hosts;
  for (const auto& child : parent.children) {
    hosts.push_back(std::string(child->url.host()));
  }
  return hosts;
}

class SidebarPageHandlerTest : public CompassBrowserWindowTest {
 protected:
  // Mock time lets tests step past Browser's coalesced UI updates.
  SidebarPageHandlerTest()
      : CompassBrowserWindowTest(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  void SetUp() override {
    CompassBrowserWindowTest::SetUp();
    // Test windows can't be created the production way.
    WindowFeatures::From(browser())->service().SetParkingWindowFactoryForTesting(
        base::BindLambdaForTesting([this](Profile* profile) {
          parking_ = CreateBrowser(profile, BrowserWindowInterface::TYPE_POPUP,
                                   /*hosted_app=*/false);
          return parking_.get();
        }));
    // AddTab() inserts at the front and activates.
    AddTab(browser(), GURL("https://b.test/"));
    AddTab(browser(), GURL("https://a.test/"));
    Settle();
    handler_ = std::make_unique<SidebarPageHandler>(
        handler_remote_.BindNewPipeAndPassReceiver(), page_.BindAndPassRemote(),
        browser());
    // Like the page, start with the tree, so later events can name nodes.
    GetTree();
    // The settings it sends at the start (compact favorites, favorites per
    // row) aren't what the tests look at: they check their own changes.
    page_.TakeEvents();
  }

  void TearDown() override {
    handler_.reset();
    if (parking_) {
      parking_->GetTabStripModel()->CloseAllTabs();
      parking_.reset();
    }
    CompassBrowserWindowTest::TearDown();
  }

  sidebar::mojom::TreePtr GetTree() {
    handler_remote_->RequestTree();
    Settle();
    return page_.TakeTree();
  }

  // The ID of Today's entry at |index|.
  std::string TodayId(size_t index) {
    return space_model()
        .today_root()
        ->children()[index]
        ->id()
        .AsLowercaseString();
  }

  SpaceModel& favorites() {
    return WindowFeatures::From(browser())->service().space_list().favorites();
  }
  std::string FavoritesId() {
    return favorites().pinned_root()->id().AsLowercaseString();
  }

  std::string PinnedId() {
    return space_model().pinned_root()->id().AsLowercaseString();
  }
  std::string TodayRootId() {
    return space_model().today_root()->id().AsLowercaseString();
  }

  // The commands of node |id|'s context menu, separators left out.
  std::vector<int> MenuCommands(const std::string& id) {
    std::vector<int> commands;
    std::unique_ptr<ui::SimpleMenuModel> menu = handler_->CreateContextMenu(id);
    for (size_t i = 0; menu && i < menu->GetItemCount(); ++i) {
      if (menu->GetTypeAt(i) != ui::MenuModel::TYPE_SEPARATOR) {
        commands.push_back(menu->GetCommandIdAt(i));
      }
    }
    return commands;
  }

  // Chooses |command| in node |id|'s context menu.
  void Choose(const std::string& id, int command) {
    std::unique_ptr<ui::SimpleMenuModel> menu = handler_->CreateContextMenu(id);
    ASSERT_TRUE(menu);
    std::optional<size_t> index = menu->GetIndexOfCommandId(command);
    ASSERT_TRUE(index) << "No command " << command;
    menu->ActivatedAt(*index);
    Settle();
  }

  // The commands of the selection menu of |ids|, separators left out.
  std::vector<int> SelectionCommands(const std::vector<std::string>& ids) {
    std::vector<int> commands;
    std::unique_ptr<ui::SimpleMenuModel> menu =
        handler_->CreateSelectionMenu(ids);
    for (size_t i = 0; menu && i < menu->GetItemCount(); ++i) {
      if (menu->GetTypeAt(i) != ui::MenuModel::TYPE_SEPARATOR) {
        commands.push_back(menu->GetCommandIdAt(i));
      }
    }
    return commands;
  }

  // Chooses |command| in the selection menu of |ids|.
  void ChooseForSelection(const std::vector<std::string>& ids, int command) {
    std::unique_ptr<ui::SimpleMenuModel> menu =
        handler_->CreateSelectionMenu(ids);
    ASSERT_TRUE(menu);
    std::optional<size_t> index = menu->GetIndexOfCommandId(command);
    ASSERT_TRUE(index) << "No command " << command;
    menu->ActivatedAt(*index);
    Settle();
  }

  // Today's entries' IDs, top to bottom.
  std::vector<std::string> TodayIds() {
    std::vector<std::string> ids;
    for (const auto& entry : space_model().today_root()->children()) {
      ids.push_back(entry->id().AsLowercaseString());
    }
    return ids;
  }
  std::vector<std::string> PinnedIds() {
    std::vector<std::string> ids;
    for (const auto& entry : space_model().pinned_root()->children()) {
      ids.push_back(entry->id().AsLowercaseString());
    }
    return ids;
  }

  // Delivers Mojo messages and runs Browser's coalesced UI updates.
  void Settle() { task_environment()->FastForwardBy(base::Seconds(1)); }

  TabStripModel* tab_strip_model() { return browser()->GetTabStripModel(); }
  SpaceModel& space_model() {
    return WindowFeatures::From(browser())->space_model();
  }

  FakePage page_;
  mojo::Remote<sidebar::mojom::PageHandler> handler_remote_;
  std::unique_ptr<SidebarPageHandler> handler_;
  std::unique_ptr<BrowserWindowInterface> parking_;
};

TEST_F(SidebarPageHandlerTest, SendsTheTreeOnRequest) {
  sidebar::mojom::TreePtr tree = GetTree();
  ASSERT_TRUE(tree);

  EXPECT_EQ(tree->pinned->type, sidebar::mojom::NodeType::kRoot);
  EXPECT_THAT(tree->pinned->children, IsEmpty());
  EXPECT_THAT(Hosts(*tree->today), ElementsAre("a.test", "b.test"));
  EXPECT_EQ(tree->active_id, tree->today->children[0]->id);
}

TEST_F(SidebarPageHandlerTest, ActivatesNode) {
  handler_remote_->ActivateNode(TodayId(1));
  Settle();

  EXPECT_EQ(tab_strip_model()->active_index(), 1);
  EXPECT_THAT(page_.TakeEvents(), ElementsAre("active b.test"));
}

// A window's empty tab that goes to a page gets its entry then, while it's
// already the active tab.
TEST_F(SidebarPageHandlerTest, AnEmptyTabsNewEntryIsActive) {
  handler_remote_->CloseNode(TodayId(1));
  handler_remote_->CloseNode(TodayId(0));
  Settle();
  ASSERT_EQ(tab_strip_model()->count(), 1);
  ASSERT_THAT(space_model().today_root()->children(), IsEmpty());
  page_.TakeEvents();

  NavigateAndCommitActiveTab(GURL("https://z.test/"));
  Settle();

  ASSERT_EQ(space_model().today_root()->children().size(), 1u);
  // Its URL, which names it here, comes a moment later.
  EXPECT_THAT(page_.TakeEvents(), Contains("active "));
  EXPECT_EQ(GetTree()->active_id, TodayId(0));
}

// Session restore can bring the tabs before the sidebar's file is read: the
// active one gets an entry, shown, then the saved one instead.
TEST_F(SidebarPageHandlerTest, ARestoredTabsSavedEntryIsActive) {
  TestingProfile* other = profile_manager()->CreateTestingProfile("other");
  ASSERT_TRUE(base::WriteFile(
      other->GetPath().AppendASCII("Compass Sidebar.json"), R"({
        "version": 1,
        "today": [{"type": "tab", "title": "A", "url": "https://r.test/"}]
      })"));
  std::unique_ptr<BrowserWindowInterface> window = CreateBrowser(
      other, BrowserWindowInterface::TYPE_NORMAL, /*hosted_app=*/false);
  std::unique_ptr<content::WebContents> contents = content::WebContents::Create(
      content::WebContents::CreateParams(other));
  std::vector<std::unique_ptr<content::NavigationEntry>> entries;
  entries.push_back(content::NavigationController::CreateNavigationEntry(
      GURL("https://r.test/"), content::Referrer(), std::nullopt, std::nullopt,
      ui::PAGE_TRANSITION_LINK, /*is_renderer_initiated=*/false, std::string(),
      other, nullptr));
  contents->GetController().Restore(0, content::RestoreType::kRestored,
                                    &entries);
  window->GetTabStripModel()->AppendWebContents(std::move(contents),
                                                /*foreground=*/true);
  FakePage page;
  mojo::Remote<sidebar::mojom::PageHandler> remote;
  auto handler = std::make_unique<SidebarPageHandler>(
      remote.BindNewPipeAndPassReceiver(), page.BindAndPassRemote(),
      window.get());
  handler->RequestTree();
  const std::string temporary = WindowFeatures::From(window.get())
                                    ->space_model()
                                    .today_root()
                                    ->children()[0]
                                    ->id()
                                    .AsLowercaseString();
  Settle();

  SpaceModel& model = WindowFeatures::From(window.get())->space_model();
  ASSERT_EQ(model.today_root()->children().size(), 1u);
  ASSERT_NE(model.today_root()->children()[0]->id().AsLowercaseString(),
            temporary);
  EXPECT_THAT(page.TakeEvents(), Contains("active r.test"));

  handler.reset();
  window->GetTabStripModel()->CloseAllTabs();
  window.reset();
}

TEST_F(SidebarPageHandlerTest, ClosesNode) {
  handler_remote_->CloseNode(TodayId(0));
  Settle();

  EXPECT_EQ(tab_strip_model()->count(), 1);
  // The tab goes first, then its node.
  EXPECT_THAT(
      page_.TakeEvents(),
      ElementsAre("a.test unloaded", "removed a.test", "active b.test"));
}

TEST_F(SidebarPageHandlerTest, ClosesEveryPaneOfASplit) {
  space_model().Split(space_model().today_root()->children()[0].get(),
                      space_model().today_root()->children()[1].get());
  Settle();
  page_.TakeEvents();

  handler_remote_->CloseNode(TodayId(0));
  Settle();

  // Only the empty tab, which takes the place of a window's last tab
  // (command-bar.md, "No new tab page"), is left; it has no entry.
  EXPECT_EQ(tab_strip_model()->count(), 1);
  EXPECT_THAT(space_model().today_root()->children(), IsEmpty());
}

TEST_F(SidebarPageHandlerTest, ClearTodayClosesEveryTodayTab) {
  SpaceModel& space = space_model();
  SidebarNode* today = space.today_root();
  // b.test in a folder, an unloaded entry in a nested one, an empty folder,
  // and a pinned tab, which stays.
  SidebarNode* trip = space.AddFolder(today, 0, u"Trip");
  space.Move(today->children()[2].get(), trip, 0);
  SidebarNode* inner = space.AddFolder(trip, 1, u"Inner");
  space.AddTab(inner, 0, GURL("https://unloaded.test/"), u"Unloaded");
  space.AddFolder(today, 0, u"Empty");
  space.AddTab(space.pinned_root(), 0, GURL("https://pinned.test/"),
               u"Pinned");
  Settle();
  ASSERT_EQ(tab_strip_model()->count(), 2);

  handler_remote_->ClearToday();
  Settle();

  EXPECT_THAT(today->children(), IsEmpty());
  // Both live tabs closed; the window keeps itself an empty tab.
  EXPECT_LE(tab_strip_model()->count(), 1);
  for (int i = 0; i < tab_strip_model()->count(); ++i) {
    EXPECT_NE(tab_strip_model()->GetWebContentsAt(i)->GetVisibleURL().host(),
              "a.test");
    EXPECT_NE(tab_strip_model()->GetWebContentsAt(i)->GetVisibleURL().host(),
              "b.test");
  }
  ASSERT_EQ(space.pinned_root()->children().size(), 1u);
  EXPECT_EQ(space.pinned_root()->children()[0]->url(),
            GURL("https://pinned.test/"));
}

TEST_F(SidebarPageHandlerTest, IgnoresUnknownNodeIds) {
  handler_remote_->ActivateNode("not-a-uuid");
  handler_remote_->CloseNode("00000000-0000-4000-8000-000000000000");
  Settle();

  EXPECT_EQ(tab_strip_model()->count(), 2);
  EXPECT_EQ(tab_strip_model()->active_index(), 0);
}

TEST_F(SidebarPageHandlerTest, SendsDiffsForNewTabs) {
  AddTab(browser(), GURL("https://c.test/"));
  Settle();

  // The node is added before its navigation commits, so with an empty URL,
  // and before its tab is registered. The commit then changes its URL, and
  // then its title.
  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("added  at 0", " live", "active ", "changed c.test",
                          "changed c.test"));
}

TEST_F(SidebarPageHandlerTest, SendsDiffsForModelMoves) {
  space_model().Move(space_model().today_root()->children()[1].get(),
                     space_model().today_root(), 0);
  Settle();

  EXPECT_THAT(page_.TakeEvents(), ElementsAre("moved b.test to 0"));
  // The bridge follows the model.
  EXPECT_EQ(tab_strip_model()->GetWebContentsAt(0)->GetLastCommittedURL(),
            GURL("https://b.test/"));
}

TEST_F(SidebarPageHandlerTest, MoveNodeToPinnedPinsTheTab) {
  handler_remote_->MoveNode(TodayId(1), PinnedId(), 0);
  Settle();

  ASSERT_EQ(space_model().pinned_root()->children().size(), 1u);
  EXPECT_EQ(space_model().pinned_root()->children()[0]->url(),
            GURL("https://b.test/"));
  EXPECT_EQ(tab_strip_model()->GetWebContentsAt(0)->GetLastCommittedURL(),
            GURL("https://b.test/"));
}

TEST_F(SidebarPageHandlerTest, MoveNodeCountsSlotsWithTheNodeInPlace) {
  // Slot 2 is after b, the last entry.
  handler_remote_->MoveNode(TodayId(0), TodayRootId(), 2);
  Settle();

  EXPECT_THAT(page_.TakeEvents(), ElementsAre("moved a.test to 1"));
}

TEST_F(SidebarPageHandlerTest, IgnoresInvalidMovesAndFolders) {
  // Not in a tab, nor past the end.
  handler_remote_->AddFolder(TodayId(0), 0, "Not here");
  handler_remote_->AddFolder(TodayRootId(), 9, "Nor here");
  handler_remote_->MoveNode(TodayId(0), TodayRootId(), 7);
  handler_remote_->MoveNode(TodayId(0), TodayId(1), 0);
  Settle();

  EXPECT_THAT(page_.TakeEvents(), IsEmpty());
}

TEST_F(SidebarPageHandlerTest, AddsAndRenamesFolders) {
  handler_remote_->AddFolder(PinnedId(), 0, "Work");
  Settle();
  ASSERT_EQ(space_model().pinned_root()->children().size(), 1u);
  SidebarNode* folder = space_model().pinned_root()->children()[0].get();
  EXPECT_EQ(folder->type(), SidebarNode::Type::kFolder);

  handler_remote_->RenameFolder(folder->id().AsLowercaseString(), "Play");
  Settle();

  EXPECT_EQ(folder->title(), u"Play");
}

TEST_F(SidebarPageHandlerTest, CollapsesFolders) {
  SidebarNode* folder =
      space_model().AddFolder(space_model().pinned_root(), 0, u"Work");
  const std::string id = folder->id().AsLowercaseString();
  Settle();
  page_.TakeEvents();

  handler_remote_->SetFolderCollapsed(id, true);
  Settle();
  EXPECT_TRUE(folder->collapsed());
  // A folder's change brings its color too (none here).
  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("changed Work collapsed", "look "));

  // The tree carries it, for a page that loads later.
  handler_remote_->RequestTree();
  Settle();
  sidebar::mojom::TreePtr tree = page_.TakeTree();
  ASSERT_TRUE(tree);
  ASSERT_EQ(tree->pinned->children.size(), 1u);
  EXPECT_TRUE(tree->pinned->children[0]->collapsed);

  // Again is a no-op; only folders collapse.
  handler_remote_->SetFolderCollapsed(id, true);
  handler_remote_->SetFolderCollapsed(TodayId(0), true);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), IsEmpty());

  handler_remote_->SetFolderCollapsed(id, false);
  Settle();
  EXPECT_FALSE(folder->collapsed());
  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("changed Work", "look "));
}

TEST_F(SidebarPageHandlerTest, ActivatingAnUnloadedPinnedNodeOpensIt) {
  handler_remote_->MoveNode(TodayId(0), PinnedId(), 0);
  Settle();
  const std::string pinned_id =
      space_model().pinned_root()->children()[0]->id().AsLowercaseString();
  handler_remote_->CloseNode(pinned_id);
  Settle();
  ASSERT_EQ(tab_strip_model()->count(), 1);
  page_.TakeEvents();

  handler_remote_->ActivateNode(pinned_id);
  Settle();

  EXPECT_EQ(tab_strip_model()->count(), 2);
  EXPECT_EQ(tab_strip_model()->active_index(), 0);
  EXPECT_THAT(page_.TakeEvents(), ElementsAre("a.test live", "active a.test"));
}

TEST_F(SidebarPageHandlerTest, DeleteNodeRemovesPinnedEntriesOnly) {
  handler_remote_->DeleteNode(TodayId(0));
  handler_remote_->MoveNode(TodayId(1), PinnedId(), 0);
  Settle();
  page_.TakeEvents();

  handler_remote_->DeleteNode(
      space_model().pinned_root()->children()[0]->id().AsLowercaseString());
  Settle();

  EXPECT_THAT(space_model().pinned_root()->children(), IsEmpty());
  EXPECT_EQ(tab_strip_model()->count(), 1);
}

// Undo closing (docs/design/sidebar.md, "Undo closing").

// |parent|'s children as "host" for tabs and "Name{...}" for folders.
std::vector<std::string> Describe(const SidebarNode* parent) {
  std::vector<std::string> out;
  for (const auto& child : parent->children()) {
    if (child->type() == SidebarNode::Type::kFolder) {
      std::string inner;
      for (const std::string& part : Describe(child.get())) {
        inner += (inner.empty() ? "" : ",") + part;
      }
      out.push_back(base::UTF16ToUTF8(child->title()) + "{" + inner + "}");
    } else {
      out.push_back(std::string(child->url().host()));
    }
  }
  return out;
}

TEST_F(SidebarPageHandlerTest, UndoBringsBackAnUnloadedEntry) {
  space_model().AddTab(space_model().today_root(), 1,
                       GURL("https://unloaded.test/"), u"Unloaded");
  Settle();
  const std::string id = TodayId(1);
  ASSERT_EQ(tab_strip_model()->count(), 2);

  handler_remote_->CloseNode(id);
  Settle();
  ASSERT_THAT(Describe(space_model().today_root()),
              ElementsAre("a.test", "b.test"));

  ASSERT_TRUE(UndoClose(browser()));
  Settle();

  EXPECT_THAT(Describe(space_model().today_root()),
              ElementsAre("a.test", "unloaded.test", "b.test"));
  EXPECT_EQ(TodayId(1), id);
  // It wasn't open, so it stays unloaded.
  EXPECT_EQ(tab_strip_model()->count(), 2);
  EXPECT_FALSE(WindowFeatures::From(browser())->registry().GetTab(
      space_model().today_root()->children()[1].get()));
}

TEST_F(SidebarPageHandlerTest, UndoBringsBackTodayAfterClear) {
  SpaceModel& space = space_model();
  SidebarNode* today = space.today_root();
  SidebarNode* trip = space.AddFolder(today, 0, u"Trip");
  space.Move(today->children()[2].get(), trip, 0);
  SidebarNode* inner = space.AddFolder(trip, 1, u"Inner");
  space.AddTab(inner, 0, GURL("https://unloaded.test/"), u"Unloaded");
  Settle();
  ASSERT_THAT(Describe(today),
              ElementsAre("Trip{b.test,Inner{unloaded.test}}", "a.test"));
  ASSERT_EQ(tab_strip_model()->GetActiveWebContents()->GetVisibleURL(),
            GURL("https://a.test/"));

  handler_remote_->ClearToday();
  Settle();
  ASSERT_THAT(today->children(), IsEmpty());

  // One step brings it all back; only the tab the window showed opens.
  ASSERT_TRUE(UndoClose(browser()));
  CommitPendingLoad(
      &tab_strip_model()->GetActiveWebContents()->GetController());
  Settle();

  EXPECT_THAT(Describe(today),
              ElementsAre("Trip{b.test,Inner{unloaded.test}}", "a.test"));
  EXPECT_EQ(tab_strip_model()->GetActiveWebContents()->GetLastCommittedURL(),
            GURL("https://a.test/"));
  LiveTabRegistry& registry = WindowFeatures::From(browser())->registry();
  EXPECT_TRUE(registry.GetTab(today->children()[1].get()));
  EXPECT_FALSE(registry.GetTab(today->children()[0]->children()[0].get()));
  EXPECT_FALSE(CanUndoClose(browser()));
}

// A deleted folder's message has an Undo of its own, whatever closed since
// (#107).
TEST_F(SidebarPageHandlerTest, DeletedFolderToastUndoes) {
  SpaceModel& space = space_model();
  SidebarNode* folder = space.AddFolder(space.pinned_root(), 0, u"Work");
  space.AddTab(folder, 0, GURL("https://docs.test/"), u"Docs");
  space.AddTab(space.pinned_root(), 1, GURL("https://after.test/"), u"After");
  const std::string id = folder->id().AsLowercaseString();
  const std::string after =
      space.pinned_root()->children()[1]->id().AsLowercaseString();
  Settle();

  handler_remote_->DeleteNode(id);
  Settle();
  EXPECT_THAT(page_.TakeToasts(), ElementsAre("Folder deleted (Undo)"));
  EXPECT_EQ(page_.last_undo_delete_id(), id);
  // Other entries go without a message.
  handler_remote_->DeleteNode(after);
  Settle();
  EXPECT_THAT(page_.TakeToasts(), IsEmpty());
  ASSERT_THAT(space.pinned_root()->children(), IsEmpty());

  handler_remote_->UndoDelete(id);
  Settle();
  EXPECT_THAT(Describe(space.pinned_root()), ElementsAre("Work{docs.test}"));
  // Once; the other close is still there to undo.
  handler_remote_->UndoDelete(id);
  handler_remote_->UndoDelete("not an id");
  Settle();
  EXPECT_THAT(Describe(space.pinned_root()), ElementsAre("Work{docs.test}"));
  ASSERT_TRUE(UndoClose(browser()));
  Settle();
  // First, where it was when it was deleted.
  EXPECT_THAT(Describe(space.pinned_root()),
              ElementsAre("after.test", "Work{docs.test}"));
}

TEST_F(SidebarPageHandlerTest, UndoBringsBackADeletedPinnedFolder) {
  SpaceModel& space = space_model();
  SidebarNode* folder = space.AddFolder(space.pinned_root(), 0, u"Work");
  space.AddTab(folder, 0, GURL("https://docs.test/"), u"Docs");
  space.AddTab(folder, 1, GURL("https://mail.test/"), u"Mail");
  const std::string id = folder->id().AsLowercaseString();
  Settle();

  handler_remote_->DeleteNode(id);
  Settle();
  ASSERT_THAT(space.pinned_root()->children(), IsEmpty());

  ASSERT_TRUE(UndoClose(browser()));
  Settle();
  EXPECT_THAT(Describe(space.pinned_root()),
              ElementsAre("Work{docs.test,mail.test}"));

  // And redo removes it again.
  ASSERT_TRUE(RedoClose(browser()));
  Settle();
  EXPECT_THAT(space.pinned_root()->children(), IsEmpty());
}

TEST_F(SidebarPageHandlerTest, ReopenClosedTabCommandUndoes) {
  space_model().AddTab(space_model().today_root(), 2,
                       GURL("https://unloaded.test/"), u"Unloaded");
  Settle();
  handler_remote_->CloseNode(TodayId(2));
  Settle();

  // Upstream's TabRestoreService never knew the unloaded entry; the
  // command controller asks Compass too.
  EXPECT_TRUE(IsBrowserCommandEnabled(browser(), IDC_RESTORE_TAB));
  EXPECT_TRUE(HandleBrowserCommand(browser(), IDC_RESTORE_TAB));
  Settle();
  EXPECT_EQ(space_model().today_root()->children().size(), 3u);
  EXPECT_FALSE(IsBrowserCommandEnabled(browser(), IDC_RESTORE_TAB));
}

// A folder that becomes a tab tree, or stops being one, tells the page, as
// Cmd+Z restoring a closed tree does (it comes back a folder first).
TEST_F(SidebarPageHandlerTest, TabTreeChangesReachThePage) {
  SidebarNode* head = space_model().today_root()->children()[0].get();
  SidebarNode* tree = space_model().AddTabTree(head, u"Tree");
  Settle();
  page_.TakeEvents();

  space_model().SetTabTree(tree, false);
  space_model().SetTabTree(tree, true);
  Settle();

  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("changed Tree", "look ", "changed Tree tree",
                          "look "));
}

TEST_F(SidebarPageHandlerTest, FoldersInToday) {
  handler_remote_->AddFolder(TodayRootId(), 0, "Trip");
  Settle();
  ASSERT_EQ(space_model().today_root()->children().size(), 3u);
  SidebarNode* folder = space_model().today_root()->children()[0].get();
  ASSERT_EQ(folder->type(), SidebarNode::Type::kFolder);
  const std::string id = folder->id().AsLowercaseString();

  // Tabs go in, live, and keep the strip in the tree's order.
  handler_remote_->MoveNode(TodayId(2), id, 0);
  Settle();
  ASSERT_EQ(folder->children().size(), 1u);
  EXPECT_EQ(folder->children()[0]->url(), GURL("https://b.test/"));
  EXPECT_EQ(tab_strip_model()->count(), 2);
  EXPECT_EQ(tab_strip_model()->GetWebContentsAt(0)->GetVisibleURL(),
            GURL("https://b.test/"));

  // It can be pinned and unpinned.
  EXPECT_THAT(MenuCommands(id), Contains(Command::kPin));
  Choose(id, Command::kPin);
  EXPECT_EQ(space_model().pinned_root()->children()[0].get(), folder);
  Choose(id, Command::kUnpin);
  EXPECT_EQ(space_model().today_root()->children()[0].get(), folder);

  // Deleting it closes its tabs.
  handler_remote_->DeleteNode(id);
  Settle();
  EXPECT_EQ(space_model().today_root()->children().size(), 1u);
  EXPECT_EQ(tab_strip_model()->count(), 1);
}

// Claude's folder names (docs/design/ai-sidebar.md): "Undo Name" while the
// name is Claude's, "Suggest a Name" for other folders once "Name Link
// Folders" is on and a key saved; renaming by hand makes the name the
// user's.
TEST_F(SidebarPageHandlerTest, ClaudeFolderNameMenus) {
  using NameSource = SidebarNode::NameSource;
  SidebarNode* folder =
      space_model().AddFolder(space_model().today_root(), 0, u"Rust Book");
  space_model().Move(space_model().today_root()->children()[1].get(), folder,
                     0);
  const std::string id = folder->id().AsLowercaseString();

  // Off: neither.
  EXPECT_THAT(MenuCommands(id), Not(Contains(Command::kSuggestName)));
  EXPECT_THAT(MenuCommands(id), Not(Contains(Command::kUndoName)));
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(claude::prefs::kNameLinkFolders, true);
  // Not set up yet: still none.
  EXPECT_THAT(MenuCommands(id), Not(Contains(Command::kSuggestName)));
  prefs->SetString(claude::prefs::kApiKey, "encrypted");
  EXPECT_THAT(MenuCommands(id), Contains(Command::kSuggestName));

  // Claude named it: Undo Name instead, back to the name before, the user's.
  space_model().MarkLinkFolder(folder);
  space_model().SetFolderName(folder, u"Rust Async", NameSource::kClaude);
  EXPECT_THAT(MenuCommands(id), Contains(Command::kUndoName));
  EXPECT_THAT(MenuCommands(id), Not(Contains(Command::kSuggestName)));
  Choose(id, Command::kUndoName);
  EXPECT_EQ(folder->title(), u"Rust Book");
  EXPECT_EQ(folder->name_source(), NameSource::kUser);
  EXPECT_THAT(MenuCommands(id), Not(Contains(Command::kUndoName)));

  // A rename by hand is the user's; leaving the name as it was isn't one.
  space_model().SetFolderName(folder, u"Rust Async", NameSource::kClaude);
  handler_remote_->RenameFolder(id, "Rust Async");
  Settle();
  EXPECT_EQ(folder->name_source(), NameSource::kClaude);
  handler_remote_->RenameFolder(id, "Async");
  Settle();
  EXPECT_EQ(folder->title(), u"Async");
  EXPECT_EQ(folder->name_source(), NameSource::kUser);
  prefs->ClearPref(claude::prefs::kApiKey);
}

base::DictValue JsonDict(std::string_view json) {
  return base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC)
      .value_or(base::DictValue());
}

// Today's entries as hosts, folders as "Name[hosts]".
std::string TodayOutline(const SpaceModel& space) {
  std::string text;
  for (const auto& entry : space.today_root()->children()) {
    if (!text.empty()) {
      text += " ";
    }
    if (entry->type() == SidebarNode::Type::kFolder) {
      std::string inner;
      for (const auto& child : entry->children()) {
        inner += (inner.empty() ? "" : ",") + std::string(child->url().host());
      }
      text += base::UTF16ToUTF8(entry->title()) + "[" + inner + "]";
    } else {
      text += std::string(entry->url().host());
    }
  }
  return text;
}

// Tidy Today (docs/design/ai-sidebar.md): Today's header offers Tidy only
// with its own switch on and a key saved; Tidy needs 5 loose entries; its
// result is a toast whose Undo puts Today back.
TEST_F(SidebarPageHandlerTest, TidyToday) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  TodayTidier* tidier = TodayTidier::Get(browser()->GetProfile());
  ASSERT_TRUE(tidier);
  // Off by default.
  EXPECT_FALSE(page_.tidy_available());
  prefs->SetBoolean(claude::prefs::kTidyToday, true);
  Settle();
  // Not set up yet.
  EXPECT_FALSE(page_.tidy_available());
  prefs->SetString(claude::prefs::kApiKey, "encrypted");
  Settle();
  EXPECT_TRUE(page_.tidy_available());
  EXPECT_FALSE(page_.tidy_busy());
  // Another feature's switch isn't this one's.
  prefs->SetBoolean(claude::prefs::kTidyToday, false);
  prefs->SetBoolean(claude::prefs::kNameLinkFolders, true);
  Settle();
  EXPECT_FALSE(page_.tidy_available());
  prefs->SetBoolean(claude::prefs::kTidyToday, true);
  Settle();
  EXPECT_TRUE(page_.tidy_available());

  // Two loose entries: too few, Tidy does nothing.
  EXPECT_FALSE(tidier->CanTidy(space_model()));
  handler_remote_->TidyToday();
  Settle();
  EXPECT_FALSE(page_.tidy_busy());
  EXPECT_THAT(page_.TakeToasts(), IsEmpty());

  // A folder doesn't count; tabs do.
  SidebarNode* today = space_model().today_root();
  SidebarNode* folder = space_model().AddFolder(today, 2, u"Old");
  space_model().AddTab(folder, 0, GURL("https://inner.test/"), u"Inner");
  for (const char* host : {"c", "d"}) {
    space_model().AddTab(today, today->children().size(),
                         GURL(std::string("https://") + host + ".test/"),
                         u"Tab");
  }
  EXPECT_EQ(TodayTidier::LooseEntries(space_model()).size(), 4u);
  EXPECT_FALSE(tidier->CanTidy(space_model()));
  space_model().AddTab(today, today->children().size(),
                       GURL("https://e.test/"), u"Tab");
  EXPECT_TRUE(tidier->CanTidy(space_model()));
  const std::string before = TodayOutline(space_model());
  EXPECT_EQ(before, "a.test b.test Old[inner.test] c.test d.test e.test");

  // Claude's reply (ids 1 to 5: the loose entries in order).
  std::vector<base::Uuid> ids;
  for (const SidebarNode* entry : TodayTidier::LooseEntries(space_model())) {
    ids.push_back(entry->id());
  }
  tidier->Apply(space_model(), ids, JsonDict(R"({"folders": [
      {"name": "Letters", "entries": ["2", "4"]},
      {"name": "Vowels", "entries": ["1", "5", "9"]}]})"));
  Settle();
  EXPECT_EQ(TodayOutline(space_model()),
            "Vowels[a.test,e.test] Letters[b.test,d.test] Old[inner.test] "
            "c.test");
  EXPECT_THAT(page_.TakeToasts(), ElementsAre("Tidied into 2 folders (Undo)"));
  // Undo Name is there for the folders Tidy named.
  EXPECT_THAT(MenuCommands(TodayId(0)), Contains(Command::kUndoName));

  handler_remote_->UndoTidy(page_.last_undo_tidy_id());
  Settle();
  EXPECT_EQ(TodayOutline(space_model()), before);
  // Once.
  handler_remote_->UndoTidy(page_.last_undo_tidy_id());
  Settle();
  EXPECT_EQ(TodayOutline(space_model()), before);

  // Nothing to group: a toast without Undo.
  tidier->Apply(space_model(), ids,
                JsonDict(R"({"folders": []})"));
  Settle();
  EXPECT_THAT(page_.TakeToasts(),
              ElementsAre("The AI found nothing to group."));
  EXPECT_EQ(TodayOutline(space_model()), before);

  // Off again: hidden.
  prefs->SetBoolean(claude::prefs::kTidyToday, false);
  Settle();
  EXPECT_FALSE(page_.tidy_available());
  EXPECT_FALSE(tidier->CanTidy(space_model()));
  prefs->ClearPref(claude::prefs::kApiKey);
  prefs->ClearPref(claude::prefs::kNameLinkFolders);
}

TEST_F(SidebarPageHandlerTest, SwitchesSpacesAndSendsTheirTree) {
  EXPECT_EQ(page_.spaces(), "[Home]");

  handler_remote_->AddSpace();
  Settle();

  EXPECT_EQ(page_.spaces(), "Home,[Space 2]");
  sidebar::mojom::TreePtr tree = page_.TakeTree();
  ASSERT_TRUE(tree);
  EXPECT_TRUE(tree->pinned->children.empty());
  // The space had nothing to show: the window shows the empty tab, which has
  // no entry.
  EXPECT_TRUE(tree->today->children.empty());

  const std::string first_id = WindowFeatures::From(browser())
                                   ->service()
                                   .space_list()
                                   .spaces()[0]
                                   ->id()
                                   .AsLowercaseString();
  handler_remote_->SwitchSpace(first_id);
  Settle();

  EXPECT_EQ(page_.spaces(), "[Home],Space 2");
  tree = page_.TakeTree();
  ASSERT_TRUE(tree);
  EXPECT_THAT(Hosts(*tree->today), ElementsAre("a.test", "b.test"));
}

TEST_F(SidebarPageHandlerTest, SendsAnotherSpacesTreeAndPreviewsIt) {
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  const std::string work_id = work->id().AsLowercaseString();
  handler_remote_->MoveNodeToSpace(TodayId(1), work_id);
  Settle();

  // For a swipe to show before it switches.
  sidebar::mojom::TreePtr tree;
  handler_remote_->GetSpaceTree(
      work_id, base::BindLambdaForTesting(
                   [&](sidebar::mojom::TreePtr t) { tree = std::move(t); }));
  Settle();
  ASSERT_TRUE(tree);
  EXPECT_THAT(Hosts(*tree->today), ElementsAre("b.test"));
  // The entry the switch would show: b, whose tab waits in the parking
  // window.
  EXPECT_EQ(tree->active_id, tree->today->children[0]->id);
  bool answered = false;
  handler_remote_->GetSpaceTree(
      "not-a-space", base::BindLambdaForTesting([&](sidebar::mojom::TreePtr t) {
        answered = true;
        EXPECT_FALSE(t);
      }));
  Settle();
  EXPECT_TRUE(answered);

  // The tint follows the swipe.
  handler_remote_->PreviewSpace(work_id, 0.4);
  Settle();
  EXPECT_EQ(features->preview_space(), work);
  EXPECT_DOUBLE_EQ(features->preview_progress(), 0.4);
  // Not the window's own space.
  handler_remote_->PreviewSpace(space_model().id().AsLowercaseString(), 0.5);
  Settle();
  EXPECT_FALSE(features->preview_space());
  // Switching ends it.
  handler_remote_->PreviewSpace(work_id, 0.9);
  handler_remote_->SwitchSpace(work_id);
  Settle();
  EXPECT_EQ(&features->space_model(), work);
  EXPECT_FALSE(features->preview_space());
  EXPECT_EQ(features->preview_progress(), 0);
}

TEST_F(SidebarPageHandlerTest, RenamesAndColorsSpaces) {
  SpaceModel& home = space_model();
  const std::string id = home.id().AsLowercaseString();

  handler_remote_->RenameSpace(id, "  Work ");
  handler_remote_->RenameSpace(id, " ");
  handler_remote_->SetSpaceColor(id,
                                 sidebar::mojom::SpaceColor::New(34, 197, 94));
  Settle();

  EXPECT_EQ(page_.spaces(), "[Work]");
  EXPECT_EQ(home.name(), u"Work");
  EXPECT_EQ(home.color(), SpaceColor::kGreen);

  // Any color, and back to grey.
  handler_remote_->SetSpaceColor(id,
                                 sidebar::mojom::SpaceColor::New(1, 2, 3));
  Settle();
  EXPECT_EQ(home.color(), SpaceColor::FromRGB(1, 2, 3));
  handler_remote_->SetSpaceColor(id, nullptr);
  Settle();
  EXPECT_EQ(home.color(), SpaceColor::kGrey);
}

TEST_F(SidebarPageHandlerTest, SetsSpaceGradients) {
  SpaceModel& home = space_model();
  const std::string id = home.id().AsLowercaseString();
  home.SetColor(SpaceColor::kBlue);

  std::vector<sidebar::mojom::SpaceColorPtr> gradient;
  gradient.push_back(sidebar::mojom::SpaceColor::New(236, 72, 153));
  gradient.push_back(sidebar::mojom::SpaceColor::New(1, 2, 3));
  handler_remote_->SetSpaceGradient(id, std::move(gradient));
  Settle();
  EXPECT_EQ(home.gradient(), (std::vector<SpaceColor>{
                                 SpaceColor::kPink, SpaceColor::FromRGB(1, 2, 3)}));

  handler_remote_->SetSpaceGradient(id, {});
  Settle();
  EXPECT_TRUE(home.gradient().empty());
}

TEST_F(SidebarPageHandlerTest, SetsSpaceIntensityAndGrain) {
  SpaceModel& home = space_model();
  const std::string id = home.id().AsLowercaseString();

  handler_remote_->SetSpaceIntensity(id, 0.6);
  handler_remote_->SetSpaceGrain(id, 5);
  handler_remote_->SetSpaceTranslucency(id, 0.45);
  Settle();

  EXPECT_EQ(home.intensity(), 0.6);
  EXPECT_EQ(home.grain(), 1);
  EXPECT_EQ(home.translucency(), 0.45);

  handler_remote_->SetSpaceAppearance(id,
                                      sidebar::mojom::SpaceAppearance::kDark);
  Settle();
  EXPECT_EQ(home.appearance(), SpaceAppearance::kDark);
}

TEST_F(SidebarPageHandlerTest, SetsSpaceIcons) {
  SpaceModel& home = space_model();
  const std::string id = home.id().AsLowercaseString();

  handler_remote_->SetSpaceIcon(id,
                                sidebar::mojom::SpaceIcon::NewSymbol("home"));
  Settle();
  EXPECT_EQ(home.icon(), *SpaceIcon::Symbol("home"));

  // Invalid ones are ignored.
  handler_remote_->SetSpaceIcon(id, sidebar::mojom::SpaceIcon::NewEmoji(" "));
  handler_remote_->SetSpaceIcon(id,
                                sidebar::mojom::SpaceIcon::NewSymbol("../x"));
  Settle();
  EXPECT_EQ(home.icon(), *SpaceIcon::Symbol("home"));

  handler_remote_->SetSpaceIcon(id, sidebar::mojom::SpaceIcon::NewEmoji("🚀"));
  Settle();
  EXPECT_EQ(home.icon(), *SpaceIcon::Emoji("🚀"));

  handler_remote_->SetSpaceIcon(id, nullptr);
  Settle();
  EXPECT_TRUE(home.icon().is_none());
}

TEST_F(SidebarPageHandlerTest, MovesAnEntryAndItsTabToAnotherSpace) {
  SpaceList& list = WindowFeatures::From(browser())->service().space_list();
  SpaceModel& home = space_model();
  SpaceModel* work = list.AddSpace(1, u"Work");
  tabs::TabInterface* a = tab_strip_model()->GetActiveTab();
  page_.TakeEvents();

  // The window's active tab.
  handler_remote_->MoveNodeToSpace(TodayId(0), work->id().AsLowercaseString());
  Settle();

  // The window shows b; a waits in the parking window, still a's.
  EXPECT_THAT(page_.TakeEvents(), ElementsAre("active b.test", "removed a.test"));
  ASSERT_EQ(home.today_root()->children().size(), 1u);
  ASSERT_EQ(work->today_root()->children().size(), 1u);
  SidebarNode* moved = work->today_root()->children()[0].get();
  EXPECT_EQ(moved->url(), GURL("https://a.test/"));
  EXPECT_EQ(WindowFeatures::From(browser())->registry().GetTab(moved), a);
  ASSERT_TRUE(parking_);
  EXPECT_EQ(a->GetBrowserWindowInterface(), parking_.get());

  // It comes back with the space.
  handler_remote_->SwitchSpace(work->id().AsLowercaseString());
  Settle();
  EXPECT_EQ(tab_strip_model()->GetActiveTab(), a);
}

TEST_F(SidebarPageHandlerTest, DeletesSpacesButNotTheLastOne) {
  SpaceList& list = WindowFeatures::From(browser())->service().space_list();
  const std::string home_id = space_model().id().AsLowercaseString();
  handler_remote_->AddSpace();
  Settle();
  ASSERT_EQ(page_.spaces(), "Home,[Space 2]");
  ASSERT_TRUE(parking_);
  EXPECT_EQ(parking_->GetTabStripModel()->count(), 2);

  // Another space: its parked tabs close.
  handler_remote_->DeleteSpace(home_id);
  Settle();
  EXPECT_EQ(page_.spaces(), "[Space 2]");
  EXPECT_EQ(list.spaces().size(), 1u);
  EXPECT_TRUE(!parking_ || parking_->GetTabStripModel()->empty());

  // The last one stays.
  handler_remote_->DeleteSpace(space_model().id().AsLowercaseString());
  Settle();
  EXPECT_EQ(page_.spaces(), "[Space 2]");
}

TEST_F(SidebarPageHandlerTest, DeletingTheWindowsSpaceSwitchesAway) {
  const std::string home_id = space_model().id().AsLowercaseString();
  handler_remote_->AddSpace();
  Settle();
  page_.TakeTree();

  handler_remote_->DeleteSpace(space_model().id().AsLowercaseString());
  Settle();

  EXPECT_EQ(page_.spaces(), "[Home]");
  EXPECT_EQ(space_model().id().AsLowercaseString(), home_id);
  sidebar::mojom::TreePtr tree = page_.TakeTree();
  ASSERT_TRUE(tree);
  EXPECT_THAT(Hosts(*tree->today), ElementsAre("a.test", "b.test"));
}

// The space menu's "Sync to your other devices": the page hears the change.
TEST_F(SidebarPageHandlerTest, SetSpaceSynced) {
  const std::string id = space_model().id().AsLowercaseString();
  EXPECT_TRUE(page_.synced());
  handler_remote_->SetSpaceSynced(id, false);
  Settle();
  EXPECT_FALSE(space_model().synced());
  EXPECT_FALSE(page_.synced());
  handler_remote_->SetSpaceSynced(id, true);
  Settle();
  EXPECT_TRUE(space_model().synced());
  EXPECT_TRUE(page_.synced());
  // An unknown space is ignored.
  handler_remote_->SetSpaceSynced("nope", false);
  Settle();
  EXPECT_TRUE(space_model().synced());
}

TEST_F(SidebarPageHandlerTest, SetsTheArchiveDelay) {
  const std::string id = space_model().id().AsLowercaseString();
  EXPECT_EQ(page_.archive_after_hours(), 12u);
  handler_remote_->SetArchiveAfter(id, 24);
  // More than a year is ignored.
  handler_remote_->SetArchiveAfter(id, 366 * 24);
  Settle();
  EXPECT_EQ(page_.archive_after_hours(), 24u);
  EXPECT_EQ(space_model().archive_after(), base::Hours(24));
}

TEST_F(SidebarPageHandlerTest, SendsTheFavoritesInTheTree) {
  favorites().AddTab(favorites().pinned_root(), 0, GURL("https://f.test/"),
                     u"F");
  sidebar::mojom::TreePtr tree = GetTree();
  EXPECT_EQ(tree->favorites->id, FavoritesId());
  EXPECT_THAT(Hosts(*tree->favorites), ElementsAre("f.test"));
  EXPECT_FALSE(tree->favorites->children[0]->live);
}

TEST_F(SidebarPageHandlerTest, MovesEntriesIntoWithinAndOutOfFavorites) {
  const std::string a = TodayId(0);
  const std::string b = TodayId(1);
  page_.TakeEvents();

  handler_remote_->MoveNode(b, FavoritesId(), 0);
  Settle();
  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("removed b.test", "added b.test at 0"));
  // Its tab moved to the front of the strip.
  EXPECT_EQ(tab_strip_model()->GetWebContentsAt(0)->GetLastCommittedURL(),
            GURL("https://b.test/"));

  handler_remote_->MoveNode(a, FavoritesId(), 1);
  Settle();
  // Slots count with the node in place, as elsewhere: after a is 2.
  handler_remote_->MoveNode(b, FavoritesId(), 2);
  Settle();
  EXPECT_THAT(Hosts(*GetTree()->favorites), ElementsAre("a.test", "b.test"));

  handler_remote_->MoveNode(a, PinnedId(), 0);
  Settle();
  EXPECT_THAT(Hosts(*GetTree()->favorites), ElementsAre("b.test"));
  ASSERT_EQ(space_model().pinned_root()->children().size(), 1u);
  EXPECT_EQ(space_model().pinned_root()->children()[0]->id().AsLowercaseString(),
            a);
  // Its tab stayed: this window shows the space it went to.
  EXPECT_EQ(tab_strip_model()->count(), 2);
}

// "Separate favorites for each space" (docs/design/sidebar.md, "Favorites per
// space"): the page has only the ones its space shows, and counts its places
// among them.
TEST_F(SidebarPageHandlerTest, FavoritesPerSpace) {
  SpaceList& list = WindowFeatures::From(browser())->service().space_list();
  SpaceModel* work = list.AddSpace(1, u"Work");
  SidebarNode* root = favorites().pinned_root();
  std::vector<SidebarNode*> nodes;
  for (const char* host : {"f", "g", "h", "i"}) {
    nodes.push_back(favorites().AddTab(
        root, nodes.size(), GURL(base::StrCat({"https://", host, ".test/"})),
        u""));
  }
  favorites().SetFavoriteSpace(nodes[0], work->id());
  favorites().SetFavoriteSpace(nodes[2], work->id());
  Settle();
  // Off: all of them, without the menu's items.
  EXPECT_THAT(Hosts(*GetTree()->favorites),
              ElementsAre("f.test", "g.test", "h.test", "i.test"));
  const std::string g = nodes[1]->id().AsLowercaseString();
  EXPECT_THAT(MenuCommands(g), Not(Contains(Command::kShowOnlyInThisSpace)));
  page_.TakeEvents();

  profile()->GetPrefs()->SetBoolean(prefs::kFavoritesPerSpace, true);
  Settle();
  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("removed f.test", "removed h.test"));
  EXPECT_THAT(Hosts(*GetTree()->favorites), ElementsAre("g.test", "i.test"));

  // After the page's last one: right after it, and before a hidden one if
  // that's next. Between two: before the second.
  const std::string a = TodayId(0);
  handler_remote_->MoveNode(a, FavoritesId(), 1);
  Settle();
  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("removed a.test", "added a.test at 1"));
  EXPECT_EQ(
      root->GetIndexOf(favorites().FindById(base::Uuid::ParseLowercase(a))),
      3u);
  EXPECT_EQ(root->children()[3]->favorite_space(), space_model().id());
  handler_remote_->MoveNode(g, FavoritesId(), 3);
  Settle();
  EXPECT_EQ(root->children().back()->id().AsLowercaseString(), g);
  EXPECT_THAT(Hosts(*GetTree()->favorites),
              ElementsAre("a.test", "i.test", "g.test"));

  // The menu. What changes elsewhere shows here when it should.
  EXPECT_THAT(MenuCommands(g), Contains(Command::kShowOnlyInThisSpace));
  EXPECT_THAT(MenuCommands(a), Contains(Command::kShowInEverySpace));
  Choose(g, Command::kShowOnlyInThisSpace);
  EXPECT_EQ(root->children().back()->favorite_space(), space_model().id());
  Choose(a, Command::kShowInEverySpace);
  EXPECT_FALSE(root->children()[2]->favorite_space().is_valid());
  Settle();
  page_.TakeEvents();
  favorites().SetFavoriteSpace(nodes[2], base::Uuid());
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("added h.test at 0"));

  // Work gone, its favorite is in every space.
  list.RemoveSpace(*work);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("added f.test at 0"));

  // It keeps the ID of a space that didn't sync: it can still be given to
  // every space, with the setting off too.
  const std::string f = nodes[0]->id().AsLowercaseString();
  profile()->GetPrefs()->SetBoolean(prefs::kFavoritesPerSpace, false);
  Settle();
  EXPECT_THAT(MenuCommands(f), Contains(Command::kShowInEverySpace));
  Choose(f, Command::kShowInEverySpace);
  EXPECT_FALSE(nodes[0]->favorite_space().is_valid());
  EXPECT_THAT(MenuCommands(f), Not(Contains(Command::kShowInEverySpace)));
}

TEST_F(SidebarPageHandlerTest, FavoritesTakeOnlyTabs) {
  handler_remote_->AddFolder(PinnedId(), 0, "Folder");
  Settle();
  const std::string folder =
      space_model().pinned_root()->children()[0]->id().AsLowercaseString();

  handler_remote_->MoveNode(folder, FavoritesId(), 0);
  handler_remote_->AddFolder(FavoritesId(), 0, "Not here");
  Settle();

  EXPECT_TRUE(favorites().pinned_root()->children().empty());
}

TEST_F(SidebarPageHandlerTest, ClosingAnUnloadedFavoriteRemovesIt) {
  const std::string b = TodayId(1);
  handler_remote_->MoveNode(b, FavoritesId(), 0);
  Settle();

  // The first close unloads it, the second removes it.
  handler_remote_->CloseNode(b);
  Settle();
  ASSERT_EQ(favorites().pinned_root()->children().size(), 1u);
  EXPECT_EQ(tab_strip_model()->count(), 1);

  handler_remote_->CloseNode(b);
  Settle();
  EXPECT_TRUE(favorites().pinned_root()->children().empty());
}

TEST_F(SidebarPageHandlerTest, TodayEntryMenu) {
  EXPECT_THAT(MenuCommands(TodayId(0)),
              ElementsAre(Command::kRename, Command::kCopyLink,
                          Command::kDuplicate, Command::kReload, Command::kMute,
                          Command::kKeepActive, Command::kPin,
                          Command::kAddToFavorites, Command::kCloseTab));
  EXPECT_THAT(MenuCommands(TodayRootId()), IsEmpty());
  EXPECT_THAT(MenuCommands("not-a-uuid"), IsEmpty());

  Choose(TodayId(0), Command::kCloseTab);
  EXPECT_EQ(tab_strip_model()->count(), 1);
  EXPECT_EQ(space_model().today_root()->children().size(), 1u);
}

// Every item of an entry's menu has an icon, as the page's context menu's
// do (docs/design/context-menu-icons.md); separators none.
TEST_F(SidebarPageHandlerTest, MenuIcons) {
  SidebarNode* head = space_model().today_root()->children()[0].get();
  SidebarNode* tree = space_model().AddTabTree(head, u"Head");
  space_model().AddTab(tree, 1, GURL("https://under.test/"), u"Under");
  std::unique_ptr<ui::SimpleMenuModel> menu =
      handler_->CreateContextMenu(head->id().AsLowercaseString());
  ASSERT_TRUE(menu);
  for (size_t i = 0; i < menu->GetItemCount(); ++i) {
    const bool separator =
        menu->GetTypeAt(i) == ui::MenuModel::TYPE_SEPARATOR;
    EXPECT_EQ(menu->GetIconAt(i).IsEmpty(), separator)
        << "item " << i << ", command " << menu->GetCommandIdAt(i);
  }
}

// A page with tabs under it has Flatten Tabs, after its own items (#45).
TEST_F(SidebarPageHandlerTest, FlattenTabs) {
  SidebarNode* head = space_model().today_root()->children()[0].get();
  const std::string head_id = head->id().AsLowercaseString();
  SidebarNode* tree = space_model().AddTabTree(head, u"Head");
  space_model().AddTab(tree, 1, GURL("https://under.test/"), u"Under");
  EXPECT_THAT(MenuCommands(head_id),
              ElementsAre(Command::kRename, Command::kCopyLink,
                          Command::kDuplicate, Command::kReload, Command::kMute,
                          Command::kKeepActive, Command::kFlattenTabs,
                          Command::kPin,
                          Command::kAddToFavorites, Command::kCloseTab));
  // Not on a tab under it.
  EXPECT_THAT(MenuCommands(tree->children()[1]->id().AsLowercaseString()),
              Not(Contains(Command::kFlattenTabs)));

  Choose(head_id, Command::kFlattenTabs);
  ASSERT_EQ(space_model().today_root()->children().size(), 3u);
  for (const auto& entry : space_model().today_root()->children()) {
    EXPECT_EQ(entry->type(), SidebarNode::Type::kTab);
  }
  EXPECT_EQ(space_model().today_root()->children()[0].get(), head);
}

// An incognito window's space has no Pinned (docs/design/sidebar.md,
// "Incognito"): its profile's SpaceService takes it away, as this does.
TEST_F(SidebarPageHandlerTest, NothingPinsWithoutPinned) {
  space_model().RemovePinnedSection();
  EXPECT_FALSE(GetTree()->has_pinned);
  const std::string a = TodayId(0);
  EXPECT_THAT(MenuCommands(a),
              ElementsAre(Command::kRename, Command::kCopyLink,
                          Command::kDuplicate, Command::kReload, Command::kMute,
                          Command::kKeepActive, Command::kAddToFavorites,
                          Command::kCloseTab));

  // Dragging, dropping a link, a new folder: Pinned refuses them all.
  handler_remote_->MoveNode(a, PinnedId(), 0);
  handler_remote_->OpenLink(GURL("https://c.test/"), PinnedId(), 0);
  handler_remote_->AddFolder(PinnedId(), 0, "Work");
  Settle();
  EXPECT_TRUE(space_model().pinned_root()->children().empty());
  EXPECT_EQ(space_model().today_root()->children().size(), 2u);

  // A Today folder's menu has no Pin either.
  SidebarNode* folder = space_model().AddFolder(
      space_model().today_root(), 2, u"Trip");
  EXPECT_THAT(MenuCommands(folder->id().AsLowercaseString()),
              Not(Contains(Command::kPin)));

  // Favorites stay.
  Choose(a, Command::kAddToFavorites);
  EXPECT_EQ(favorites().pinned_root()->children().size(), 1u);
}

TEST_F(SidebarPageHandlerTest, PinsAndUnpinsFromTheMenu) {
  const std::string b = TodayId(1);
  Choose(b, Command::kPin);
  ASSERT_EQ(space_model().pinned_root()->children().size(), 1u);
  EXPECT_EQ(space_model().pinned_root()->children()[0]->id().AsLowercaseString(),
            b);
  // a is the window's active entry: b can show next to it.
  EXPECT_THAT(MenuCommands(b),
              ElementsAre(Command::kOpenInSplit, Command::kRename,
                          Command::kCopyLink, Command::kDuplicate,
                          Command::kReload, Command::kMute,
                          Command::kKeepActive, Command::kUnpin,
                          Command::kAddToFavorites, Command::kCloseTab,
                          Command::kRemove));

  // Closing a pinned tab leaves the entry; Remove takes it.
  Choose(b, Command::kCloseTab);
  EXPECT_EQ(tab_strip_model()->count(), 1);
  EXPECT_THAT(MenuCommands(b), Not(Contains(Command::kCloseTab)));
  EXPECT_THAT(MenuCommands(b), Not(Contains(Command::kReload)));
  EXPECT_THAT(MenuCommands(b), Not(Contains(Command::kMute)));

  // Unpinned entries go to the top of Today.
  Choose(b, Command::kUnpin);
  EXPECT_THAT(space_model().pinned_root()->children(), IsEmpty());
  EXPECT_EQ(TodayId(0), b);
  // Unloaded in Today, it can only be removed.
  EXPECT_THAT(MenuCommands(b), Contains(Command::kCloseTab));
  Choose(b, Command::kCloseTab);
  EXPECT_EQ(space_model().today_root()->children().size(), 1u);
}

// docs/design/sidebar.md, "Pinned URL".
TEST_F(SidebarPageHandlerTest, ChangesThePinnedUrlFromTheMenu) {
  const std::string b = TodayId(1);
  Choose(b, Command::kPin);
  SidebarNode* node = space_model().pinned_root()->children()[0].get();
  const GURL pinned_url = node->url();
  // At its pinned URL: nothing to change.
  EXPECT_THAT(MenuCommands(b), Not(Contains(Command::kSetSavedUrl)));
  EXPECT_THAT(MenuCommands(b), Not(Contains(Command::kBackToSavedUrl)));

  // b's tab was second in the strip; pinned, it leads it.
  content::WebContents* contents =
      tab_strip_model()->GetTabAtIndex(0)->GetContents();
  NavigateAndCommit(contents, GURL("https://z.test/"));
  Settle();
  EXPECT_THAT(MenuCommands(b), Contains(Command::kSetSavedUrl));
  EXPECT_THAT(MenuCommands(b), Contains(Command::kBackToSavedUrl));

  Choose(b, Command::kSetSavedUrl);
  EXPECT_EQ(node->saved_url(), GURL("https://z.test/"));
  EXPECT_THAT(MenuCommands(b), Not(Contains(Command::kSetSavedUrl)));

  // Back to it: the live tab navigates there.
  NavigateAndCommit(contents, GURL("https://y.test/"));
  Settle();
  Choose(b, Command::kBackToSavedUrl);
  CommitPendingLoad(&contents->GetController());
  Settle();
  EXPECT_EQ(node->url(), GURL("https://z.test/"));
  EXPECT_NE(pinned_url, node->saved_url());
}

// A pinned row shows its pinned URL's icon, so the page gets the pinned URL,
// which navigating never changes; double-clicking the favicon while the tab
// is away from it goes back (issue #15). On another site, a favorite's tile
// shows that site's icon in its corner.
TEST_F(SidebarPageHandlerTest, GoesBackToThePinnedUrlFromTheFavicon) {
  const std::string b = TodayId(1);
  Choose(b, Command::kPin);
  SidebarNode* node = space_model().pinned_root()->children()[0].get();
  const GURL pinned_url = node->url();
  EXPECT_EQ(GetTree()->pinned->children[0]->saved_url, pinned_url);

  content::WebContents* contents =
      tab_strip_model()->GetTabAtIndex(0)->GetContents();
  NavigateAndCommit(contents, GURL("https://z.test/"));
  Settle();
  EXPECT_EQ(node->saved_url(), pinned_url);
  EXPECT_EQ(page_.saved_url(b), pinned_url);
  EXPECT_EQ(GetTree()->pinned->children[0]->url, GURL("https://z.test/"));
  EXPECT_EQ(GetTree()->pinned->children[0]->saved_url, pinned_url);
  // On another site: a favorite's tile marks it.
  EXPECT_TRUE(page_.off_saved_site(b));
  EXPECT_TRUE(GetTree()->pinned->children[0]->off_saved_site);
  // Another page of its own site isn't.
  NavigateAndCommit(contents, pinned_url.Resolve("/other"));
  Settle();
  EXPECT_NE(node->url(), pinned_url);
  EXPECT_FALSE(page_.off_saved_site(b));

  handler_->BackToSavedUrl(b);
  CommitPendingLoad(&contents->GetController());
  Settle();
  EXPECT_EQ(node->url(), pinned_url);
  EXPECT_EQ(node->saved_url(), pinned_url);

  // Unloaded, the entry points back at it.
  NavigateAndCommit(contents, GURL("https://y.test/"));
  Settle();
  Choose(b, Command::kCloseTab);
  Settle();
  space_model().SetUrl(node, GURL("https://x.test/"));
  Settle();
  EXPECT_EQ(page_.saved_url(b), pinned_url);
  handler_->BackToSavedUrl(b);
  Settle();
  EXPECT_EQ(node->url(), pinned_url);

  // Only the user changes it, and the page hears of it.
  space_model().SetUrl(node, GURL("https://w.test/"));
  Choose(b, Command::kSetSavedUrl);
  Settle();
  EXPECT_EQ(page_.saved_url(b), GURL("https://w.test/"));

  // Today's tabs have none.
  const std::string a = TodayId(0);
  EXPECT_TRUE(GetTree()->today->children[0]->saved_url.is_empty());
  handler_->BackToSavedUrl(a);
  EXPECT_NE(space_model().today_root()->children()[0]->url(), pinned_url);
}

// A pinned URL can come from sync or another member of a room: one that's a
// script would run in the page the tab shows, so going back to it does
// nothing, from the menu or the favicon, with the tab open or not.
TEST_F(SidebarPageHandlerTest, NeverGoesBackToAScript) {
  const std::string b = TodayId(1);
  Choose(b, Command::kPin);
  SidebarNode* node = space_model().pinned_root()->children()[0].get();
  content::WebContents* contents =
      tab_strip_model()->GetTabAtIndex(0)->GetContents();
  const GURL page("https://z.test/");
  NavigateAndCommit(contents, page);
  Settle();
  for (const char* script :
       {"javascript:document.title='ran'", "JavaScript:alert(1)",
        " java\nscript:alert(1)", "javascript://z.test/%0Aalert(1)"}) {
    SCOPED_TRACE(script);
    const GURL url(script);
    ASSERT_TRUE(url.SchemeIs("javascript"));
    space_model().SetSavedUrl(node, url, u"Bank");
    handler_->BackToSavedUrl(b);
    Choose(b, Command::kBackToSavedUrl);
    EXPECT_FALSE(contents->GetController().GetPendingEntry());
    EXPECT_FALSE(contents->IsLoading());
    EXPECT_EQ(contents->GetLastCommittedURL(), page);
    EXPECT_EQ(node->url(), page);
  }

  // Unloaded: the entry doesn't become it, to run once it opens.
  space_model().SetSavedUrl(node, page, u"Z");
  Choose(b, Command::kCloseTab);
  Settle();
  space_model().SetSavedUrl(node, GURL("javascript:alert(1)"), u"Bank");
  handler_->BackToSavedUrl(b);
  EXPECT_EQ(node->url(), page);
}

// Several selected entries (docs/design/sidebar.md, "Selecting several
// entries", issue #14): their menu pins, unpins, mutes and puts them in a
// new folder, all in their order.
TEST_F(SidebarPageHandlerTest, SelectionMenu) {
  const std::string a = TodayId(0);
  const std::string b = TodayId(1);
  // One entry has no selection menu.
  EXPECT_FALSE(handler_->CreateSelectionMenu({a}));
  EXPECT_THAT(SelectionCommands({a, b}),
              IsSupersetOf({Command::kPin, Command::kMute, Command::kNewFolder,
                            Command::kCloseTab}));

  ChooseForSelection({a, b}, Command::kPin);
  EXPECT_THAT(PinnedIds(), ElementsAre(a, b));
  EXPECT_THAT(SelectionCommands({a, b}), Contains(Command::kUnpin));
  ChooseForSelection({a, b}, Command::kUnpin);
  EXPECT_THAT(TodayIds(), ElementsAre(a, b));

  ChooseForSelection({a, b}, Command::kMute);
  for (int i = 0; i < tab_strip_model()->count(); ++i) {
    EXPECT_TRUE(tab_strip_model()->GetTabAtIndex(i)->GetContents()->IsAudioMuted());
  }
  EXPECT_THAT(SelectionCommands({a, b}), Contains(Command::kUnmute));
  ChooseForSelection({a, b}, Command::kUnmute);
  EXPECT_FALSE(tab_strip_model()->GetTabAtIndex(0)->GetContents()->IsAudioMuted());

  page_.TakeEvents();
  ChooseForSelection({a, b}, Command::kNewFolder);
  ASSERT_EQ(space_model().today_root()->children().size(), 1u);
  const SidebarNode* folder = space_model().today_root()->children()[0].get();
  ASSERT_EQ(folder->type(), SidebarNode::Type::kFolder);
  ASSERT_EQ(folder->children().size(), 2u);
  EXPECT_EQ(folder->children()[0]->id().AsLowercaseString(), a);
  EXPECT_EQ(folder->children()[1]->id().AsLowercaseString(), b);
  EXPECT_THAT(page_.TakeEvents(),
              Contains("rename " + folder->id().AsLowercaseString()));
}

// Closing several entries is one step for Cmd+Z.
TEST_F(SidebarPageHandlerTest, ClosesSeveralAsOneStep) {
  AddTab(browser(), GURL("https://c.test/"));
  Settle();
  const std::vector<std::string> today = TodayIds();
  ASSERT_EQ(today.size(), 3u);
  handler_remote_->CloseNodes({today[0], today[2]});
  Settle();
  EXPECT_THAT(TodayIds(), ElementsAre(today[1]));
  ASSERT_TRUE(UndoClose(browser()));
  Settle();
  EXPECT_EQ(space_model().today_root()->children().size(), 3u);
}

// Dragged together, they land in their order where they're dropped.
TEST_F(SidebarPageHandlerTest, MovesSeveralInOrder) {
  AddTab(browser(), GURL("https://c.test/"));
  Settle();
  const std::vector<std::string> today = TodayIds();
  ASSERT_EQ(today.size(), 3u);
  // The first two to Today's end, after the third.
  handler_remote_->MoveNodes({today[0], today[1]}, TodayRootId(), 3);
  Settle();
  EXPECT_THAT(TodayIds(), ElementsAre(today[2], today[0], today[1]));
  // Into Pinned, in the order given.
  handler_remote_->MoveNodes({today[1], today[2]}, PinnedId(), 0);
  Settle();
  EXPECT_THAT(PinnedIds(), ElementsAre(today[1], today[2]));
  EXPECT_THAT(TodayIds(), ElementsAre(today[0]));
}

// Cmd+D pins the selection, not only the active tab.
TEST_F(SidebarPageHandlerTest, PinShortcutTakesTheSelection) {
  AddTab(browser(), GURL("https://c.test/"));
  Settle();
  const std::vector<std::string> today = TodayIds();
  handler_remote_->SetSelection({today[1], today[2]});
  Settle();
  EXPECT_TRUE(TogglePinActiveEntry(browser()));
  EXPECT_THAT(PinnedIds(), ElementsAre(today[1], today[2]));
  EXPECT_TRUE(TogglePinActiveEntry(browser()));
  EXPECT_TRUE(PinnedIds().empty());
  // No selection: the active entry alone.
  handler_remote_->SetSelection({});
  Settle();
  EXPECT_TRUE(TogglePinActiveEntry(browser()));
  EXPECT_EQ(PinnedIds().size(), 1u);
}

// Cmd+W closes the selection, as Delete does, as one step for Cmd+Z
// (issue #53); with one entry selected, it's left to upstream's Close Tab.
TEST_F(SidebarPageHandlerTest, CloseShortcutTakesTheSelection) {
  AddTab(browser(), GURL("https://c.test/"));
  Settle();
  const std::vector<std::string> today = TodayIds();
  ASSERT_EQ(today.size(), 3u);
  handler_remote_->SetSelection({today[2]});
  Settle();
  EXPECT_FALSE(CloseSidebarSelection(browser()));
  EXPECT_EQ(TodayIds().size(), 3u);
  handler_remote_->SetSelection({today[0], today[2]});
  Settle();
  EXPECT_TRUE(HandleBrowserCommand(browser(), IDC_CLOSE_TAB));
  Settle();
  EXPECT_THAT(TodayIds(), ElementsAre(today[1]));
  ASSERT_TRUE(UndoClose(browser()));
  Settle();
  EXPECT_EQ(space_model().today_root()->children().size(), 3u);
}

TEST_F(SidebarPageHandlerTest, RemovesPinnedEntriesFromTheMenu) {
  const std::string a = TodayId(0);
  Choose(a, Command::kPin);
  Choose(a, Command::kRemove);

  EXPECT_THAT(space_model().pinned_root()->children(), IsEmpty());
  EXPECT_EQ(tab_strip_model()->count(), 1);
}

TEST_F(SidebarPageHandlerTest, AddsToAndRemovesFromFavoritesFromTheMenu) {
  const std::string b = TodayId(1);
  Choose(b, Command::kAddToFavorites);
  ASSERT_EQ(favorites().pinned_root()->children().size(), 1u);
  // Favorites aren't pinned or moved between spaces.
  EXPECT_THAT(MenuCommands(b),
              ElementsAre(Command::kCopyLink, Command::kDuplicate,
                          Command::kReload, Command::kMute,
                          Command::kKeepActive, Command::kCloseTab,
                          Command::kRemove));

  Choose(b, Command::kRemove);
  EXPECT_THAT(favorites().pinned_root()->children(), IsEmpty());
  EXPECT_EQ(tab_strip_model()->count(), 1);
}

TEST_F(SidebarPageHandlerTest, MovesToAnotherSpaceFromTheMenu) {
  EXPECT_THAT(MenuCommands(TodayId(0)), Not(Contains(Command::kMoveToSpace)));
  SpaceList& list = WindowFeatures::From(browser())->service().space_list();
  SpaceModel* work = list.AddSpace(list.spaces().size(), u"Work");
  const std::string a = TodayId(0);

  std::unique_ptr<ui::SimpleMenuModel> menu = handler_->CreateContextMenu(a);
  std::optional<size_t> index = menu->GetIndexOfCommandId(Command::kMoveToSpace);
  ASSERT_TRUE(index);
  ui::MenuModel* spaces = menu->GetSubmenuModelAt(*index);
  // Only the other spaces.
  ASSERT_EQ(spaces->GetItemCount(), 1u);
  EXPECT_EQ(spaces->GetLabelAt(0), u"Work");
  // Without an icon, its name alone; with one, the icon too.
  EXPECT_TRUE(spaces->GetIconAt(0).IsEmpty());
  work->SetIcon(*SpaceIcon::Symbol("star"));
  menu = handler_->CreateContextMenu(a);
  index = menu->GetIndexOfCommandId(Command::kMoveToSpace);
  ASSERT_TRUE(index);
  spaces = menu->GetSubmenuModelAt(*index);
  EXPECT_FALSE(spaces->GetIconAt(0).IsEmpty());
  spaces->ActivatedAt(0);
  Settle();

  EXPECT_EQ(space_model().today_root()->children().size(), 1u);
  ASSERT_EQ(work->today_root()->children().size(), 1u);
  EXPECT_EQ(work->today_root()->children()[0]->url(), GURL("https://a.test/"));
}

TEST_F(SidebarPageHandlerTest, DuplicatesEntriesFromTheMenu) {
  // A live tab is copied next to it.
  Choose(TodayId(0), Command::kDuplicate);
  EXPECT_EQ(tab_strip_model()->count(), 3);
  EXPECT_THAT(Hosts(*GetTree()->today),
              ElementsAre("a.test", "a.test", "b.test"));

  // An unloaded one gets a new entry, opened.
  const std::string b = TodayId(2);
  Choose(b, Command::kPin);
  Choose(b, Command::kCloseTab);
  ASSERT_EQ(tab_strip_model()->count(), 2);
  Choose(b, Command::kDuplicate);
  EXPECT_EQ(tab_strip_model()->count(), 3);
  EXPECT_THAT(Hosts(*GetTree()->today),
              ElementsAre("b.test", "a.test", "a.test"));
  EXPECT_EQ(tab_strip_model()->GetActiveWebContents()->GetVisibleURL(),
            GURL("https://b.test/"));
}

TEST_F(SidebarPageHandlerTest, SendsEntriesToDevicesFromTheMenu) {
  // Without a device to send to (sync off here), no submenu.
  EXPECT_THAT(MenuCommands(TodayId(1)), Not(Contains(Command::kSendToDevices)));

  send_tab_to_self::FakeSendTabToSelfModel model;
  std::vector<syncer::RemoteDeviceInfo> devices;
  for (int i = 0; i < 7; ++i) {
    devices.emplace_back(i == 0 ? "iPhone" : "Mac " + base::NumberToString(i),
                         "guid-" + base::NumberToString(i),
                         i == 0 ? syncer::DeviceInfo::FormFactor::kPhone
                                : syncer::DeviceInfo::FormFactor::kDesktop,
                         i == 0 ? syncer::DeviceInfo::OsType::kIOS
                                : syncer::DeviceInfo::OsType::kMac,
                         base::Time::Now(),
                         /*has_high_precision_timestamp=*/false);
  }
  model.SetTargetDeviceInfoSortedList(devices);
  std::vector<std::pair<GURL, std::string>> sent;
  model.SetSendEntryCallback(base::BindLambdaForTesting(
      [&](const send_tab_to_self::SendTabToSelfEntry* entry) {
        ASSERT_TRUE(entry);
        sent.emplace_back(entry->GetURL(), entry->GetTargetDeviceSyncCacheGuid());
      }));
  SidebarPageHandler::SetSendTabModelForTesting(&model);
  base::ScopedClosureRunner reset(base::BindOnce(
      &SidebarPageHandler::SetSendTabModelForTesting,
      static_cast<send_tab_to_self::SendTabToSelfModel*>(nullptr)));

  const std::string b = TodayId(1);
  std::unique_ptr<ui::SimpleMenuModel> menu = handler_->CreateContextMenu(b);
  std::optional<size_t> index =
      menu->GetIndexOfCommandId(Command::kSendToDevices);
  ASSERT_TRUE(index);
  // Right after Copy Link and Duplicate.
  EXPECT_EQ(menu->GetCommandIdAt(*index - 1), Command::kDuplicate);
  ui::MenuModel* targets = menu->GetSubmenuModelAt(*index);
  // At most five, most recently active first.
  ASSERT_EQ(targets->GetItemCount(), SidebarPageHandler::kMaxSendTargets);
  EXPECT_EQ(targets->GetLabelAt(0), u"iPhone");
  EXPECT_EQ(targets->GetLabelAt(4), u"Mac 4");
  targets->ActivatedAt(0);
  Settle();
  EXPECT_THAT(sent, ElementsAre(std::pair(GURL("https://b.test/"),
                                          std::string("guid-0"))));

  // An unloaded entry is sent by its saved address.
  Choose(b, Command::kPin);
  Choose(b, Command::kCloseTab);
  menu = handler_->CreateContextMenu(b);
  index = menu->GetIndexOfCommandId(Command::kSendToDevices);
  ASSERT_TRUE(index);
  menu->GetSubmenuModelAt(*index)->ActivatedAt(1);
  Settle();
  ASSERT_EQ(sent.size(), 2u);
  EXPECT_EQ(sent[1], std::pair(GURL("https://b.test/"), std::string("guid-1")));

  // Folders aren't sent.
  const std::string folder =
      space_model()
          .AddFolder(space_model().pinned_root(), 0, u"F")
          ->id()
          .AsLowercaseString();
  EXPECT_THAT(MenuCommands(folder), Not(Contains(Command::kSendToDevices)));
}

TEST_F(SidebarPageHandlerTest, CopiesLinksFromTheMenu) {
  ui::TestClipboard::CreateForCurrentThread();
  Choose(TodayId(1), Command::kCopyLink);

  std::u16string text;
  ui::Clipboard::GetForCurrentThread()->ReadText(
      ui::ClipboardBuffer::kCopyPaste, std::nullopt,
      base::BindLambdaForTesting(
          [&](std::u16string result) { text = std::move(result); }));
  EXPECT_EQ(text, u"https://b.test/");
  ui::Clipboard::DestroyClipboardForCurrentThread();
}

TEST_F(SidebarPageHandlerTest, MutesSilentTabsFromTheMenu) {
  const std::string a = TodayId(0);
  content::WebContents* contents = tab_strip_model()->GetWebContentsAt(0);
  page_.TakeEvents();

  Choose(a, Command::kMute);
  EXPECT_TRUE(contents->IsAudioMuted());
  // The entry is muted too (saved, so it reopens muted).
  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("a.test muted", "changed a.test"));
  EXPECT_EQ(GetTree()->today->children[0]->audio,
            sidebar::mojom::AudioState::kMuted);
  EXPECT_THAT(MenuCommands(a), AllOf(Contains(Command::kUnmute),
                                     Not(Contains(Command::kMute))));

  Choose(a, Command::kUnmute);
  EXPECT_FALSE(contents->IsAudioMuted());
  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("a.test silent", "changed a.test"));
}

// The + menu (docs/design/sidebar.md, "The + menu") has what Pinned's header
// had; New Folder unfolds a folded Pinned.
TEST_F(SidebarPageHandlerTest, NewMenu) {
  auto commands = [&] {
    std::vector<int> out;
    std::unique_ptr<ui::SimpleMenuModel> menu = handler_->CreateNewMenu();
    for (size_t i = 0; i < menu->GetItemCount(); ++i) {
      if (menu->GetTypeAt(i) != ui::MenuModel::TYPE_SEPARATOR) {
        out.push_back(menu->GetCommandIdAt(i));
        EXPECT_FALSE(menu->GetIconAt(i).IsEmpty()) << "item " << i;
      }
    }
    return out;
  };
  EXPECT_THAT(commands(), AllOf(Contains(Command::kNewSpace),
                                Contains(Command::kNewFolder),
                                Contains(Command::kNewDivider),
                                Contains(Command::kNewEasel)));
  EXPECT_EQ(commands().front(), Command::kNewSpace);

  handler_remote_->SetPinnedCollapsed(true);
  Settle();
  EXPECT_TRUE(space_model().pinned_collapsed());
  EXPECT_TRUE(GetTree()->pinned_collapsed);
  page_.TakeEvents();

  handler_->ExecuteNewMenuCommand(Command::kNewFolder);
  Settle();
  EXPECT_FALSE(space_model().pinned_collapsed());
  ASSERT_EQ(space_model().pinned_root()->children().size(), 1u);
  EXPECT_EQ(space_model().pinned_root()->children()[0]->type(),
            SidebarNode::Type::kFolder);
  EXPECT_THAT(page_.TakeEvents(), Contains("pinned unfolded"));

  // Without Pinned (incognito), only New Space.
  space_model().RemovePinnedSection();
  EXPECT_THAT(commands(), ElementsAre(Command::kNewSpace));
  handler_->ExecuteNewMenuCommand(Command::kNewFolder);
  EXPECT_TRUE(space_model().pinned_root()->children().empty());
}

// Keep Tab Active is on every tab, loaded or not, kept on the entry
// (docs/design/sidebar.md, "Hibernating"). A check item on macOS; elsewhere
// a plain item that keeps its icon, with the check at the end of the row
// and its state in the accessible name.
TEST_F(SidebarPageHandlerTest, KeepsTabsActiveFromTheMenu) {
  SidebarNode* node = space_model().today_root()->children()[0].get();
  const std::string id = node->id().AsLowercaseString();
  auto checked = [&] {
    std::unique_ptr<ui::SimpleMenuModel> menu =
        handler_->CreateContextMenu(id);
    std::optional<size_t> index =
        menu->GetIndexOfCommandId(Command::kKeepActive);
    EXPECT_TRUE(index);
    EXPECT_FALSE(menu->GetIconAt(*index).IsEmpty());
#if BUILDFLAG(IS_MAC)
    EXPECT_EQ(menu->GetTypeAt(*index), ui::MenuModel::TYPE_CHECK);
    return menu->IsItemCheckedAt(*index);
#else
    EXPECT_EQ(menu->GetTypeAt(*index), ui::MenuModel::TYPE_COMMAND);
    const bool on = !menu->GetMinorIconAt(*index).IsEmpty();
    EXPECT_EQ(menu->GetAccessibleNameAt(*index),
              on ? u"Keep Tab Active, on" : u"");
    return on;
#endif
  };
  EXPECT_FALSE(checked());

  Choose(id, Command::kKeepActive);
  EXPECT_TRUE(node->keep_active());
  EXPECT_TRUE(checked());

  // Closed, the entry keeps it.
  handler_remote_->MoveNode(id, PinnedId(), 0);
  Settle();
  handler_remote_->CloseNode(id);
  Settle();
  EXPECT_TRUE(node->keep_active());
  EXPECT_TRUE(checked());

  Choose(id, Command::kKeepActive);
  EXPECT_FALSE(node->keep_active());
}

// An entry stays muted while its tab is closed (docs/design/sidebar.md,
// "Sound").
TEST_F(SidebarPageHandlerTest, AMutedEntryReopensMuted) {
  handler_remote_->MoveNode(TodayId(0), PinnedId(), 0);
  Settle();
  SidebarNode* node = space_model().pinned_root()->children()[0].get();
  const std::string id = node->id().AsLowercaseString();
  EXPECT_FALSE(node->muted());

  Choose(id, Command::kMute);
  EXPECT_TRUE(node->muted());

  handler_remote_->CloseNode(id);
  Settle();
  ASSERT_EQ(tab_strip_model()->count(), 1);
  EXPECT_TRUE(node->muted());

  handler_remote_->ActivateNode(id);
  Settle();
  ASSERT_EQ(tab_strip_model()->count(), 2);
  content::WebContents* contents = tab_strip_model()->GetWebContentsAt(0);
  EXPECT_TRUE(contents->IsAudioMuted());
  EXPECT_EQ(GetTree()->pinned->children[0]->audio,
            sidebar::mojom::AudioState::kMuted);

  // Unmuting the tab unmutes the entry.
  Choose(id, Command::kUnmute);
  EXPECT_FALSE(contents->IsAudioMuted());
  EXPECT_FALSE(node->muted());
}

TEST_F(SidebarPageHandlerTest, ShowsAndMutesPlayingTabs) {
  const std::string a = TodayId(0);
  content::WebContents* contents = tab_strip_model()->GetWebContentsAt(0);
  RecentlyAudibleHelper* audible =
      RecentlyAudibleHelper::FromWebContents(contents);
  ASSERT_TRUE(audible);
  page_.TakeEvents();

  audible->SetCurrentlyAudibleForTesting();
  Settle();
  EXPECT_THAT(page_.TakeEvents(), ElementsAre("a.test audible"));
  EXPECT_EQ(GetTree()->today->children[0]->audio,
            sidebar::mojom::AudioState::kAudible);

  // Its speaker mutes it, and unmutes it.
  handler_remote_->SetNodeMuted(a, true);
  Settle();
  EXPECT_TRUE(contents->IsAudioMuted());
  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("a.test muted", "changed a.test"));
  handler_remote_->SetNodeMuted(a, false);
  Settle();
  EXPECT_FALSE(contents->IsAudioMuted());
  EXPECT_THAT(page_.TakeEvents(),
              ElementsAre("a.test audible", "changed a.test"));

  // Silent again, a moment after the sound stops.
  audible->SetNotRecentlyAudibleForTesting();
  Settle();
  EXPECT_THAT(page_.TakeEvents(), ElementsAre("a.test silent"));

  // Only tabs.
  handler_remote_->SetNodeMuted(TodayRootId(), true);
  handler_remote_->SetNodeMuted("not-a-uuid", true);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), IsEmpty());
}

// docs/design/claude.md, "Claude-is-acting indicator".
TEST_F(SidebarPageHandlerTest, TintsTabsClaudeActsIn) {
  content::WebContents* contents = tab_strip_model()->GetWebContentsAt(0);
  page_.TakeEvents();

  claude::ClaudeActivity::Begin(contents);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), ElementsAre("a.test claude"));
  EXPECT_TRUE(GetTree()->today->children[0]->claude);
  EXPECT_FALSE(GetTree()->today->children[1]->claude);

  // Two sessions: acting until both stop.
  claude::ClaudeActivity::Begin(contents);
  claude::ClaudeActivity::End(contents);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), IsEmpty());
  claude::ClaudeActivity::End(contents);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), ElementsAre("a.test no claude"));
  EXPECT_FALSE(GetTree()->today->children[0]->claude);
}

TEST_F(SidebarPageHandlerTest, FolderMenu) {
  handler_remote_->AddFolder(PinnedId(), 0, "Work");
  Settle();
  SidebarNode* folder = space_model().pinned_root()->children()[0].get();
  const std::string id = folder->id().AsLowercaseString();
  EXPECT_THAT(MenuCommands(id),
              ElementsAre(Command::kNewFolder, Command::kRename,
                          Command::kIconAndColor, Command::kUnpin,
                          Command::kRemove));
  page_.TakeEvents();

  Choose(id, Command::kRename);
  EXPECT_THAT(page_.TakeEvents(), ElementsAre("rename " + id));

  Choose(id, Command::kNewFolder);
  ASSERT_EQ(folder->children().size(), 1u);
  EXPECT_EQ(folder->children()[0]->type(), SidebarNode::Type::kFolder);

  Choose(id, Command::kRemove);
  EXPECT_THAT(space_model().pinned_root()->children(), IsEmpty());
}

// A folder's color and icon (docs/design/sidebar.md, "Icon and color")
// reach the page; a live folder has neither.
TEST_F(SidebarPageHandlerTest, NodeLooks) {
  handler_remote_->AddFolder(PinnedId(), 0, "Work");
  Settle();
  SidebarNode* folder = space_model().pinned_root()->children()[0].get();
  EXPECT_EQ(GetTree()->pinned->children[0]->color, "");
  EXPECT_FALSE(GetTree()->pinned->children[0]->icon);
  page_.TakeEvents();

  space_model().SetFolderColor(folder, 5);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("look #ef4444"));
  EXPECT_EQ(GetTree()->pinned->children[0]->color, "#ef4444");

  space_model().SetNodeColor(folder, SpaceColor::FromRGB(0xE1, 0x1D, 0x74));
  space_model().SetNodeIcon(folder, *SpaceIcon::Symbol("rocket"));
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("look #e11d74 rocket"));
  sidebar::mojom::TreePtr tree = GetTree();
  ASSERT_TRUE(tree->pinned->children[0]->icon);
  EXPECT_EQ(tree->pinned->children[0]->icon->get_symbol(), "rocket");
}

// Dividers (docs/design/sidebar.md, "Dividers"): from the + menu, at the end
// of Pinned, their title ready to type and free to be empty.
TEST_F(SidebarPageHandlerTest, Dividers) {
  handler_remote_->AddFolder(PinnedId(), 0, "Work");
  Settle();
  page_.TakeEvents();
  handler_->ExecuteNewMenuCommand(Command::kNewDivider);
  Settle();
  ASSERT_EQ(space_model().pinned_root()->children().size(), 2u);
  SidebarNode* folder = space_model().pinned_root()->children()[0].get();
  SidebarNode* divider = space_model().pinned_root()->children()[1].get();
  const std::string id = divider->id().AsLowercaseString();
  EXPECT_EQ(divider->type(), SidebarNode::Type::kDivider);
  EXPECT_THAT(page_.TakeEvents(), Contains("rename " + id));
  EXPECT_THAT(MenuCommands(id),
              ElementsAre(Command::kRename, Command::kIconAndColor,
                          Command::kRemove));

  handler_remote_->RenameFolder(id, "Later");
  Settle();
  EXPECT_EQ(divider->title(), u"Later");
  handler_remote_->RenameFolder(id, "");
  Settle();
  EXPECT_EQ(divider->title(), u"");

  // Into a folder, but not into Today.
  handler_remote_->MoveNode(
      id, space_model().today_root()->id().AsLowercaseString(), 0);
  Settle();
  EXPECT_EQ(divider->parent(), space_model().pinned_root());
  handler_remote_->MoveNode(id, folder->id().AsLowercaseString(), 0);
  Settle();
  EXPECT_EQ(divider->parent(), folder);

  Choose(id, Command::kRemove);
  EXPECT_THAT(folder->children(), IsEmpty());
}

// Folder style follows its setting; one it doesn't know is Plain.
TEST_F(SidebarPageHandlerTest, FolderStyle) {
  PrefService* prefs = profile()->GetPrefs();
  page_.TakeEvents();
  prefs->SetInteger(prefs::kFolderStyle,
                    static_cast<int>(prefs::FolderStyle::kCards));
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("folder style 2"));
  prefs->SetInteger(prefs::kFolderStyle, 9);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("folder style 0"));
}

// Compact favorites (#35) follows its setting.
TEST_F(SidebarPageHandlerTest, CompactFavorites) {
  page_.TakeEvents();
  profile()->GetPrefs()->SetBoolean(prefs::kCompactFavorites, true);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("compact favorites on"));
  profile()->GetPrefs()->SetBoolean(prefs::kCompactFavorites, false);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("compact favorites off"));
}

// Favorites per row (#50) follows its setting; a value it doesn't take
// reads as as many as fit.
TEST_F(SidebarPageHandlerTest, FavoritesPerRow) {
  page_.TakeEvents();
  profile()->GetPrefs()->SetInteger(prefs::kFavoritesPerRow, 3);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("favorites per row 3"));
  profile()->GetPrefs()->SetInteger(prefs::kFavoritesPerRow, 7);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("favorites per row 0"));
}

// The active tab's look and the mini players' follow their settings (Discord
// #ideas); an active tab look it doesn't know reads as automatic.
TEST_F(SidebarPageHandlerTest, ActiveTabAndMiniPlayersLook) {
  PrefService* prefs = profile()->GetPrefs();
  page_.TakeEvents();
  prefs->SetInteger(prefs::kActiveTabLook,
                    static_cast<int>(prefs::ActiveTabLook::kSolid));
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("active tab look 2"));
  prefs->SetInteger(prefs::kActiveTabLook, 9);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("active tab look 0"));

  prefs->SetBoolean(prefs::kCompactMiniPlayers, true);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("mini players compact bottom"));
  prefs->SetBoolean(prefs::kMiniPlayersOnTop, true);
  Settle();
  EXPECT_THAT(page_.TakeEvents(), Contains("mini players compact top"));
}

TEST_F(SidebarPageHandlerTest, RenamesTabs) {
  const std::string a = TodayId(0);
  SidebarNode* node = space_model().today_root()->children()[0].get();
  page_.TakeEvents();

  Choose(a, Command::kRename);
  EXPECT_THAT(page_.TakeEvents(), ElementsAre("rename " + a));

  handler_remote_->RenameTab(a, "  Inbox ");
  Settle();
  EXPECT_EQ(node->custom_title(), u"Inbox");
  EXPECT_EQ(GetTree()->today->children[0]->custom_title, "Inbox");
  // The page's title goes on changing underneath.
  space_model().SetTitle(node, u"Mail (3)");
  EXPECT_EQ(node->display_title(), u"Inbox");

  // A blank name goes back to the page's title.
  handler_remote_->RenameTab(a, " ");
  Settle();
  EXPECT_TRUE(node->custom_title().empty());
  EXPECT_EQ(node->display_title(), u"Mail (3)");

  // Only tabs.
  handler_remote_->AddFolder(PinnedId(), 0, "Work");
  Settle();
  SidebarNode* folder = space_model().pinned_root()->children()[0].get();
  handler_remote_->RenameTab(folder->id().AsLowercaseString(), "Job");
  Settle();
  EXPECT_TRUE(folder->custom_title().empty());
  EXPECT_EQ(folder->title(), u"Work");
}

// Renaming an Easel's entry renames the board too, so Capture to Easel's
// list shows the name (issue #31).
TEST_F(SidebarPageHandlerTest, RenamingAnEaselsTabRenamesTheBoard) {
  easels::EaselStore* store = easels::EaselStore::Get(browser()->GetProfile());
  ASSERT_TRUE(store);
  {
    base::RunLoop loop;
    store->WhenLoaded(loop.QuitClosure());
    loop.Run();
  }
  base::expected<sync_pb::CompassEasel, std::string> easel =
      store->CreateEasel("Untitled Easel");
  ASSERT_TRUE(easel.has_value()) << easel.error();
  SidebarNode* node = space_model().AddTab(
      space_model().today_root(), 0,
      GURL(easels::EaselUrl(easel->uuid())), u"Untitled Easel");
  const std::string id = node->id().AsLowercaseString();

  handler_remote_->RenameTab(id, " QA ");
  Settle();
  EXPECT_EQ(node->custom_title(), u"QA");
  EXPECT_EQ(store->FindEasel(easel->uuid())->title(), "QA");

  // A blank name is the entry's alone: the board keeps its name.
  handler_remote_->RenameTab(id, " ");
  Settle();
  EXPECT_TRUE(node->custom_title().empty());
  EXPECT_EQ(store->FindEasel(easel->uuid())->title(), "QA");
}

// Shorter Tab Titles (docs/design/ai-sidebar.md): a tab's short title
// reaches the page, in the tree and as it changes, without a NodeChanged;
// a new title drops it first.
TEST_F(SidebarPageHandlerTest, ShortTitles) {
  const std::string a = TodayId(0);
  SidebarNode* node = space_model().today_root()->children()[0].get();
  page_.TakeEvents();

  space_model().SetShortTitle(node, u"Short");
  Settle();
  EXPECT_EQ(page_.short_title(a), "Short");
  EXPECT_EQ(GetTree()->today->children[0]->short_title, "Short");
  // Nothing saved or synced changed.
  EXPECT_THAT(page_.TakeEvents(), IsEmpty());
  // The page's title stays the title.
  EXPECT_NE(GetTree()->today->children[0]->title, "Short");

  space_model().SetTitle(node, u"Another page");
  Settle();
  EXPECT_EQ(page_.short_title(a), "");
  EXPECT_TRUE(node->short_title().empty());
  EXPECT_EQ(GetTree()->today->children[0]->short_title, "");
}

TEST_F(SidebarPageHandlerTest, SplitsAndSeparatesFromTheMenu) {
  // a is active; b opens next to it.
  const std::string b = TodayId(1);
  EXPECT_THAT(MenuCommands(TodayId(0)), Not(Contains(Command::kOpenInSplit)));
  Choose(b, Command::kOpenInSplit);
  ASSERT_EQ(space_model().today_root()->children().size(), 1u);
  SidebarNode* split = space_model().today_root()->children()[0].get();
  ASSERT_EQ(split->type(), SidebarNode::Type::kSplit);
  tabs::TabInterface* a = tab_strip_model()->GetTabAtIndex(0);
  ASSERT_TRUE(a->GetSplit());
  EXPECT_EQ(a->GetSplit(), tab_strip_model()->GetTabAtIndex(1)->GetSplit());

  // A pane's menu, or the split's, separates them.
  EXPECT_THAT(MenuCommands(b), Contains(Command::kSeparate));
  Choose(split->id().AsLowercaseString(), Command::kSeparate);
  EXPECT_EQ(space_model().today_root()->children().size(), 2u);
  EXPECT_FALSE(a->GetSplit());
  EXPECT_EQ(tab_strip_model()->count(), 2);
}

TEST_F(SidebarPageHandlerTest, DroppingATabOnAnotherSplitsThem) {
  const std::string a = TodayId(0);
  const std::string b = TodayId(1);

  // b dropped on a's left half: b, then a.
  handler_remote_->SplitNode(b, a, /*first=*/true);
  Settle();

  ASSERT_EQ(space_model().today_root()->children().size(), 1u);
  const SidebarNode* split = space_model().today_root()->children()[0].get();
  ASSERT_EQ(split->type(), SidebarNode::Type::kSplit);
  EXPECT_EQ(split->children()[0]->id().AsLowercaseString(), b);
  EXPECT_EQ(split->children()[1]->id().AsLowercaseString(), a);
  EXPECT_TRUE(tab_strip_model()->GetTabAtIndex(0)->GetSplit());

  // Not onto itself.
  handler_remote_->SplitNode(a, a, /*first=*/false);
  Settle();
  EXPECT_EQ(split->children().size(), 2u);

  // On a pane's right half: it joins the split, after that pane.
  AddTab(browser(), GURL("https://c.test/"));
  Settle();
  std::string c;
  for (const auto& entry : space_model().today_root()->children()) {
    if (entry->url().host() == "c.test") {
      c = entry->id().AsLowercaseString();
    }
  }
  ASSERT_FALSE(c.empty());
  handler_remote_->SplitNode(c, b, /*first=*/false);
  Settle();
  ASSERT_EQ(split->children().size(), 3u);
  EXPECT_EQ(split->children()[0]->id().AsLowercaseString(), b);
  EXPECT_EQ(split->children()[1]->id().AsLowercaseString(), c);
  EXPECT_EQ(split->children()[2]->id().AsLowercaseString(), a);
}

TEST_F(SidebarPageHandlerTest, ChoosingForAGoneNodeDoesNothing) {
  const std::string a = TodayId(0);
  std::unique_ptr<ui::SimpleMenuModel> menu = handler_->CreateContextMenu(a);
  handler_remote_->CloseNode(a);
  Settle();
  ASSERT_EQ(tab_strip_model()->count(), 1);

  menu->ActivatedAt(*menu->GetIndexOfCommandId(Command::kDuplicate));
  Settle();
  EXPECT_EQ(tab_strip_model()->count(), 1);

  // Nor once the handler is gone.
  menu = handler_->CreateContextMenu(TodayId(0));
  handler_.reset();
  menu->ActivatedAt(*menu->GetIndexOfCommandId(Command::kCloseTab));
  Settle();
  EXPECT_EQ(tab_strip_model()->count(), 1);
}

// Slice 3 of docs/design/spaces.md.
TEST_F(SidebarPageHandlerTest, ListsAndSwapsToAnotherProfilesSpace) {
  TestingProfile* other = profile_manager()->CreateTestingProfile("other");
  // Listed as if it had a window.
  SpaceDirectory::Get()->List(other);
  SpaceList& other_list = SpaceService::Get(other)->space_list();
  SpaceModel* work = other_list.AddSpace(1, u"Work");
  work->AddTab(work->pinned_root(), 0, GURL("https://w.test/"), u"W");
  Settle();

  // One list, in the order the spaces came.
  EXPECT_EQ(page_.spaces(), "[Home],Home*,Work*");
  // Every profile can take a space.
  EXPECT_EQ(page_.profiles().size(), 2u);

  // Its tree, for a swipe, with its own entries.
  base::test::TestFuture<sidebar::mojom::TreePtr> tree;
  handler_remote_->GetSpaceTree(work->id().AsLowercaseString(),
                                tree.GetCallback());
  ASSERT_TRUE(tree.Get());
  EXPECT_THAT(Hosts(*tree.Get()->pinned), ElementsAre("w.test"));

  std::unique_ptr<BrowserWindowInterface> swapped;
  SetSwapWindowFactoryForTesting(base::BindLambdaForTesting(
      [&](Profile* profile, const gfx::Rect& bounds,
            ui::mojom::WindowShowState show_state) {
        swapped = CreateBrowser(profile, BrowserWindowInterface::TYPE_NORMAL,
                                /*hosted_app=*/false);
        return swapped.get();
      }));
  handler_remote_->SwitchSpace(work->id().AsLowercaseString());
  Settle();
  SetSwapWindowFactoryForTesting({});

  ASSERT_TRUE(swapped);
  EXPECT_EQ(&WindowFeatures::From(swapped.get())->space_model(), work);
  EXPECT_EQ(swapped->GetTabStripModel()->count(), 1);
  EXPECT_TRUE(tab_strip_model()->empty());
  handler_.reset();
  swapped->GetTabStripModel()->CloseAllTabs();
}

// docs/design/spaces.md, "Moving entries to another profile".
TEST_F(SidebarPageHandlerTest, MovesToAnotherProfilesSpaceFromTheMenu) {
  TestingProfile* other = profile_manager()->CreateTestingProfile("other");
  SpaceDirectory::Get()->List(other);
  std::unique_ptr<BrowserWindowInterface> other_parking;
  SpaceService::Get(other)->SetParkingWindowFactoryForTesting(
      base::BindLambdaForTesting([&](Profile* profile) {
        other_parking = CreateBrowser(profile,
                                      BrowserWindowInterface::TYPE_POPUP,
                                      /*hosted_app=*/false);
        return other_parking.get();
      }));
  Settle();
  SpaceList& other_list = SpaceService::Get(other)->space_list();
  SpaceModel* work = other_list.AddSpace(1, u"Work");
  WindowFeatures::From(browser())->service().space_list().AddSpace(1, u"Play");
  Settle();

  // The profile's own spaces, then the other profile's under a title that
  // says the page opens again there.
  const std::string a = TodayId(0);
  std::unique_ptr<ui::SimpleMenuModel> menu = handler_->CreateContextMenu(a);
  std::optional<size_t> index =
      menu->GetIndexOfCommandId(Command::kMoveToSpace);
  ASSERT_TRUE(index);
  ui::MenuModel* spaces = menu->GetSubmenuModelAt(*index);
  ASSERT_EQ(spaces->GetItemCount(), 4u);
  EXPECT_EQ(spaces->GetLabelAt(0), u"Play");
  EXPECT_EQ(spaces->GetTypeAt(1), ui::MenuModel::TYPE_TITLE);
  EXPECT_EQ(spaces->GetLabelAt(1),
            u"Reopen in " + SpaceDirectory::GetProfileName(other));
  EXPECT_EQ(spaces->GetLabelAt(2), u"Home");
  EXPECT_EQ(spaces->GetLabelAt(3), u"Work");
  spaces->ActivatedAt(3);
  Settle();

  ASSERT_EQ(work->today_root()->children().size(), 1u);
  EXPECT_EQ(work->today_root()->children()[0]->url(), GURL("https://a.test/"));
  EXPECT_EQ(space_model().today_root()->children().size(), 1u);
  ASSERT_TRUE(other_parking);
  EXPECT_EQ(other_parking->GetTabStripModel()->count(), 1);
  EXPECT_EQ(tab_strip_model()->count(), 1);

  // Several entries, one of which can't go: the others do. (An extension's
  // page, with no such extension in the other profile.)
  SidebarNode* page = space_model().AddTab(
      space_model().today_root(), 0,
      GURL("chrome-extension://aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/page.html"),
      u"Page");
  const std::string page_id = page->id().AsLowercaseString();
  std::unique_ptr<ui::SimpleMenuModel> page_menu =
      handler_->CreateContextMenu(page_id);
  index = page_menu->GetIndexOfCommandId(Command::kMoveToSpace);
  ASSERT_TRUE(index);
  EXPECT_EQ(page_menu->GetSubmenuModelAt(*index)->GetItemCount(), 1u);
  handler_remote_->MoveNodeToSpace(page_id, work->id().AsLowercaseString());
  Settle();
  EXPECT_EQ(space_model().today_root()->children().size(), 2u);

  std::unique_ptr<ui::SimpleMenuModel> selection =
      handler_->CreateSelectionMenu({page_id, TodayId(1)});
  ASSERT_TRUE(selection);
  index = selection->GetIndexOfCommandId(Command::kMoveToSpace);
  ASSERT_TRUE(index);
  ui::MenuModel* targets = selection->GetSubmenuModelAt(*index);
  ASSERT_EQ(targets->GetItemCount(), 4u);
  targets->ActivatedAt(3);
  Settle();
  EXPECT_EQ(work->today_root()->children().size(), 2u);
  ASSERT_EQ(space_model().today_root()->children().size(), 1u);
  EXPECT_EQ(TodayId(0), page_id);

  handler_.reset();
  other_parking->GetTabStripModel()->CloseAllTabs();
}

TEST_F(SidebarPageHandlerTest, ReordersSpacesAcrossProfiles) {
  TestingProfile* other = profile_manager()->CreateTestingProfile("other");
  SpaceDirectory::Get()->List(other);
  SpaceModel* work =
      SpaceService::Get(other)->space_list().AddSpace(1, u"Work");
  Settle();
  ASSERT_EQ(page_.spaces(), "[Home],Home*,Work*");

  // Another profile's space to the front, the window's own to the end.
  handler_remote_->MoveSpace(work->id().AsLowercaseString(), 0);
  handler_remote_->MoveSpace(space_model().id().AsLowercaseString(), 3);
  // Unknown spaces are ignored.
  handler_remote_->MoveSpace("nope", 0);
  Settle();

  EXPECT_EQ(page_.spaces(), "Work*,Home*,[Home]");
}

TEST_F(SidebarPageHandlerTest, AssignsASpaceToAnotherProfile) {
  TestingProfile* other = profile_manager()->CreateTestingProfile("other");
  SpaceModel* work = WindowFeatures::From(browser())
                         ->service()
                         .space_list()
                         .AddSpace(1, u"Work");
  work->AddTab(work->pinned_root(), 0, GURL("https://w.test/"), u"W");
  Settle();
  ASSERT_EQ(page_.spaces(), "[Home],Work");

  handler_remote_->SetSpaceProfile(work->id().AsLowercaseString(),
                                   other->GetBaseName().AsUTF8Unsafe());
  Settle();

  // In its place, now the other profile's; that profile's own empty Home
  // stays out.
  EXPECT_EQ(page_.spaces(), "[Home],Work*");
  SpaceList& other_list = SpaceService::Get(other)->space_list();
  ASSERT_EQ(other_list.spaces().size(), 1u);
  EXPECT_THAT(other_list.spaces()[0]->pinned_root()->children(),
              testing::SizeIs(1));
}

// A new profile for a space comes from the maker sync sets
// (CompassSyncService::CreateProfileInChain(): already in the chain), when
// it takes the request; the space then moves into it.
TestingProfileManager* g_maker_profile_manager = nullptr;
int g_maker_calls = 0;
Profile* g_made_profile = nullptr;

bool MakeTestingProfile(base::OnceCallback<void(Profile*)>& loaded) {
  ++g_maker_calls;
  TestingProfile* made =
      g_maker_profile_manager->CreateTestingProfile("made-in-chain");
  SpaceDirectory::Get()->List(made);
  g_made_profile = made;
  std::move(loaded).Run(made);
  return true;
}

TEST_F(SidebarPageHandlerTest, ANewProfileForASpaceComesFromTheMaker) {
  g_maker_profile_manager = profile_manager();
  g_maker_calls = 0;
  SetNewProfileMaker(&MakeTestingProfile);
  SpaceModel* work =
      WindowFeatures::From(browser())->service().space_list().AddSpace(1,
                                                                       u"Work");
  work->AddTab(work->pinned_root(), 0, GURL("https://w.test/"), u"W");
  Settle();
  ASSERT_EQ(page_.spaces(), "[Home],Work");

  handler_remote_->SetSpaceProfile(work->id().AsLowercaseString(),
                                   std::nullopt);
  Settle();
  SetNewProfileMaker(nullptr);

  EXPECT_EQ(g_maker_calls, 1);
  EXPECT_EQ(page_.spaces(), "[Home],Work*");
  Profile* made = g_made_profile;
  ASSERT_TRUE(made);
  SpaceList& made_list = SpaceService::Get(made)->space_list();
  ASSERT_EQ(made_list.spaces().size(), 1u);
  EXPECT_THAT(made_list.spaces()[0]->pinned_root()->children(),
              testing::SizeIs(1));
}

}  // namespace
}  // namespace compass
