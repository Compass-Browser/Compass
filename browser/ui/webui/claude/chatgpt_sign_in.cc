// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/claude/chatgpt_sign_in.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "compass/browser/claude/chatgpt_account.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace compass::claude {

void SignInWithChatGPTInTab(
    Profile* profile,
    base::OnceCallback<void(const std::string& error)> done) {
  ChatGPTAccount::ForProfile(profile)->SignIn(
      base::BindOnce(
          [](base::WeakPtr<Profile> profile, const GURL& url) {
            if (!profile) {
              return;
            }
            // A tab of the browser: it's the system browser here.
            NavigateParams params(profile.get(), url,
                                  ui::PAGE_TRANSITION_LINK);
            params.disposition = WindowOpenDisposition::kNewForegroundTab;
            params.window_action = NavigateParams::WindowAction::kShowWindow;
            Navigate(&params);
          },
          profile->GetWeakPtr()),
      base::BindOnce(
          [](base::OnceCallback<void(const std::string&)> done,
             std::optional<std::string> error) {
            std::move(done).Run(error.value_or(std::string()));
          },
          std::move(done)));
}

}  // namespace compass::claude
