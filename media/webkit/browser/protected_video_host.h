// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_BROWSER_PROTECTED_VIDEO_HOST_H_
#define COMPASS_MEDIA_WEBKIT_BROWSER_PROTECTED_VIDEO_HOST_H_

#include "compass/media/webkit/public/mojom/webkit_player.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"

namespace content {
class RenderFrameHost;
}

namespace compass::webkit {

// compass.mojom.ProtectedVideoHost for a document: moves its top-level site
// to the protected video sites after a Widevine failure, reloads the tab and
// shows the pill (NotifySiteMovedToWebKit()). Bound by
// chrome_browser_interface_binders.cc on macOS and Windows
// (patches/chrome-browser-chrome_browser_interface_binders.cc.patch) while
// IsProtectedVideoSitesAvailable().
void BindProtectedVideoHost(
    content::RenderFrameHost* render_frame_host,
    mojo::PendingReceiver<mojom::ProtectedVideoHost> receiver);

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_BROWSER_PROTECTED_VIDEO_HOST_H_
