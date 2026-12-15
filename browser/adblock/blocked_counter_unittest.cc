// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/adblock/blocked_counter.h"

#include "base/callback_list.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "components/subresource_filter/content/browser/subresource_filter_observer_manager.h"
#include "components/subresource_filter/core/common/load_policy.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/test/mock_navigation_handle.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/test_renderer_host.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass::adblock {
namespace {

using subresource_filter::LoadPolicy;
using subresource_filter::SubresourceFilterObserverManager;

class BlockedCounterTest : public ChromeRenderViewHostTestHarness {
 protected:
  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();
    SubresourceFilterObserverManager::CreateForWebContents(web_contents());
    BlockedCounter::CreateForWebContents(web_contents());
    subscription_ = counter()->RegisterCountChanged(
        base::BindRepeating([](int* changes) { ++*changes; }, &changes_));
    NavigateAndCommit(GURL("https://a.test/"));
  }

  void TearDown() override {
    subscription_ = {};
    ChromeRenderViewHostTestHarness::TearDown();
  }

  BlockedCounter* counter() {
    return BlockedCounter::FromWebContents(web_contents());
  }
  SubresourceFilterObserverManager* manager() {
    return SubresourceFilterObserverManager::FromWebContents(web_contents());
  }

  int changes_ = 0;
  base::CallbackListSubscription subscription_;
};

TEST_F(BlockedCounterTest, SumsTheDocuments) {
  EXPECT_EQ(counter()->count(), 0);
  manager()->NotifyDocumentLoadStatistics(main_rfh(), 3);
  EXPECT_EQ(counter()->count(), 3);

  content::RenderFrameHost* child =
      content::RenderFrameHostTester::For(main_rfh())->AppendChild("child");
  manager()->NotifyDocumentLoadStatistics(child, 2);
  EXPECT_EQ(counter()->count(), 5);

  // A document's statistics are its totals: a second report replaces the
  // first.
  manager()->NotifyDocumentLoadStatistics(main_rfh(), 4);
  EXPECT_EQ(counter()->count(), 6);
  manager()->NotifyDocumentLoadStatistics(main_rfh(), 4);
  EXPECT_EQ(counter()->count(), 6);
}

TEST_F(BlockedCounterTest, CountsBlockedFrames) {
  content::RenderFrameHost* child =
      content::RenderFrameHostTester::For(main_rfh())->AppendChild("child");
  content::MockNavigationHandle handle(GURL("https://ads.test/frame"), child);

  // Dry run's verdict, and frames it lets through, don't count.
  counter()->OnChildFrameNavigationEvaluated(&handle,
                                             LoadPolicy::WOULD_DISALLOW);
  counter()->OnChildFrameNavigationEvaluated(&handle, LoadPolicy::ALLOW);
  EXPECT_EQ(counter()->count(), 0);

  manager()->NotifyChildFrameNavigationEvaluated(&handle, LoadPolicy::DISALLOW);
  EXPECT_EQ(counter()->count(), 1);
}

TEST_F(BlockedCounterTest, NewPageStartsAtZero) {
  manager()->NotifyDocumentLoadStatistics(main_rfh(), 3);
  ASSERT_EQ(counter()->count(), 3);
  const int changes = changes_;

  content::RenderFrameHost* old_main = main_rfh();
  const content::GlobalRenderFrameHostId old_id = old_main->GetGlobalId();
  NavigateAndCommit(GURL("https://b.test/"));
  EXPECT_EQ(counter()->count(), 0);
  EXPECT_EQ(changes_, changes + 1);

  // The old page's late report (it's in the back/forward cache, say) isn't
  // this page's.
  if (content::RenderFrameHost* old = content::RenderFrameHost::FromID(old_id);
      old && old != main_rfh()) {
    manager()->NotifyDocumentLoadStatistics(old, 7);
    EXPECT_EQ(counter()->count(), 0);
  }
  manager()->NotifyDocumentLoadStatistics(main_rfh(), 1);
  EXPECT_EQ(counter()->count(), 1);
}

}  // namespace
}  // namespace compass::adblock
