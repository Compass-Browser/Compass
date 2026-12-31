// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_RENDERER_WEBKIT_CDM_FACTORY_H_
#define COMPASS_MEDIA_WEBKIT_RENDERER_WEBKIT_CDM_FACTORY_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "compass/media/webkit/public/mojom/webkit_player.mojom-forward.h"
#include "media/base/cdm_factory.h"
#include "mojo/public/cpp/bindings/generic_pending_receiver.h"

namespace compass::webkit {

class WidevineFrame;

// The frame's CDM factory, with com.apple.fps added: a media::MojoCdm for a
// WebKitCdm in the browser (docs/design/webkit-player.md, "Keys: a proxy
// CDM"). Other key systems go to the factory it wraps.
class WebKitCdmFactory : public media::CdmFactory {
 public:
  using BindInterfaceCallback =
      base::RepeatingCallback<void(mojo::GenericPendingReceiver)>;

  WebKitCdmFactory(std::unique_ptr<media::CdmFactory> other,
                   BindInterfaceCallback bind_interface);
  WebKitCdmFactory(const WebKitCdmFactory&) = delete;
  WebKitCdmFactory& operator=(const WebKitCdmFactory&) = delete;
  ~WebKitCdmFactory() override;

  // media::CdmFactory:
  void Create(const media::CdmConfig& cdm_config,
              const media::SessionMessageCB& session_message_cb,
              const media::SessionClosedCB& session_closed_cb,
              const media::SessionKeysChangeCB& session_keys_change_cb,
              const media::SessionExpirationUpdateCB&
                  session_expiration_update_cb,
              media::CdmCreatedCB cdm_created_cb) override;

 private:
  // How long a failure waits for the page's first SourceBuffer, which says
  // whether the Widevine helper can play it: a page can ask for a licence
  // before it has one.
  static constexpr base::TimeDelta kWaitForMedia = base::Seconds(2);

  void OnWidevineFailure(mojom::WidevineFailure failure);

  // Makes the CDM in `other_`, watched for failures if it's Widevine's and
  // there's somewhere else to play (WidevineWatch).
  void CreateOther(const media::CdmConfig& cdm_config,
                   const media::SessionMessageCB& session_message_cb,
                   const media::SessionClosedCB& session_closed_cb,
                   const media::SessionKeysChangeCB& session_keys_change_cb,
                   const media::SessionExpirationUpdateCB&
                       session_expiration_update_cb,
                   media::CdmCreatedCB cdm_created_cb);

  const std::unique_ptr<media::CdmFactory> other_;
  const BindInterfaceCallback bind_interface_;
  // The frame's Widevine failures, across its CDMs (widevine_watch.h).
  scoped_refptr<WidevineFrame> widevine_frame_;

  base::WeakPtrFactory<WebKitCdmFactory> weak_factory_{this};
};

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_RENDERER_WEBKIT_CDM_FACTORY_H_
