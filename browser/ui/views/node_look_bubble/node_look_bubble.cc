// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/node_look_bubble/node_look_bubble.h"

#include <memory>

#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/uuid.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/bubble/webui_bubble_dialog_view.h"
#include "chrome/browser/ui/webui/top_chrome/webui_contents_wrapper.h"
#include "chrome/grit/generated_resources.h"
#include "compass/browser/ui/views/compass_bubble.h"
#include "compass/browser/ui/webui/node_look/node_look_ui.h"
#include "ui/gfx/geometry/rect.h"

namespace compass {

namespace {

base::WeakPtr<WebUIBubbleDialogView>& OpenBubble() {
  static base::NoDestructor<base::WeakPtr<WebUIBubbleDialogView>> bubble;
  return *bubble;
}

}  // namespace

void ShowNodeLookBubble(BrowserWindowInterface* browser,
                        const base::Uuid& node_id,
                        const gfx::Rect& anchor) {
  CloseCompassBubble(OpenBubble());
  OpenBubble() = ShowCompassBubble(
      browser,
      std::make_unique<WebUIContentsWrapperT<CompassNodeLookUI>>(
          NodeLookUrl(node_id), browser->GetProfile(),
          IDS_TASK_MANAGER_TOOL_PREFIX,
          // The page's Esc goes back from the pickers first.
          /*esc_closes_ui=*/false),
      anchor);
}

content::WebContents* GetNodeLookContentsForTesting() {
  return GetCompassBubbleContents(OpenBubble());
}

}  // namespace compass
