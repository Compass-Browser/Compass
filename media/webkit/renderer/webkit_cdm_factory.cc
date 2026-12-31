// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/renderer/webkit_cdm_factory.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "compass/media/webkit/public/mojom/webkit_player.mojom.h"
#include "compass/media/webkit/renderer/webkit_mse_relay.h"
#include "compass/media/webkit/renderer/webkit_renderer_hooks.h"
#include "compass/media/webkit/renderer/widevine_watch.h"
#include "media/base/cdm_config.h"
#include "media/mojo/clients/mojo_cdm.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace compass::webkit {
namespace {

void OnCdmCreated(
    std::unique_ptr<mojo::Remote<mojom::WebKitPlayerFactory>> factory,
    const media::CdmConfig& cdm_config,
    const media::SessionMessageCB& session_message_cb,
    const media::SessionClosedCB& session_closed_cb,
    const media::SessionKeysChangeCB& session_keys_change_cb,
    const media::SessionExpirationUpdateCB& session_expiration_update_cb,
    base::OnceCallback<void(media::CdmCreatedCB)> otherwise,
    media::CdmCreatedCB cdm_created_cb,
    mojo::PendingRemote<media::mojom::ContentDecryptionModule> cdm,
    media::mojom::CdmContextPtr cdm_context) {
  if (!cdm || !cdm_context) {
    std::move(otherwise).Run(std::move(cdm_created_cb));
    return;
  }
  // Its players need the WebKit renderer (media::CdmRequiresEmbedderRenderer).
  RegisterFairPlayCdm(cdm_context->cdm_id);
  std::move(cdm_created_cb)
      .Run(base::MakeRefCounted<media::MojoCdm>(
               mojo::Remote<media::mojom::ContentDecryptionModule>(
                   std::move(cdm)),
               std::move(cdm_context), cdm_config, session_message_cb,
               session_closed_cb, session_keys_change_cb,
               session_expiration_update_cb),
           media::CreateCdmStatus::kSuccess);
}

// Tells the browser a DRM session's CDM is being made (analytics counts it).
void ReportProtectedMedia(const BindInterfaceCallback& bind_interface) {
  mojo::Remote<mojom::ProtectedVideoHost> host;
  bind_interface.Run(host.BindNewPipeAndPassReceiver());
  // The message goes before the pipe closes.
  host->OnProtectedMediaStarted();
}

// Tells the browser, which moves the site to the protected video sites.
void ReportWidevineFailure(const BindInterfaceCallback& bind_interface,
                           mojom::WidevineFailure failure) {
  mojo::Remote<mojom::ProtectedVideoHost> host;
  bind_interface.Run(host.BindNewPipeAndPassReceiver());
  // The message goes before the pipe closes.
  host->OnWidevineFailure(failure,
                          IsPresentAsEdgeEnabled() && IsPlayReadyUsable(),
                          WebKitMseRelay::MediaSeen());
}

}  // namespace

WebKitCdmFactory::WebKitCdmFactory(std::unique_ptr<media::CdmFactory> other,
                                   BindInterfaceCallback bind_interface)
    : other_(std::move(other)), bind_interface_(std::move(bind_interface)) {}

WebKitCdmFactory::~WebKitCdmFactory() = default;

