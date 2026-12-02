// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_BROWSER_WEBKIT_PLAYER_FACTORY_IMPL_H_
#define COMPASS_MEDIA_WEBKIT_BROWSER_WEBKIT_PLAYER_FACTORY_IMPL_H_

#include <map>
#include <memory>

#include "base/memory/self_deleting.h"
#include "base/unguessable_token.h"
#include "compass/media/webkit/public/mojom/webkit_player.mojom.h"
#include "content/public/browser/document_service.h"

namespace content {
class RenderFrameHost;
}

namespace compass::webkit {

class WebKitCdm;
class WebKitPlayerImpl;

// compass.mojom.WebKitPlayerFactory for one connection from a document
// (docs/design/webkit-player.md). Owns the players made through it (the
// document owns its FairPlay CDMs), and tells the GPU process which
// CoreAnimation context to show for each player's video hole.
class WebKitPlayerFactoryImpl
    : public content::DocumentService<mojom::WebKitPlayerFactory> {
 public:
  // Bound by chrome_browser_interface_binders.cc
  // (patches/chrome-browser-chrome_browser_interface_binders.cc.patch).
  static void Create(content::RenderFrameHost* render_frame_host,
                     mojo::PendingReceiver<mojom::WebKitPlayerFactory> receiver);

  // Whether `render_frame_host`'s protected video plays in the WebKit
  // player: FairPlay is on and its top-level page is a WebKit player site.
  static bool IsWebKitPlayerSiteFor(
      content::RenderFrameHost* render_frame_host);

  // Through base::MakeSelfDeleting() (Create()).
  WebKitPlayerFactoryImpl(
      content::RenderFrameHost& render_frame_host,
      mojo::PendingReceiver<mojom::WebKitPlayerFactory> receiver,
      base::SelfDeletingPassKey key);

  WebKitPlayerFactoryImpl(const WebKitPlayerFactoryImpl&) = delete;
  WebKitPlayerFactoryImpl& operator=(const WebKitPlayerFactoryImpl&) = delete;

  // mojom::WebKitPlayerFactory:
  void CreatePlayer(mojo::PendingReceiver<mojom::WebKitPlayer> player,
                    mojo::PendingRemote<mojom::WebKitPlayerClient> client,
                    const std::optional<base::UnguessableToken>& cdm_id,
                    bool for_url,
                    CreatePlayerCallback callback) override;
  void IsWebKitPlayerSite(IsWebKitPlayerSiteCallback callback) override;
  void CreateCdm(CreateCdmCallback callback) override;
  void OnWidevineFailure(mojom::WidevineFailure failure) override;

 private:
  ~WebKitPlayerFactoryImpl() override;

  void OnPlayerGone(int id);

  int next_id_ = 0;
  std::map<int, std::unique_ptr<WebKitPlayerImpl>> players_;
};

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_BROWSER_WEBKIT_PLAYER_FACTORY_IMPL_H_
