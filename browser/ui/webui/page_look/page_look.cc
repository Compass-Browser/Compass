// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/page_look/page_look.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <utility>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/common/webui_url_constants.h"
#include "components/tabs/public/tab_interface.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/webui/page_look/page_look.mojom.h"
#include "compass/browser/ui/webui/page_look/page_look_binder.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/grit/compass_sidebar_resources_map.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "third_party/skia/include/core/SkColor.h"
#include "url/gurl.h"

namespace compass {

namespace {

// What the pages load from the sidebar's pak (resources/sidebar/page_look/,
// the handler's bindings, and Compass UI's tokens and window colors, which
// page_look.ts links).
constexpr std::string_view kPageLookFolder = "page_look/";
constexpr std::string_view kPageLookBindings = "page_look.mojom-webui.js";
constexpr std::string_view kPageLookSheets[] = {
    "compass_tokens.css",
    "compass_ui/window_colors.css",
};

// The page look's handler for one document. Tells the page the color of the
// space its window shows, and again when the window switches space, the
// space's color changes or the tab moves to another window, as
// CompassEmptyUI follows its window.
class PageLookHost : public content::DocumentUserData<PageLookHost>,
                     public mojom::PageLookHandler,
                     public WindowFeatures::Observer,
                     public SpaceList::Observer {
 public:
  PageLookHost(const PageLookHost&) = delete;
  PageLookHost& operator=(const PageLookHost&) = delete;
  ~PageLookHost() override = default;

  void Bind(mojo::PendingReceiver<mojom::PageLookHandler> receiver) {
    receiver_.reset();
    receiver_.Bind(std::move(receiver));
  }

  // mojom::PageLookHandler:
  void SetPage(mojo::PendingRemote<mojom::PageLookPage> page) override {
    page_.reset();
    page_.Bind(std::move(page));
    if (!tab_subscribed_) {
      tab_subscribed_ = true;
      tabs::TabInterface* tab = GetTab();
      if (tab) {
        // Into another window, or the first one if the page came first.
        did_insert_subscription_ = tab->RegisterDidInsert(base::BindRepeating(
            &PageLookHost::ObserveWindow, base::Unretained(this)));
        will_detach_subscription_ = tab->RegisterWillDetach(
            base::BindRepeating(&PageLookHost::OnTabWillDetach,
                                base::Unretained(this)));
      }
      ObserveWindow(tab);
      return;
    }
    SendColor();
  }

 private:
  explicit PageLookHost(content::RenderFrameHost* render_frame_host)
      : DocumentUserData(render_frame_host) {}

  friend DocumentUserData;
  DOCUMENT_USER_DATA_KEY_DECL();

  tabs::TabInterface* GetTab() {
    return tabs::TabInterface::MaybeGetFromContents(
        content::WebContents::FromRenderFrameHost(&render_frame_host()));
  }

  void ObserveWindow(tabs::TabInterface* tab) {
    StopObserving();
    BrowserWindowInterface* browser =
        tab ? tab->GetBrowserWindowInterface() : nullptr;
    features_ = browser ? WindowFeatures::From(browser) : nullptr;
    if (features_) {
      features_observation_.Observe(features_.get());
      space_list_observation_.Observe(&features_->service().space_list());
    }
    SendColor();
  }

  // Before the window (and its features) can go.
  void OnTabWillDetach(tabs::TabInterface* tab,
                       tabs::TabInterface::DetachReason reason) {
    StopObserving();
  }

  void StopObserving() {
    features_observation_.Reset();
    space_list_observation_.Reset();
    features_ = nullptr;
  }

  // WindowFeatures::Observer:
  void OnSpaceSwitched() override { SendColor(); }
  // The window's space can go from now on.
  void OnSwappedAway() override { StopObserving(); }

  // SpaceList::Observer:
  void OnSpaceUpdated(const SpaceModel& space) override {
    if (features_ && &space == &features_->space_model()) {
      SendColor();
    }
  }

  void SendColor() {
    if (!page_) {
      return;
    }
    mojom::PageLookColorPtr color;
    if (features_) {
      if (std::optional<SkColor> tint =
              features_->space_model().color().tint()) {
        color = mojom::PageLookColor::New(
            SkColorGetR(*tint), SkColorGetG(*tint), SkColorGetB(*tint));
      }
    }
    page_->SetSpaceColor(std::move(color));
  }

  mojo::Receiver<mojom::PageLookHandler> receiver_{this};
  mojo::Remote<mojom::PageLookPage> page_;
  bool tab_subscribed_ = false;
  raw_ptr<WindowFeatures> features_ = nullptr;
  base::ScopedObservation<WindowFeatures, WindowFeatures::Observer>
      features_observation_{this};
  base::ScopedObservation<SpaceList, SpaceList::Observer>
      space_list_observation_{this};
  base::CallbackListSubscription did_insert_subscription_;
  base::CallbackListSubscription will_detach_subscription_;
};

DOCUMENT_USER_DATA_KEY_IMPL(PageLookHost);

}  // namespace

void AddPageLook(content::WebUIDataSource* source) {
  for (const webui::ResourcePath& resource : kCompassSidebarResources) {
    const std::string_view path(resource.path);
    if (path.starts_with(kPageLookFolder) || path == kPageLookBindings ||
        std::ranges::contains(kPageLookSheets, path)) {
      source->AddResourcePath(path, resource.id);
    }
  }
}

void BindPageLookHandler(
    content::RenderFrameHost* render_frame_host,
    mojo::PendingReceiver<mojom::PageLookHandler> receiver) {
  // Only the pages that load the look (their controllers call
  // AddPageLook()), in their main frame.
  const GURL& url = render_frame_host->GetLastCommittedURL();
  if (!render_frame_host->GetWebUI() || render_frame_host->GetParent() ||
      !url.SchemeIs(content::kChromeUIScheme) ||
      (url.host() != chrome::kChromeUIDownloadsHost &&
       url.host() != chrome::kChromeUIExtensionsHost)) {
    return;
  }
  PageLookHost::GetOrCreateForCurrentDocument(render_frame_host)
      ->Bind(std::move(receiver));
}

}  // namespace compass
