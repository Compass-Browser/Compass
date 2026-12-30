// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/renderer/webkit_renderer_hooks.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
#include <set>
#include <string>

#include "base/containers/flat_set.h"

#include "base/functional/bind.h"
#include "base/memory/ref_counted.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/synchronization/lock.h"
#include "base/unguessable_token.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "compass/media/webkit/public/mojom/webkit_player.mojom.h"
#include "compass/media/webkit/renderer/fairplay_key_system_info.h"
#include "compass/media/webkit/renderer/webkit_cdm_factory.h"
#include "compass/media/webkit/renderer/webkit_mse_relay.h"
#include "compass/media/webkit/renderer/webkit_renderer.h"
#include "compass/media/webkit/renderer/webkit_url_demuxer.h"
#include "media/base/cdm_context.h"
#include "media/base/renderer_factory_selector.h"
#include "media/filters/chunk_demuxer.h"
#include "media/filters/demuxer_manager.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace compass::webkit {

namespace {

std::unique_ptr<media::ChunkDemuxerObserver> CreateRelay() {
  if (IsWidevineHelperEnabled()) {
    return WebKitMseRelay::CreateUntilAnswered();
  }
  return std::make_unique<WebKitMseRelay>();
}

// FairPlay HLS given as a media element's src on a WebKit player site (a
// page that presents as Safari, AddRendererFactory()): WebKit plays it
// itself (WebKitUrlDemuxer) instead of Chromium's HLS demuxer, which can't
// decrypt it. The browser checks the site again (and the setting) when the
// player is made.
std::unique_ptr<media::Demuxer> CreateUrlDemuxer(
    BindInterfaceCallback bind_interface,
    const GURL& url,
    const url::Origin& origin,
    media::Demuxer::EncryptedMediaInitDataCB encrypted_media_init_data_cb,
    media::Demuxer::MediaTracksUpdatedCB media_tracks_updated_cb) {
  if (!IsFairPlayEnabled()) {
    return nullptr;
  }
  return std::make_unique<WebKitUrlDemuxer>(
      url, BindPlayerFactory(bind_interface), std::move(encrypted_media_init_data_cb),
      std::move(media_tracks_updated_cb));
}

base::Lock& FairPlayCdmsLock() {
  static base::NoDestructor<base::Lock> lock;
  return *lock;
}

std::set<base::UnguessableToken>& FairPlayCdms() {
  static base::NoDestructor<std::set<base::UnguessableToken>> cdms;
  return *cdms;
}

}  // namespace

mojo::PendingRemote<mojom::WebKitPlayerFactory> BindPlayerFactory(
    const BindInterfaceCallback& bind_interface) {
  mojo::PendingRemote<mojom::WebKitPlayerFactory> factory;
  if (IsWidevineHelperEnabled()) {
    mojo::Remote<mojom::ProtectedVideoHost> host;
    bind_interface.Run(host.BindNewPipeAndPassReceiver());
    // The message goes before the pipe closes.
    host->BindPlayerFactory(factory.InitWithNewPipeAndPassReceiver());
  } else {
    bind_interface.Run(factory.InitWithNewPipeAndPassReceiver());
  }
  return factory;
}

void InstallRelays() {
  // Every MediaSource from then on records its operations from the start,
  // so its player gets the init segments however late it's made.
  static const bool installed = [] {
    media::SetChunkDemuxerObserverFactory(base::BindRepeating(&CreateRelay));
    return true;
  }();
  (void)installed;
}

