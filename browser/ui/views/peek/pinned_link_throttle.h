// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_PEEK_PINNED_LINK_THROTTLE_H_
#define COMPASS_BROWSER_UI_VIEWS_PEEK_PINNED_LINK_THROTTLE_H_

#include "content/public/browser/navigation_throttle.h"

namespace compass {

// "Keep pinned tabs on their site" (prefs::kPinnedLinksInNewTab, #39): a
// click on a link from a pinned tab's or favorite's own site to another site
// opens a new tab, and the pinned one stays where it is. Scripts, forms and
// redirects still navigate it, and so does everything once it's away from its
// site, so signing in elsewhere and coming back works. See
// docs/design/peek.md, "Links to other sites".
class PinnedLinkThrottle : public content::NavigationThrottle {
 public:
  static void MaybeCreateAndAdd(content::NavigationThrottleRegistry& registry);

  explicit PinnedLinkThrottle(content::NavigationThrottleRegistry& registry);
  ~PinnedLinkThrottle() override;

  // content::NavigationThrottle:
  ThrottleCheckResult WillStartRequest() override;
  const char* GetNameForLogging() override;
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_PEEK_PINNED_LINK_THROTTLE_H_
