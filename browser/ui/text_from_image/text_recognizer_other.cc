// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/text_from_image/text_recognizer.h"

#include <utility>

#include "base/functional/callback.h"

namespace compass::text_from_image {

bool CanRecognizeText() {
  return false;
}

void RecognizeText(const SkBitmap& bitmap, RecognizeTextCallback callback) {
  std::move(callback).Run(std::nullopt);
}

}  // namespace compass::text_from_image
