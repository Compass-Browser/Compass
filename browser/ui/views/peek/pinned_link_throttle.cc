// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/peek/pinned_link_throttle.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/frame_tree_node_id.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/web_contents.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace compass {

namespace {

// mail.google.com and docs.google.com are one site, as for the favorites'
// "Now on" (Node.off_saved_site).
bool IsSameSite(const GURL& a, const GURL& b) {
  return net::registry_controlled_domains::SameDomainOrHost(
      a, b, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
}

// Whether |url|, a link clicked in |contents|, leaves the site of the pinned
// tab or favorite that |contents| is.
bool LeavesPinnedSite(content::WebContents* contents, const GURL& url) {
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  BrowserWindowInterface* browser =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (!browser || browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !browser->GetProfile()->GetPrefs()->GetBoolean(
          prefs::kPinnedLinksInNewTab)) {
    return false;
  }
  WindowFeatures* features = WindowFeatures::From(browser);
  if (!features || features->is_parking_window() || features->is_switching()) {
    return false;
  }
  TabStripBridge& bridge = features->tab_strip_bridge();
  const SidebarNode* node = bridge.GetNode(tab);
  if (!node || !bridge.IsPinned(node)) {
    return false;
  }
  const GURL& home = node->saved_url();
  return home.SchemeIsHTTPOrHTTPS() &&
         IsSameSite(home, contents->GetLastCommittedURL()) &&
         !IsSameSite(home, url);
}

void OpenInNewTab(base::WeakPtr<content::WebContents> contents,
                  content::OpenURLParams params) {
  if (contents) {
    contents->OpenURL(params, /*navigation_handle_callback=*/{});
  }
}

}  // namespace

// static
void PinnedLinkThrottle::MaybeCreateAndAdd(
    content::NavigationThrottleRegistry& registry) {
  content::NavigationHandle& handle = registry.GetNavigationHandle();
  if (!handle.IsInPrimaryMainFrame() || !handle.WasInitiatedByLinkClick() ||
      !handle.HasUserGesture() || handle.IsFormSubmission() ||
      handle.IsPost() || !handle.GetURL().SchemeIsHTTPOrHTTPS() ||
      !LeavesPinnedSite(handle.GetWebContents(), handle.GetURL())) {
    return;
  }
  registry.AddThrottle(std::make_unique<PinnedLinkThrottle>(registry));
}

PinnedLinkThrottle::PinnedLinkThrottle(
    content::NavigationThrottleRegistry& registry)
    : content::NavigationThrottle(registry) {}

PinnedLinkThrottle::~PinnedLinkThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult
PinnedLinkThrottle::WillStartRequest() {
  content::OpenURLParams params =
      content::OpenURLParams::FromNavigationHandle(navigation_handle());
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  params.frame_tree_node_id = content::FrameTreeNodeId();
  // Not now: the navigation is still being started.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&OpenInNewTab,
                     navigation_handle()->GetWebContents()->GetWeakPtr(),
                     std::move(params)));
  return CANCEL_AND_IGNORE;
}

const char* PinnedLinkThrottle::GetNameForLogging() {
  return "PinnedLinkThrottle";
}

}  // namespace compass
