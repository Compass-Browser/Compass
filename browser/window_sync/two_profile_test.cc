// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/two_profile_test.h"

#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/testing_profile.h"
#include "chrome/test/base/testing_profile_manager.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/startup_space.h"
#include "compass/browser/window_sync/window_features.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/mojom/window_show_state.mojom.h"
#include "ui/gfx/geometry/rect.h"
#include "url/gurl.h"

namespace compass {

std::vector<std::string> Hosts(TabStripModel* strip) {
  std::vector<std::string> hosts;
  for (int i = 0; i < strip->count(); ++i) {
    hosts.push_back(
        std::string(strip->GetWebContentsAt(i)->GetLastCommittedURL().host()));
  }
  return hosts;
}

TwoProfileTest::TwoProfileTest()
    : CompassBrowserWindowTest(
          base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

TwoProfileTest::~TwoProfileTest() = default;

void TwoProfileTest::SetUp() {
  // The tests switch spaces themselves.
  SetShowFirstSpaceAtStartupForTesting(false);
  CompassBrowserWindowTest::SetUp();
  other_profile_ = profile_manager()->CreateTestingProfile("other");
  // Test windows can't be created the production way.
  for (Profile* p : std::vector<Profile*>{profile(), other_profile_.get()}) {
    SpaceService::Get(p)->SetParkingWindowFactoryForTesting(
        base::BindLambdaForTesting([this](Profile* profile) {
          windows_.push_back(CreateBrowser(profile,
                                           BrowserWindowInterface::TYPE_POPUP,
                                           /*hosted_app=*/false));
          return windows_.back().get();
        }));
  }
  SetSwapWindowFactoryForTesting(base::BindLambdaForTesting(
      [this](Profile* profile, const gfx::Rect& bounds,
             ui::mojom::WindowShowState show_state) {
        windows_.push_back(CreateBrowser(profile,
                                         BrowserWindowInterface::TYPE_NORMAL,
                                         /*hosted_app=*/false));
        return windows_.back().get();
      }));
  // The directory lists the profiles in a posted task.
  Settle();
  other_home_ = &other_list().active_space();
}

void TwoProfileTest::TearDown() {
  SetSwapWindowFactoryForTesting({});
  for (auto& window : windows_) {
    window->GetTabStripModel()->CloseAllTabs();
  }
  windows_.clear();
  CompassBrowserWindowTest::TearDown();
}

void TwoProfileTest::OpenTabs(BrowserWindowInterface* window,
                              const std::vector<std::string>& hosts) {
  // AddTab() inserts at the front and activates.
  for (auto it = hosts.rbegin(); it != hosts.rend(); ++it) {
    AddTab(window, GURL("https://" + *it + "/"));
  }
  Settle();
}

void TwoProfileTest::Settle() {
  task_environment()->FastForwardBy(base::Seconds(1));
}

SpaceList& TwoProfileTest::list() {
  return SpaceService::Get(profile())->space_list();
}

SpaceList& TwoProfileTest::other_list() {
  return SpaceService::Get(other_profile_)->space_list();
}

BrowserWindowInterface* TwoProfileTest::parking() {
  return SpaceService::Get(profile())->parking_window();
}

void TwoProfileTest::ListOther() {
  directory().List(other_profile_);
  Settle();
}

BrowserWindowInterface* TwoProfileTest::swapped() {
  for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
    if ((*it)->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
      return it->get();
    }
  }
  return nullptr;
}

std::vector<SpaceModel*> TwoProfileTest::Spaces() {
  std::vector<SpaceModel*> spaces;
  for (const SpaceDirectory::Entry& entry : directory().GetSpaces()) {
    spaces.push_back(entry.space);
  }
  return spaces;
}

}  // namespace compass
