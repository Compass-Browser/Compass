// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_TAB_HIBERNATION_HOOKS_H_
#define COMPASS_BROWSER_WINDOW_SYNC_TAB_HIBERNATION_HOOKS_H_

namespace content {
class WebContents;
}  // namespace content

// What upstream's Memory Saver asks Compass (docs/design/sidebar.md,
// "Hibernating"). Declarations and pref names only, so
// //chrome/browser/performance_manager doesn't depend on the sidebar;
// //compass/browser/window_sync, linked into the browser, defines the
// function (tab_hibernation.cc).
namespace compass {

// Local State: minutes a tab stays hidden before Memory Saver hibernates it,
// or 0 for upstream's own timing ("Automatically"). Read by upstream's
// UserPerformanceTuningManager
// (patches/chrome-browser-performance_manager-user_tuning-user_performance_tuning_manager.cc.patch).
inline constexpr char kHibernateAfterMinutes[] =
    "compass.tabs.hibernate_after_minutes";
// The longest delay settings take: a day.
inline constexpr int kMaxHibernateAfterMinutes = 24 * 60;

// Local State: pinned tabs and favorites never hibernate on their own.
inline constexpr char kKeepPinnedTabsActive[] =
    "compass.tabs.keep_pinned_active";

// Whether |contents| must not be discarded on its own (Memory Saver, or
// memory pressure): its sidebar entry is kept active (SidebarNode::
// keep_active()), or it's pinned or a favorite with kKeepPinnedTabsActive
// on. Asked by DiscardEligibilityPolicy
// (patches/chrome-browser-performance_manager-policies-discard_eligibility_policy.cc.patch).
// Hibernate Tab, the user's own discard, doesn't ask.
bool ShouldKeepTabActive(content::WebContents* contents);

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_TAB_HIBERNATION_HOOKS_H_
