// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/pin_tab.h"

#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "compass/browser/sidebar/pin_toggle.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"

namespace compass {

bool TogglePinActiveEntry(BrowserWindowInterface* browser) {
  WindowFeatures* features = browser ? WindowFeatures::From(browser) : nullptr;
  if (!features || features->is_parking_window() || features->is_switching() ||
      !features->has_tab_strip_bridge()) {
    return false;
  }
  const tabs::TabInterface* tab = browser->GetTabStripModel()->GetActiveTab();
  SidebarNode* node =
      tab ? features->tab_strip_bridge().GetShownNode(tab) : nullptr;
  return TogglePinned(features->space_model(), node);
}

}  // namespace compass
