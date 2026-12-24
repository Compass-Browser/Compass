// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The open tabs of a space that stays on this device, in what session sync
// writes (docs/design/sync.md, "Spaces that don't sync").

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sync/sessions/sync_sessions_web_contents_router.h"
#include "chrome/browser/sync/sessions/sync_sessions_web_contents_router_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/sync/browser_synced_window_delegates_getter.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/empty_tab.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/sync/protocol/session_specifics.pb.h"
#include "components/sync_device_info/device_info.h"
#include "components/sync_sessions/local_session_event_handler_impl.h"
#include "components/sync_sessions/mock_sync_sessions_client.h"
#include "components/sync_sessions/synced_session_tracker.h"
#include "content/public/test/browser_test.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace compass {
namespace {

using ::sync_sessions::LocalSessionEventHandlerImpl;
using ::testing::Contains;
using ::testing::NiceMock;
using ::testing::Not;
using ::testing::Return;
using ::testing::UnorderedElementsAreArray;

GURL Page(std::string_view name) {
  return GURL(base::StrCat({"data:text/html,", name}));
}

// What the server has of this device's open tabs, by tab node. Upstream's
// handler writes it, as it does with sync on.
class FakeServer : public LocalSessionEventHandlerImpl::Delegate {
 public:
  // The pages of its tabs.
  std::vector<std::string> Pages() const {
    std::vector<std::string> names;
    for (const auto& [node, tab] : tabs_) {
      names.push_back(NameOf(tab));
    }
    return names;
  }

  // Every page it ever got.
  const std::set<std::string>& ever() const { return ever_; }

  // The number of tabs in the windows that other devices list.
  int ListedTabs() const {
    int count = 0;
    for (const auto& window : header_.window()) {
      count += window.tab_size();
    }
    return count;
  }

  // LocalSessionEventHandlerImpl::Delegate:
  std::unique_ptr<LocalSessionEventHandlerImpl::WriteBatch>
  CreateLocalSessionWriteBatch() override {
    return std::make_unique<Batch>(*this);
  }
  bool IsTabNodeUnsynced(int tab_node_id) override { return false; }
  void TrackLocalNavigationId(base::Time timestamp, int unique_id) override {}

 private:
  static std::string NameOf(const sync_pb::SessionTab& tab) {
    const std::string& url =
        tab.navigation(tab.current_navigation_index()).virtual_url();
    return url.substr(url.find(',') + 1);
  }

  class Batch : public LocalSessionEventHandlerImpl::WriteBatch {
   public:
    explicit Batch(FakeServer& server) : server_(server) {}

    void Delete(int tab_node_id) override { server_->tabs_.erase(tab_node_id); }
    void Put(std::unique_ptr<sync_pb::SessionSpecifics> specifics) override {
      if (specifics->has_header()) {
        server_->header_ = specifics->header();
      } else {
        server_->tabs_[specifics->tab_node_id()] = specifics->tab();
        server_->ever_.insert(NameOf(specifics->tab()));
      }
    }
    void Commit() override {}

   private:
    const raw_ref<FakeServer> server_;
  };

  std::map<int, sync_pb::SessionTab> tabs_;
  std::set<std::string> ever_;
  sync_pb::SessionHeader header_;
};

class SessionSyncBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    windows_ = std::make_unique<browser_sync::BrowserSyncedWindowDelegatesGetter>(
        browser()->GetProfile());
    ON_CALL(client_, GetSyncedWindowDelegatesGetter())
        .WillByDefault(Return(windows_.get()));
    tracker_.InitLocalSession("tag", "This device",
                              syncer::DeviceInfo::DeviceType::kMac,
                              syncer::DeviceInfo::FormFactor::kDesktop);
  }

  void TearDownOnMainThread() override {
    if (handler_) {
      router()->Stop();
    }
    handler_.reset();
    windows_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

 protected:
  // From here on the server has the tabs.
  void StartSync() {
    handler_ = std::make_unique<LocalSessionEventHandlerImpl>(
        &server_, &client_, &tracker_, /*is_new_session=*/true);
    router()->StartRoutingTo(handler_.get());
  }

  sync_sessions::SyncSessionsWebContentsRouter* router() {
    return sync_sessions::SyncSessionsWebContentsRouterFactory::GetForProfile(
        browser()->GetProfile());
  }

  WindowFeatures* features() { return WindowFeatures::From(browser()); }
  SpaceService* service() {
    return SpaceService::Get(browser()->GetProfile());
  }
  SpaceModel* AddSpace() { return service()->space_list().AddSpace(1, u"Work"); }
  // The entry of the tab the window shows.
  SidebarNode* ShownNode() {
    return service()->registry().GetNode(
        browser()->GetTabStripModel()->GetActiveTab());
  }

  // Waits until the server has these pages and no others, in the windows other
  // devices list too, and nothing more is about to change.
  void ExpectPages(std::vector<std::string> pages) {
    std::ranges::sort(pages);
    std::ignore = base::test::RunUntil([&] {
      std::vector<std::string> have = server_.Pages();
      std::ranges::sort(have);
      return have == pages;
    });
    base::RunLoop().RunUntilIdle();
    EXPECT_THAT(server_.Pages(), UnorderedElementsAreArray(pages));
    EXPECT_EQ(static_cast<int>(pages.size()), server_.ListedTabs());
  }

  void OpenPage(std::string_view name) {
    ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        browser(), Page(name), WindowOpenDisposition::kNewForegroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  }

  FakeServer server_;

 private:
  NiceMock<sync_sessions::MockSyncSessionsClient> client_;
  sync_sessions::SyncedSessionTracker tracker_{&client_};
  std::unique_ptr<browser_sync::BrowserSyncedWindowDelegatesGetter> windows_;
  std::unique_ptr<LocalSessionEventHandlerImpl> handler_;
};

