// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_TWO_PROFILE_TEST_H_
#define COMPASS_BROWSER_WINDOW_SYNC_TWO_PROFILE_TEST_H_

#include <memory>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/test/compass_browser_window_test.h"

class BrowserWindowInterface;
class TabStripModel;
class TestingProfile;

namespace compass {

class SpaceList;
class SpaceModel;

// Hosts of the pages in |strip|, left to right.
std::vector<std::string> Hosts(TabStripModel* strip);

// Unit tests with a second profile, "other", without a window and not in the
// switcher until ListOther(). Parking windows and windows a switch opens are
// test windows. The clock is mock time.
class TwoProfileTest : public CompassBrowserWindowTest {
 public:
  TwoProfileTest();
  ~TwoProfileTest() override;

  void SetUp() override;
  void TearDown() override;

 protected:
  // Opens tabs so the strip reads |hosts|, left to right.
  void OpenTabs(BrowserWindowInterface* window,
                const std::vector<std::string>& hosts);

  // Runs pending tasks and Browser's coalesced UI updates.
  void Settle();

  SpaceList& list();
  SpaceList& other_list();
  BrowserWindowInterface* parking();
  SpaceDirectory& directory() { return *SpaceDirectory::Get(); }
  // The other profile has no window: it's listed once asked.
  void ListOther();
  // The last window a swap opened, or null.
  BrowserWindowInterface* swapped();
  std::vector<SpaceModel*> Spaces();

  raw_ptr<TestingProfile> other_profile_ = nullptr;
  raw_ptr<SpaceModel> other_home_ = nullptr;
  std::vector<std::unique_ptr<BrowserWindowInterface>> windows_;
};

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_TWO_PROFILE_TEST_H_
