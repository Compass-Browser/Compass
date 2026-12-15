// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_ADBLOCK_BLOCKED_COUNTER_H_
#define COMPASS_BROWSER_ADBLOCK_BLOCKED_COUNTER_H_

#include <map>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/scoped_observation.h"
#include "components/subresource_filter/content/browser/subresource_filter_observer.h"
#include "components/subresource_filter/content/browser/subresource_filter_observer_manager.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "third_party/blink/public/common/tokens/tokens.h"

namespace compass::adblock {

// How much the ad blocker blocked on a tab's current page, for Compass
// Shield (docs/design/ad-blocker.md, "Compass Shield"): the subresource loads
// each of the page's documents had disallowed when it finished loading, plus
// the child frames whose navigation was blocked. Starts again at 0 for each
// new primary page. Created with the tab's first navigation the ad blocker
// sees (MaybeAddPageActivationThrottle()).
class BlockedCounter : public content::WebContentsUserData<BlockedCounter>,
                       public content::WebContentsObserver,
                       public subresource_filter::SubresourceFilterObserver {
 public:
  BlockedCounter(const BlockedCounter&) = delete;
  BlockedCounter& operator=(const BlockedCounter&) = delete;
  ~BlockedCounter() override;

  // What was blocked on the primary page so far.
  int count() const { return count_; }

  // Runs whenever count() changes, a new page's 0 included.
  base::CallbackListSubscription RegisterCountChanged(
      base::RepeatingClosure callback);

  // subresource_filter::SubresourceFilterObserver:
  void OnSubresourceFilterGoingAway() override;
  void OnChildFrameNavigationEvaluated(
      content::NavigationHandle* navigation_handle,
      subresource_filter::LoadPolicy load_policy) override;
  void OnDocumentLoadStatistics(content::RenderFrameHost* render_frame_host,
                                int num_loads_disallowed) override;

  // content::WebContentsObserver:
  void PrimaryPageChanged(content::Page& page) override;

 private:
  friend class content::WebContentsUserData<BlockedCounter>;

  explicit BlockedCounter(content::WebContents* contents);

  // Whether |frame| is in the primary page (a fenced frame in it included).
  static bool IsInPrimaryPage(content::RenderFrameHost* frame);
  void SetCount(int count);

  // Each document's last statistics, by document: a document's are its
  // totals, so a second report replaces the first.
  std::map<blink::DocumentToken, int> documents_;
  int count_ = 0;
  base::RepeatingClosureList callbacks_;
  base::ScopedObservation<subresource_filter::SubresourceFilterObserverManager,
                          subresource_filter::SubresourceFilterObserver>
      observation_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace compass::adblock

#endif  // COMPASS_BROWSER_ADBLOCK_BLOCKED_COUNTER_H_