void AddRendererFactory(media::RendererFactorySelector* selector,
                        const GURL& url,
                        bool safari_page,
                        BindInterfaceCallback bind_interface) {
  if (!IsWebKitPlayerEnabled()) {
    return;
  }
  VLOG(1) << __func__ << " " << url.scheme() << " safari_page=" << safari_page;
  // A MediaSource on a WebKit player site (a page that presents as Safari:
  // the browser decides, with the user's per-site switch) keeps a relay.
  const bool media_source = url.SchemeIs(url::kBlobScheme);
  if (media_source &&
      (IsAllMseEnabled() || (IsFairPlayEnabled() && safari_page))) {
    InstallRelays();
  }
  if (media_source && IsWidevineHelperEnabled()) {
    // Any site can be the helper's: the relay keeps what the page appends
    // until the browser has answered.
    InstallRelays();
    WebKitMseRelay::OnSiteAsked();
    auto factory = std::make_unique<mojo::Remote<mojom::WebKitPlayerFactory>>(
        BindPlayerFactory(bind_interface));
    mojom::WebKitPlayerFactory* factory_ptr = factory->get();
    // The callback keeps the pipe; a frame that goes without an answer has
    // no use for relays.
    factory_ptr->IsWebKitPlayerSite(
        mojo::WrapCallbackWithDefaultInvokeIfNotRun(
            base::BindOnce(
                [](std::unique_ptr<mojo::Remote<mojom::WebKitPlayerFactory>>,
                   bool helper_site) {
                  WebKitMseRelay::OnSiteAnswered(helper_site);
                },
                std::move(factory)),
            false));
  }
  // The player about to be made (on this thread, right after) tries
  // WebKit for FairPlay HLS before Chromium's HLS demuxer: on pages that
  // present as Safari, so not with the setting off, when Chromium plays
  // the site's HLS as before.
  if (IsFairPlayEnabled() && safari_page) {
    media::DemuxerManager::SetNextEmbedderHlsDemuxerFactory(
        base::BindRepeating(&CreateUrlDemuxer, bind_interface));
  }
  // The pipeline picks it for FairPlay's CDMs (CdmRequiresEmbedderRenderer(),
  // patches/media-base-pipeline_impl.cc.patch); the development feature
  // picks it for every MSE player.
  selector->AddConditionalFactory(
      media::RendererType::kContentEmbedderDefined,
      std::make_unique<WebKitRendererFactory>(std::move(bind_interface)),
      base::BindRepeating(
          [](bool media_source) { return media_source && IsAllMseEnabled(); },
          media_source));
}

void RegisterFairPlayCdm(const base::UnguessableToken& cdm_id) {
  base::AutoLock lock(FairPlayCdmsLock());
  FairPlayCdms().insert(cdm_id);
}

bool IsFairPlayCdm(const base::UnguessableToken& cdm_id) {
  base::AutoLock lock(FairPlayCdmsLock());
  return FairPlayCdms().contains(cdm_id);
}

// FairPlay decodes in WebKit, in hardware.
static bool IsFairPlayKeySystem(const std::string& key_system) {
  return key_system == kFairPlayKeySystem;
}

std::unique_ptr<media::CdmFactory> WrapCdmFactory(
    std::unique_ptr<media::CdmFactory> factory,
    BindInterfaceCallback bind_interface) {
  if (!IsProtectedVideoSitesAvailable()) {
    return factory;
  }
  // FairPlay's players need the WebKit renderer, and so do the Widevine
  // helper's; else on Windows the factory only watches Widevine
  // (WidevineWatch).
  if (IsFairPlayEnabled() || IsWidevineHelperEnabled()) {
    media::SetCdmRequiresEmbedderRendererCB(&IsFairPlayCdm);
  }
  return std::make_unique<WebKitCdmFactory>(std::move(factory),
                                            std::move(bind_interface));
}

namespace {

// Chrome's key systems, changed once the browser said whether the frame is
// a WebKit player site.
class KeySystemsForWebKit : public base::RefCounted<KeySystemsForWebKit> {
 public:
  explicit KeySystemsForWebKit(media::GetSupportedKeySystemsCB callback)
      : callback_(std::move(callback)) {}

  // After construction: binding `this` needs a reference held.
  void Start(
      base::FunctionRef<void(mojo::GenericPendingReceiver)> bind_interface) {
    bind_interface(factory_.BindNewPipeAndPassReceiver());
    factory_->IsWebKitPlayerSite(
        base::BindOnce(&KeySystemsForWebKit::OnAnswer, this));
    // A frame without the interface still gets its key systems.
    factory_.set_disconnect_handler(
        base::BindOnce(&KeySystemsForWebKit::OnAnswer, this, false));
  }

