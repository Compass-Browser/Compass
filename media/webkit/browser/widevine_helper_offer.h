// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_BROWSER_WIDEVINE_HELPER_OFFER_H_
#define COMPASS_MEDIA_WEBKIT_BROWSER_WIDEVINE_HELPER_OFFER_H_

#include <stdint.h>

#include <optional>

#include "base/functional/callback.h"

namespace content {
class WebContents;
}

namespace compass::webkit {

// What the user sees of the helper's download, in the browser UI
// (browser/ui/audio_player/), which this target can't depend on. One
// download at a time; `contents`, null once its tab closed, is the page that
// needs it.
class WidevineHelperUi {
 public:
  // The user's answer; none if the question went away without one (the page
  // was left, or Esc).
  using AnswerCallback = base::OnceCallback<void(std::optional<bool>)>;

  virtual ~WidevineHelperUi() = default;

  virtual void Ask(content::WebContents* contents,
                   int64_t size,
                   AnswerCallback callback) = 0;
  virtual void ShowProgress(content::WebContents* contents,
                            int64_t received,
                            int64_t total) = 0;
  virtual void ShowReady(content::WebContents* contents) = 0;
  virtual void ShowFailed(content::WebContents* contents) = 0;
  virtual void Hide() = 0;
};

// `ui` is kept for good.
void SetWidevineHelperUi(WidevineHelperUi* ui);

// `contents`' page needs the helper (docs/design/widevine-helper.md,
// "Installing it"): loads it again if it's installed, else asks to download
// it, or just does if the user agreed before. After a no, a cancel or a
// failure it isn't offered again until Compass restarts, unless the user
// asked for it (`user_asked`).
void OfferWidevineHelper(content::WebContents* contents, bool user_asked);

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_BROWSER_WIDEVINE_HELPER_OFFER_H_
