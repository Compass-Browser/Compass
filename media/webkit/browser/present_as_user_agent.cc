// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/present_as_user_agent.h"

#include <string>

#include "build/build_config.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "components/embedder_support/user_agent_utils.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"

namespace compass::webkit {
namespace {

constexpr char kEdgeBrand[] = "Microsoft Edge";
constexpr char kChromiumBrand[] = "Chromium";

// Adds Edge's brand before Chromium's, at its version.
void AddEdgeBrand(blink::UserAgentBrandList& brands) {
  for (auto it = brands.begin(); it != brands.end(); ++it) {
    if (it->brand == kEdgeBrand) {
      return;
    }
    if (it->brand == kChromiumBrand) {
      brands.insert(it, blink::UserAgentBrandVersion(kEdgeBrand, it->version));
      return;
    }
  }
}

// The override this platform's protected video sites get.
blink::UserAgentOverride PresentAsOverride() {
#if BUILDFLAG(IS_WIN)
  blink::UserAgentOverride edge =
      blink::UserAgentOverride::UserAgentOnly(EdgeUserAgent());
  edge.ua_metadata_override =
      EdgeUserAgentMetadata(embedder_support::GetUserAgentMetadata());
  return edge;
#else
  // No client hints: Safari sends none, and navigator.userAgentData is
  // null there.
  return blink::UserAgentOverride::UserAgentOnly(kSafariUserAgent);
#endif
}

class PresentAsTabHelper
    : public content::WebContentsObserver,
      public content::WebContentsUserData<PresentAsTabHelper> {
 public:
  PresentAsTabHelper(const PresentAsTabHelper&) = delete;
  PresentAsTabHelper& operator=(const PresentAsTabHelper&) = delete;
  ~PresentAsTabHelper() override = default;

  // content::WebContentsObserver:
  void DidStartNavigation(content::NavigationHandle* handle) override {
    if (!handle->IsInPrimaryMainFrame() || handle->IsSameDocument()) {
      return;
    }
    content::WebContents* contents = web_contents();
    blink::UserAgentOverride present_as = PresentAsOverride();
    content::BrowserContext* context = contents->GetBrowserContext();
    if (IsWebKitPlayerSite(context, handle->GetURL()) &&
        !IsWidevineHelperSite(context, handle->GetURL())) {
      contents->SetUserAgentOverride(present_as,
                                     /*override_in_new_tabs=*/false);
      handle->SetIsOverridingUserAgent(true);
      return;
    }
    // Leave other overrides (DevTools, other features) alone.
    if (contents->GetUserAgentOverride().ua_string_override ==
        present_as.ua_string_override) {
      handle->SetIsOverridingUserAgent(false);
    }
  }

 private:
  explicit PresentAsTabHelper(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<PresentAsTabHelper>(*contents) {}
  friend class content::WebContentsUserData<PresentAsTabHelper>;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(PresentAsTabHelper);

}  // namespace

void AttachPresentAsUserAgent(content::WebContents* web_contents) {
  if (IsProtectedVideoSitesAvailable()) {
    PresentAsTabHelper::CreateForWebContents(web_contents);
  }
}

blink::UserAgentMetadata EdgeUserAgentMetadata(
    const blink::UserAgentMetadata& chromium) {
  blink::UserAgentMetadata edge = chromium;
  AddEdgeBrand(edge.brand_version_list);
  AddEdgeBrand(edge.brand_full_version_list);
  return edge;
}

}  // namespace compass::webkit