  void OnUpdate(media::KeySystemInfos key_systems,
                base::flat_set<std::string> pending_key_systems) {
    if (!webkit_site_) {
      pending_ = Update{std::move(key_systems), std::move(pending_key_systems)};
      return;
    }
    Run(std::move(key_systems), std::move(pending_key_systems));
  }

 private:
  friend class base::RefCounted<KeySystemsForWebKit>;
  ~KeySystemsForWebKit() = default;

  void OnAnswer(bool webkit_site) {
    if (webkit_site_) {
      return;
    }
    webkit_site_ = webkit_site;
    factory_.reset();
    if (webkit_site) {
      InstallRelays();
    }
    if (pending_) {
      Update update = std::move(*pending_);
      pending_.reset();
      Run(std::move(update.key_systems), std::move(update.pending));
    }
  }

  void Run(media::KeySystemInfos key_systems,
           base::flat_set<std::string> pending_key_systems) {
    if (*webkit_site_) {
      std::erase_if(key_systems, [](const auto& info) {
        return info->GetBaseKeySystemName() == "com.widevine.alpha";
      });
      pending_key_systems.erase("com.widevine.alpha");
      key_systems.push_back(std::make_unique<FairPlayKeySystemInfo>());
    }
    callback_.Run(std::move(key_systems), std::move(pending_key_systems));
  }

  struct Update {
    media::KeySystemInfos key_systems;
    base::flat_set<std::string> pending;
  };

  media::GetSupportedKeySystemsCB callback_;
  mojo::Remote<mojom::WebKitPlayerFactory> factory_;
  std::optional<bool> webkit_site_;
  std::optional<Update> pending_;
};

}  // namespace

namespace {

std::atomic<bool>& PlayReadyUsable() {
  static std::atomic<bool> usable{false};
  return usable;
}

// Windows: Chrome's key systems, unchanged, also on pages that present as
// Edge: Edge has Widevine too, and players that Edge's server config sends
// to Widevine (Disney+) need it. Players that pick PlayReady in Edge ask
// MSMediaKeys first (edge_page.js). This only notes whether PlayReady is
// offered.
void NotePlayReady(media::GetSupportedKeySystemsCB callback,
                   media::KeySystemInfos key_systems,
                   base::flat_set<std::string> pending_key_systems) {
  const bool playready = std::ranges::any_of(key_systems, [](const auto& info) {
    return info->GetBaseKeySystemName() == kPlayReadyKeySystem;
  });
  if (playready) {
    PlayReadyUsable() = true;
  }
  callback.Run(std::move(key_systems), std::move(pending_key_systems));
}

}  // namespace

bool IsPlayReadyUsable() {
  return PlayReadyUsable();
}

bool CanMoveAfterWidevineFailure() {
  return IsFairPlayEnabled() || IsWidevineHelperEnabled() ||
         (IsPresentAsEdgeEnabled() && IsPlayReadyUsable());
}

media::GetSupportedKeySystemsCB WrapKeySystemsCallback(
    media::GetSupportedKeySystemsCB callback,
    base::FunctionRef<void(mojo::GenericPendingReceiver)> bind_interface,
    bool edge_page) {
  if (IsPresentAsEdgeEnabled()) {
    return base::BindRepeating(&NotePlayReady, std::move(callback));
  }
  if (!IsFairPlayEnabled()) {
    return callback;
  }
  media::SetKeySystemDecodesInHardwareCB(&IsFairPlayKeySystem);
  auto state = base::MakeRefCounted<KeySystemsForWebKit>(std::move(callback));
  state->Start(bind_interface);
  return base::BindRepeating(&KeySystemsForWebKit::OnUpdate, state);
}

}  // namespace compass::webkit
