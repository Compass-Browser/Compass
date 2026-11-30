// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/safari_user_agent.h"

#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"

namespace compass::webkit {
namespace {

class SafariUserAgentTabHelper
    : public content::WebContentsObserver,
      public content::WebContentsUserData<SafariUserAgentTabHelper> {
 public:
  SafariUserAgentTabHelper(const SafariUserAgentTabHelper&) = delete;
  SafariUserAgentTabHelper& operator=(const SafariUserAgentTabHelper&) =
      delete;
  ~SafariUserAgentTabHelper() override = default;

  // content::WebContentsObserver:
  void DidStartNavigation(content::NavigationHandle* handle) override {
    if (!handle->IsInPrimaryMainFrame() || handle->IsSameDocument()) {
      return;
    }
    content::WebContents* contents = web_contents();
    if (IsWebKitPlayerSite(contents->GetBrowserContext(), handle->GetURL())) {
      // No client hints: Safari sends none, and navigator.userAgentData is
      // null there.
      contents->SetUserAgentOverride(
          blink::UserAgentOverride::UserAgentOnly(kSafariUserAgent),
          /*override_in_new_tabs=*/false);
      handle->SetIsOverridingUserAgent(true);
      return;
    }
    // Leave other overrides (DevTools, other features) alone.
    if (contents->GetUserAgentOverride().ua_string_override ==
        kSafariUserAgent) {
      handle->SetIsOverridingUserAgent(false);
    }
  }

 private:
  explicit SafariUserAgentTabHelper(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<SafariUserAgentTabHelper>(*contents) {}
  friend class content::WebContentsUserData<SafariUserAgentTabHelper>;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(SafariUserAgentTabHelper);

}  // namespace

void AttachSafariUserAgent(content::WebContents* web_contents) {
  if (IsFairPlayEnabled()) {
    SafariUserAgentTabHelper::CreateForWebContents(web_contents);
  }
}

}  // namespace compass::webkit
