// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_AUDIO_PLAYER_AUDIO_PLAYER_UI_H_
#define COMPASS_BROWSER_UI_AUDIO_PLAYER_AUDIO_PLAYER_UI_H_

namespace toasts {
class ToastView;
}

namespace compass {

// Windows: what the user sees of the Widevine helper's download, called the
// audio player there (docs/design/widevine-helper.md, "Installing it"): the
// question, on the page that needs it, and a notice in its window that looks
// like upstream's toasts but stays and counts. Safe to call again.
void InstallAudioPlayerUi();

// The notice on screen, or null.
::toasts::ToastView* GetAudioPlayerNoticeForTesting();

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_AUDIO_PLAYER_AUDIO_PLAYER_UI_H_