// Turning sync off for a space takes its open tabs off the server without one
// of them changing, also those it had already, in the window or parked;
// turning it on brings them back.
IN_PROC_BROWSER_TEST_F(SessionSyncBrowserTest, LeavesOutUnsyncedSpaces) {
  SpaceModel& home = features()->space_model();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), Page("home")));
  SpaceModel* work = AddSpace();
  features()->SwitchToSpace(*work);
  OpenPage("work1");
  OpenPage("work2");
  StartSync();
  ExpectPages({"home", "work1", "work2"});

  // The space the window shows.
  work->SetSynced(false);
  ExpectPages({"home"});
  // Nor does what's opened there go up.
  OpenPage("work3");
  // Another change to the space isn't a reason to write.
  work->SetName(u"Office");
  ExpectPages({"home"});
  EXPECT_THAT(server_.ever(), Not(Contains("work3")));

  work->SetSynced(true);
  ExpectPages({"home", "work1", "work2", "work3"});

  // One whose tabs are parked.
  home.SetSynced(false);
  ExpectPages({"work1", "work2", "work3"});
  home.SetSynced(true);
  ExpectPages({"home", "work1", "work2", "work3"});
}

// An empty tab gets its entry, and with it its space, a moment after it shows
// a page, when session sync has asked about it already.
IN_PROC_BROWSER_TEST_F(SessionSyncBrowserTest, WaitsForAnEmptyTabsSpace) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), Page("home")));
  SpaceModel* work = AddSpace();
  work->SetSynced(false);
  features()->SwitchToSpace(*work);
  StartSync();
  ExpectPages({"home"});

  auto open_from_empty_tab = [&](std::string_view name) {
    OpenEmptyTab(browser());
    ASSERT_TRUE(IsEmptyTab(browser()->GetTabStripModel()->GetActiveTab()));
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), Page(name)));
    ASSERT_TRUE(base::test::RunUntil([&] { return !!ShownNode(); }));
  };
  open_from_empty_tab("secret");
  ExpectPages({"home"});
  EXPECT_THAT(server_.ever(), Not(Contains("secret")));

  // In a space that syncs it's only later.
  work->SetSynced(true);
  ExpectPages({"home", "secret"});
  open_from_empty_tab("shared");
  ExpectPages({"home", "secret", "shared"});
}

// An entry that moves to a space that stays here takes its tab off the
// server, and moving it back brings it back.
IN_PROC_BROWSER_TEST_F(SessionSyncBrowserTest, FollowsMovedEntries) {
  SpaceModel& home = features()->space_model();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), Page("home1")));
  OpenPage("home2");
  SpaceModel* work = AddSpace();
  work->SetSynced(false);
  StartSync();
  ExpectPages({"home1", "home2"});

  SidebarNode* node = ShownNode();
  ASSERT_TRUE(node);
  MoveEntryToSpace(browser()->GetProfile(), node, *work);
  ExpectPages({"home1"});
  MoveEntryToSpace(browser()->GetProfile(), node, home);
  ExpectPages({"home1", "home2"});
}

// A favorite that only an unsynced space shows stays here with it.
IN_PROC_BROWSER_TEST_F(SessionSyncBrowserTest, LeavesOutFavoritesOfTheSpace) {
  SpaceModel& home = features()->space_model();
  SpaceModel& favorites = service()->space_list().favorites();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), Page("favorite")));
  ASSERT_TRUE(ShownNode());
  MoveEntry(browser()->GetProfile(), ShownNode(), favorites,
            favorites.pinned_root(), 0);
  ASSERT_TRUE(ShownNode());
  ASSERT_TRUE(favorites.pinned_root()->Contains(ShownNode()));
  StartSync();
  ExpectPages({"favorite"});

  home.SetSynced(false);
  ExpectPages({"favorite"});
  favorites.SetFavoriteSpace(ShownNode(), home.id());
  ExpectPages({});
  home.SetSynced(true);
  ExpectPages({"favorite"});
}

}  // namespace
}  // namespace compass
