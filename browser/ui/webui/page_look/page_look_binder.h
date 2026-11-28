// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_PAGE_LOOK_PAGE_LOOK_BINDER_H_
#define COMPASS_BROWSER_UI_WEBUI_PAGE_LOOK_PAGE_LOOK_BINDER_H_

#include "compass/browser/ui/webui/page_look/page_look.mojom-forward.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"

namespace content {
class RenderFrameHost;
}  // namespace content

namespace compass {

// Binds the page look's handler for a chrome://downloads or
// chrome://extensions document (page_look.h), and refuses any other frame.
// Added to the WebUI frame binders (compass_web_ui_registry.h).
void BindPageLookHandler(
    content::RenderFrameHost* render_frame_host,
    mojo::PendingReceiver<mojom::PageLookHandler> receiver);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_WEBUI_PAGE_LOOK_PAGE_LOOK_BINDER_H_