void WebKitCdmFactory::Create(
    const media::CdmConfig& cdm_config,
    const media::SessionMessageCB& session_message_cb,
    const media::SessionClosedCB& session_closed_cb,
    const media::SessionKeysChangeCB& session_keys_change_cb,
    const media::SessionExpirationUpdateCB& session_expiration_update_cb,
    media::CdmCreatedCB cdm_created_cb) {
  if (cdm_config.key_system != "org.w3.clearkey") {
    ReportProtectedMedia(bind_interface_);
  }
  const bool helper = IsWidevineHelperEnabled() &&
                      IsWidevineKeySystem(cdm_config.key_system);
  const bool fairplay =
      IsFairPlayEnabled() && cdm_config.key_system == kFairPlayKeySystem;
  if (!helper && !fairplay) {
    CreateOther(cdm_config, session_message_cb, session_closed_cb,
                session_keys_change_cb, session_expiration_update_cb,
                std::move(cdm_created_cb));
    return;
  }
  // The browser has none to make for a site that isn't the helper's: then
  // Compass's own Widevine, watched, plays it.
  auto otherwise =
      helper ? base::BindOnce(&WebKitCdmFactory::CreateOther,
                              weak_factory_.GetWeakPtr(), cdm_config,
                              session_message_cb, session_closed_cb,
                              session_keys_change_cb,
                              session_expiration_update_cb)
             : base::BindOnce([](media::CdmCreatedCB cdm_created_cb) {
                 std::move(cdm_created_cb)
                     .Run(nullptr, media::CreateCdmStatus::kUnknownError);
               });
  auto factory = std::make_unique<mojo::Remote<mojom::WebKitPlayerFactory>>(
      BindPlayerFactory(bind_interface_));
  mojom::WebKitPlayerFactory* factory_ptr = factory->get();
  // The callback keeps the factory's pipe alive until the reply; if the pipe
  // closes first, there's no CDM.
  factory_ptr->CreateCdm(mojo::WrapCallbackWithDefaultInvokeIfNotRun(
      base::BindOnce(&OnCdmCreated, std::move(factory), cdm_config,
                     session_message_cb, session_closed_cb,
                     session_keys_change_cb, session_expiration_update_cb,
                     std::move(otherwise), std::move(cdm_created_cb)),
      mojo::NullRemote(), nullptr));
}

void WebKitCdmFactory::OnWidevineFailure(mojom::WidevineFailure failure) {
  base::OnceClosure report = base::BindOnce(
      [](base::WeakPtr<WebKitCdmFactory> self, mojom::WidevineFailure failure) {
        if (self) {
          ReportWidevineFailure(self->bind_interface_, failure);
        }
      },
      weak_factory_.GetWeakPtr(), failure);
  if (IsWidevineHelperEnabled() &&
      WebKitMseRelay::MediaSeen() == mojom::ProtectedMedia::kUnknown) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, std::move(report), kWaitForMedia);
    return;
  }
  std::move(report).Run();
}

void WebKitCdmFactory::CreateOther(
    const media::CdmConfig& cdm_config,
    const media::SessionMessageCB& session_message_cb,
    const media::SessionClosedCB& session_closed_cb,
    const media::SessionKeysChangeCB& session_keys_change_cb,
    const media::SessionExpirationUpdateCB& session_expiration_update_cb,
    media::CdmCreatedCB cdm_created_cb) {
  if (!IsWidevineKeySystem(cdm_config.key_system) ||
      !CanMoveAfterWidevineFailure()) {
    other_->Create(cdm_config, session_message_cb, session_closed_cb,
                   session_keys_change_cb, session_expiration_update_cb,
                   std::move(cdm_created_cb));
    return;
  }
  // A failing session moves the site to the protected video sites, which
  // present as Safari with FairPlay on macOS (docs/design/webkit-player.md,
  // "Which videos") and as Edge with PlayReady on Windows
  // (docs/design/present-as-edge.md), or play in the Widevine helper there
  // (docs/design/widevine-helper.md).
  if (!widevine_frame_) {
    widevine_frame_ = base::MakeRefCounted<WidevineFrame>(
        base::BindOnce(&WebKitCdmFactory::OnWidevineFailure,
                       weak_factory_.GetWeakPtr()));
  }
  auto watch = base::MakeRefCounted<WidevineWatch>(widevine_frame_);
  other_->Create(cdm_config, watch->WatchMessages(session_message_cb),
                 watch->WatchClosed(session_closed_cb),
                 watch->WatchKeys(session_keys_change_cb),
                 session_expiration_update_cb,
                 watch->WrapCreated(std::move(cdm_created_cb)));
}

}  // namespace compass::webkit
