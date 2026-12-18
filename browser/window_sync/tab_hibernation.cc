// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "base/check.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/tab_hibernation_hooks.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace compass {

namespace {

// Whether |node| is a favorite, or in its space's Pinned (a pane of a pinned
// split too).
bool IsPinnedOrFavorite(SpaceList& spaces, const SidebarNode& node) {
  if (spaces.favorites().Contains(&node)) {
    return true;
  }
  SpaceModel* model = spaces.FindSpaceOf(&node);
  return model && model->pinned_root()->Contains(&node);
}

}  // namespace

bool ShouldKeepTabActive(content::WebContents* contents) {
  if (!contents) {
    return false;
  }
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  if (!tab) {
    return false;
  }
  SpaceService* service = SpaceService::GetIfExists(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
  if (!service) {
    return false;
  }
  const SidebarNode* node = service->registry().GetNode(tab);
  if (!node) {
    return false;
  }
  if (node->keep_active()) {
    return true;
  }
  PrefService* local_state = g_browser_process->local_state();
  return local_state && local_state->GetBoolean(kKeepPinnedTabsActive) &&
         IsPinnedOrFavorite(service->space_list(), *node);
}

}  // namespace compass
