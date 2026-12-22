// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_CLAUDE_CHATGPT_SIGN_IN_H_
#define COMPASS_BROWSER_UI_WEBUI_CLAUDE_CHATGPT_SIGN_IN_H_

#include <string>

#include "base/functional/callback.h"

class Profile;

namespace compass::claude {

// Signs |profile| in with ChatGPT (docs/design/ai-providers.md), from the
// settings or the chat: OpenAI's page opens in a new tab of the browser.
// |done| gets why it failed, for the user, or an empty string once signed
// in. Another sign-in underway is canceled first.
void SignInWithChatGPTInTab(
    Profile* profile,
    base::OnceCallback<void(const std::string& error)> done);

}  // namespace compass::claude

#endif  // COMPASS_BROWSER_UI_WEBUI_CLAUDE_CHATGPT_SIGN_IN_H_
