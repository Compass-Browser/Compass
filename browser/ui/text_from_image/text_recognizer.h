// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_TEXT_FROM_IMAGE_TEXT_RECOGNIZER_H_
#define COMPASS_BROWSER_UI_TEXT_FROM_IMAGE_TEXT_RECOGNIZER_H_

#include <optional>
#include <string>

#include "base/functional/callback_forward.h"

class SkBitmap;

namespace compass::text_from_image {

// Whether this platform can read text in images: macOS (Vision) and Windows
// (Windows.Media.Ocr). Not Linux, which has no system text recognition.
bool CanRecognizeText();

// The text in |bitmap|, one line of the image per line, in reading order: ""
// if there's none, nullopt if text recognition failed or isn't available
// (Windows without a text recognition language installed).
using RecognizeTextCallback =
    base::OnceCallback<void(std::optional<std::string> text)>;
void RecognizeText(const SkBitmap& bitmap, RecognizeTextCallback callback);

}  // namespace compass::text_from_image

#endif  // COMPASS_BROWSER_UI_TEXT_FROM_IMAGE_TEXT_RECOGNIZER_H_
