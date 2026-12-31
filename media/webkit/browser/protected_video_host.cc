// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/protected_video_host.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/self_deleting.h"
#include "base/task/sequenced_task_runner.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/document_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_WIN)
#include "compass/media/webkit/browser/webkit_player_factory_impl.h"
#include "compass/media/webkit/browser/widevine_helper_offer.h"
#endif

namespace compass::webkit {
namespace {

WidevineFailure FromMojom(mojom::WidevineFailure failure) {
  switch (failure) {
    case mojom::WidevineFailure::kLicenceRefused:
      return WidevineFailure::kLicenceRefused;
    case mojom::WidevineFailure::kKeysRestricted:
      return WidevineFailure::kKeysRestricted;
    case mojom::WidevineFailure::kNoLicence:
      return WidevineFailure::kNoLicence;
  }
  return WidevineFailure::kNoLicence;
}

class ProtectedVideoHostImpl
    : public content::DocumentService<mojom::ProtectedVideoHost> {
 public:
  ProtectedVideoHostImpl(
      content::RenderFrameHost& render_frame_host,
      mojo::PendingReceiver<mojom::ProtectedVideoHost> receiver,
      base::SelfDeletingPassKey key)
      : DocumentService(render_frame_host, std::move(receiver), key) {}

  // mojom::ProtectedVideoHost:
  void OnProtectedMediaStarted() override {
    if (g_browser_process && g_browser_process->local_state()) {
      reports::CountFeature(*g_browser_process->local_state(),
                            reports::kUseDrmPlays);
    }
  }

  void BindPlayerFactory(
      mojo::PendingReceiver<mojom::WebKitPlayerFactory> factory) override {
#if BUILDFLAG(IS_WIN)
    if (IsWidevineHelperEnabled()) {
      WebKitPlayerFactoryImpl::Create(&render_frame_host(), std::move(factory));
    }
#endif
  }

  void OnWidevineFailure(mojom::WidevineFailure failure,
                         bool can_present_as_edge,
                         mojom::ProtectedMedia media) override {
    content::BrowserContext* context =
        render_frame_host().GetBrowserContext();
    content::RenderFrameHost* main_frame =
        render_frame_host().GetOutermostMainFrame();
    // Not for a page in the back/forward cache or being prerendered.
    if (!IsWebKitPlayerOn(context) || !main_frame->IsActive()) {
      return;
    }
    const GURL& url = main_frame->GetLastCommittedURL();
#if BUILDFLAG(IS_WIN)
    if (IsWidevineHelperEnabled() && !IsBuiltInProtectedVideoSite(url)) {
      PrefService* prefs = user_prefs::UserPrefs::Get(context);
      if (media == mojom::ProtectedMedia::kVideo) {
        LeaveWidevineHelperForVideo(prefs, url);
      }
      if (!HasLeftWidevineHelper(prefs, url)) {
        MoveToWebKitPlayerAfterWidevineFailure(prefs, url, FromMojom(failure));
        if (IsWidevineHelperSite(context, url)) {
          VLOG(1) << "Protected audio: Widevine failed (" << failure << ") on "
                  << url.host() << ", the helper's";
          base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
              FROM_HERE,
              base::BindOnce(
                  [](base::WeakPtr<content::WebContents> web_contents) {
                    if (web_contents) {
                      OfferWidevineHelper(web_contents.get(),
                                          /*user_asked=*/false);
                    }
                  },
                  content::WebContents::FromRenderFrameHost(main_frame)
                      ->GetWeakPtr()));
        }
        return;
      }
      // A video site, on a machine without PlayReady: there's nowhere to
      // move it.
      if (!can_present_as_edge) {
        return;
      }
    }
#endif
    if (!MoveToWebKitPlayerAfterWidevineFailure(
            user_prefs::UserPrefs::Get(context), url, FromMojom(failure))) {
      return;
    }
    VLOG(1) << "Protected video: Widevine failed (" << failure << ") on "
            << url.host() << ", moving the site";
    content::WebContents* web_contents =
        content::WebContents::FromRenderFrameHost(main_frame);
    if (!web_contents) {
      return;
    }
    // From the next page the site presents as Safari (macOS) or Edge
    // (Windows); not from inside this document's own call. A pill says so,
    // with a way back (compass_toasts.cc).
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

 private:
  ~ProtectedVideoHostImpl() override = default;
};

}  // namespace

void BindProtectedVideoHost(
    content::RenderFrameHost* render_frame_host,
    mojo::PendingReceiver<mojom::ProtectedVideoHost> receiver) {
  if (!IsProtectedVideoSitesAvailable()) {
    return;
  }
  // DocumentService deletes itself with the document or the connection.
  base::MakeSelfDeleting<ProtectedVideoHostImpl>(*render_frame_host,
                                                 std::move(receiver));
}

}  // namespace compass::webkit
