// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_RENDERER_WEBKIT_RENDERER_HOOKS_H_
#define COMPASS_MEDIA_WEBKIT_RENDERER_WEBKIT_RENDERER_HOOKS_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/functional/function_ref.h"
#include "compass/media/webkit/public/mojom/webkit_player.mojom-forward.h"
#include "media/base/key_system_info.h"
#include "mojo/public/cpp/bindings/generic_pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"

class GURL;

namespace base {
class UnguessableToken;
}

namespace media {
class CdmFactory;
class RendererFactorySelector;
}  // namespace media

// The WebKit player's hooks in the renderer (docs/design/webkit-player.md).
// `bind_interface` binds a receiver through the frame's browser interface
// broker.
namespace compass::webkit {

using BindInterfaceCallback =
    base::RepeatingCallback<void(mojo::GenericPendingReceiver)>;

// Called by content/renderer/media/media_factory.cc
// (patches/content-renderer-media-media_factory.cc.patch) for each media
// player: adds the WebKit renderer factory, which the pipeline picks for
// players whose CDM is FairPlay's (or, with the development feature, for
// every MSE player), and makes this process's MediaSources keep a relay
// once it shows a WebKit player site. With `safari_page` (IsSafariPage() for
// the player's frame), HLS given as the element's src plays in WebKit too.
void AddRendererFactory(media::RendererFactorySelector* selector,
                        const GURL& url,
                        bool safari_page,
                        BindInterfaceCallback bind_interface);

// Called by media_factory.cc for the frame's CDM factory: adds FairPlay's.
std::unique_ptr<media::CdmFactory> WrapCdmFactory(
    std::unique_ptr<media::CdmFactory> factory,
    BindInterfaceCallback bind_interface);

// Called by ChromeContentRendererClient::GetSupportedKeySystems()
// (patches/chrome-renderer-chrome_content_renderer_client.cc.patch). macOS:
// on WebKit player sites, com.apple.fps is added and Widevine taken out (as
// in Safari; Apple's player takes Widevine whenever it's there). Windows:
// the key systems stay as they are, also on a page that presents as Edge
// (`edge_page`, IsEdgePage(), unused: Edge has Widevine too), and whether
// PlayReady is offered is noted (docs/design/present-as-edge.md).
// `bind_interface` is used before this returns.
media::GetSupportedKeySystemsCB WrapKeySystemsCallback(
    media::GetSupportedKeySystemsCB callback,
    base::FunctionRef<void(mojo::GenericPendingReceiver)> bind_interface,
    bool edge_page);

// The document's WebKitPlayerFactory: the frame's own interface on macOS,
// through ProtectedVideoHost on Windows (the Widevine helper's).
mojo::PendingRemote<mojom::WebKitPlayerFactory> BindPlayerFactory(
    const BindInterfaceCallback& bind_interface);

// Windows: whether this process was told PlayReady is offered (it has
// hardware DRM to give).
bool IsPlayReadyUsable();

// Whether a site whose Widevine fails is worth moving to the protected video
// sites: FairPlay on macOS; PlayReady on this Windows machine, or the
// Widevine helper.
bool CanMoveAfterWidevineFailure();

// The CDMs WebKitCdmFactory made, by id.
void RegisterFairPlayCdm(const base::UnguessableToken& cdm_id);
bool IsFairPlayCdm(const base::UnguessableToken& cdm_id);

// From then on, every MediaSource made in this process keeps a
// WebKitMseRelay (the process shows a WebKit player site).
void InstallRelays();

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_RENDERER_WEBKIT_RENDERER_HOOKS_H_
