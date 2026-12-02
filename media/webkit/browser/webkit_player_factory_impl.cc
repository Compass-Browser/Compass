// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/webkit_player_factory_impl.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/containers/span.h"
#include "base/hash/sha1.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "content/public/browser/browser_context.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "compass/media/webkit/browser/webkit_cdm.h"
#include "compass/media/webkit/browser/webkit_player_impl.h"
#include "compass/media/webkit/browser/webkit_player_page.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "compass/ui/external_layer/mojom/external_layer_registry.mojom.h"
#include "base/task/sequenced_task_runner.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/gpu_service_registry.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace compass::webkit {

namespace {

mojom::ExternalLayerRegistry& GetExternalLayerRegistry() {
  static base::NoDestructor<mojo::Remote<mojom::ExternalLayerRegistry>>
      registry;
  if (!registry->is_bound() || !registry->is_connected()) {
    // A new GPU process (after a crash) starts with an empty registry;
    // players made before it show nothing until they're made again.
    registry->reset();
    content::BindInterfaceInGpuProcess(registry->BindNewPipeAndPassReceiver());
    registry->reset_on_disconnect();
  }
  return *registry->get();
}

// The WebKit data store a profile's player pages share, by a UUID made from
// the profile's path; none for Incognito (WebKitPlayerPage::Create()).
std::optional<std::string> DataStoreIdFor(content::BrowserContext* context) {
  if (!context || context->IsOffTheRecord()) {
    return std::nullopt;
  }
  std::string hash = base::SHA1HashString(
      "compass-webkit-player:" + context->GetPath().AsUTF8Unsafe());
  std::string hex =
      base::HexEncode(base::as_byte_span(hash).first(16u));
  // A name-based (version 5) UUID's layout.
  hex[12] = '5';
  const int nibble = static_cast<uint8_t>(hash[8]) >> 4;
  hex[16] = "89AB"[nibble & 3];
  return hex.substr(0, 8) + "-" + hex.substr(8, 4) + "-" + hex.substr(12, 4) +
         "-" + hex.substr(16, 4) + "-" + hex.substr(20, 12);
}

// The document's FairPlay CDMs, by id. They belong to the document, not to
// the factory connection that made them: each connection is its own
// WebKitPlayerFactoryImpl, and the renderer closes the one it made a CDM
// with as soon as it has it. A CDM goes when its own pipe closes, or with
// the document.
class DocumentCdms : public content::DocumentUserData<DocumentCdms> {
 public:
  ~DocumentCdms() override = default;

  std::map<base::UnguessableToken, std::unique_ptr<WebKitCdm>> cdms;

  // The document's player page: every CDM's MediaKeys and the player's
  // video, so the player can switch between them as the element switches
  // MediaKeys (Apple's player does when its keys come). Null if WebKit
  // isn't there.
  scoped_refptr<WebKitPlayerPage> GetPage() {
    if (!page_ || page_->is_gone()) {
      page_ = WebKitPlayerPage::Create(
          DataStoreIdFor(render_frame_host().GetBrowserContext()));
    }
    return page_;
  }

  void Remove(const base::UnguessableToken& id) { cdms.erase(id); }
  base::WeakPtr<DocumentCdms> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

 private:
  explicit DocumentCdms(content::RenderFrameHost* rfh)
      : content::DocumentUserData<DocumentCdms>(rfh) {}
  friend class content::DocumentUserData<DocumentCdms>;
  DOCUMENT_USER_DATA_KEY_DECL();

  scoped_refptr<WebKitPlayerPage> page_;

  base::WeakPtrFactory<DocumentCdms> weak_factory_{this};
};

DOCUMENT_USER_DATA_KEY_IMPL(DocumentCdms);

}  // namespace

// static
void WebKitPlayerFactoryImpl::Create(
    content::RenderFrameHost* render_frame_host,
    mojo::PendingReceiver<mojom::WebKitPlayerFactory> receiver) {
  if (!IsWebKitPlayerEnabled()) {
    return;
  }
  // DocumentService deletes itself with the document or the connection.
  base::MakeSelfDeleting<WebKitPlayerFactoryImpl>(*render_frame_host,
                                                  std::move(receiver));
}

// static
bool WebKitPlayerFactoryImpl::IsWebKitPlayerSiteFor(
    content::RenderFrameHost* render_frame_host) {
  // (The free function, not the mojo method of the same name.)
  return ::compass::webkit::IsWebKitPlayerSite(
      render_frame_host->GetBrowserContext(),
      render_frame_host->GetOutermostMainFrame()->GetLastCommittedURL());
}

WebKitPlayerFactoryImpl::WebKitPlayerFactoryImpl(
    content::RenderFrameHost& render_frame_host,
    mojo::PendingReceiver<mojom::WebKitPlayerFactory> receiver,
    base::SelfDeletingPassKey key)
    : DocumentService(render_frame_host, std::move(receiver), key) {}

WebKitPlayerFactoryImpl::~WebKitPlayerFactoryImpl() {
  for (const auto& [id, player] : players_) {
    GetExternalLayerRegistry().Unregister(player->overlay_plane_id());
  }
  // A player keeps its page (its CDM's, maybe) alive until it goes.
  players_.clear();
}

void WebKitPlayerFactoryImpl::CreatePlayer(
    mojo::PendingReceiver<mojom::WebKitPlayer> player,
    mojo::PendingRemote<mojom::WebKitPlayerClient> client,
    const std::optional<base::UnguessableToken>& cdm_id,
    bool for_url,
    CreatePlayerCallback callback) {
  VLOG(1) << "WebKit player factory: CreatePlayer cdm="
          << (cdm_id ? cdm_id->ToString() : "none") << " url=" << for_url;
  scoped_refptr<WebKitPlayerPage> page;
  if (cdm_id) {
    // Only this document's CDMs; its page, where their keys are.
    DocumentCdms* document_cdms =
        DocumentCdms::GetForCurrentDocument(&render_frame_host());
    if (document_cdms) {
      auto it = document_cdms->cdms.find(*cdm_id);
      if (it != document_cdms->cdms.end()) {
        page = it->second->page();
      }
    }
  } else if (for_url) {
    // HLS that WebKit plays itself: in the document's page, where the CDMs
    // its keys will come from are made.
    if (IsWebKitPlayerSiteFor(&render_frame_host())) {
      page = DocumentCdms::GetOrCreateForCurrentDocument(&render_frame_host())
                 ->GetPage();
    }
  } else if (IsAllMseEnabled()) {
    page = WebKitPlayerPage::Create(
        DataStoreIdFor(render_frame_host().GetBrowserContext()));
  }
  // A CDM's page whose WebKit ended can't play: the element errs, and the
  // site's player starts over with new MediaKeys (a new page).
  if (!page || page->is_gone()) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  int id = next_id_++;
  auto impl = std::make_unique<WebKitPlayerImpl>(
      std::move(page), std::move(player), std::move(client), cdm_id,
      content::WebContents::FromRenderFrameHost(&render_frame_host()),
      base::BindOnce(&WebKitPlayerFactoryImpl::OnPlayerGone,
                     // `this` owns the player.
                     base::Unretained(this), id));
  GetExternalLayerRegistry().Register(impl->overlay_plane_id(),
                                      impl->ca_context_id());
  std::move(callback).Run(impl->overlay_plane_id());
  players_[id] = std::move(impl);
}

void WebKitPlayerFactoryImpl::IsWebKitPlayerSite(
    IsWebKitPlayerSiteCallback callback) {
  std::move(callback).Run(IsWebKitPlayerSiteFor(&render_frame_host()));
}

void WebKitPlayerFactoryImpl::CreateCdm(CreateCdmCallback callback) {
  VLOG(1) << "WebKit player factory: CreateCdm site="
          << IsWebKitPlayerSiteFor(&render_frame_host());
  DocumentCdms* document_cdms = nullptr;
  scoped_refptr<WebKitPlayerPage> page;
  if (IsWebKitPlayerSiteFor(&render_frame_host())) {
    document_cdms =
        DocumentCdms::GetOrCreateForCurrentDocument(&render_frame_host());
    page = document_cdms->GetPage();
  }
  if (!page) {
    std::move(callback).Run(mojo::NullRemote(), nullptr);
    return;
  }
  mojo::PendingRemote<media::mojom::ContentDecryptionModule> remote;
  const base::UnguessableToken id = base::UnguessableToken::Create();
  document_cdms->cdms[id] = std::make_unique<WebKitCdm>(
      id, std::move(page), remote.InitWithNewPipeAndPassReceiver(),
      base::BindOnce(&DocumentCdms::Remove, document_cdms->GetWeakPtr(), id));
  auto context = media::mojom::CdmContext::New();
  context->cdm_id = id;
  std::move(callback).Run(std::move(remote), std::move(context));
}

void WebKitPlayerFactoryImpl::OnWidevineFailure(
    mojom::WidevineFailure failure) {
  content::BrowserContext* context = render_frame_host().GetBrowserContext();
  content::RenderFrameHost* main_frame =
      render_frame_host().GetOutermostMainFrame();
  // Not for a page in the back/forward cache or being prerendered.
  if (!IsWebKitPlayerOn(context) || !main_frame->IsActive()) {
    return;
  }
  WidevineFailure how = WidevineFailure::kNoLicence;
  switch (failure) {
    case mojom::WidevineFailure::kLicenceRefused:
      how = WidevineFailure::kLicenceRefused;
      break;
    case mojom::WidevineFailure::kKeysRestricted:
      how = WidevineFailure::kKeysRestricted;
      break;
    case mojom::WidevineFailure::kNoLicence:
      how = WidevineFailure::kNoLicence;
      break;
  }
  const GURL& url = main_frame->GetLastCommittedURL();
  if (!MoveToWebKitPlayerAfterWidevineFailure(
          user_prefs::UserPrefs::Get(context), url, how)) {
    return;
  }
  VLOG(1) << "WebKit player: Widevine failed (" << failure << ") on "
          << url.host() << ", moving the site to WebKit";
  content::WebContents* web_contents =
      content::WebContents::FromRenderFrameHost(main_frame);
  if (!web_contents) {
    return;
  }
  // From the next page the site presents as Safari, with FairPlay; not from
  // inside this document's own call.
  // A pill says so, with a way back (compass_toasts.cc).
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<content::WebContents> web_contents,
                        const GURL& url) {
                       if (!web_contents) {
                         return;
                       }
                       web_contents->GetController().Reload(
                           content::ReloadType::NORMAL,
                           /*check_for_repost=*/true);
                       NotifySiteMovedToWebKit(web_contents.get(), url);
                     },
                     web_contents->GetWeakPtr(), url));
}

void WebKitPlayerFactoryImpl::OnPlayerGone(int id) {
  auto it = players_.find(id);
  if (it == players_.end()) {
    return;
  }
  GetExternalLayerRegistry().Unregister(it->second->overlay_plane_id());
  players_.erase(it);
}



}  // namespace compass::webkit
