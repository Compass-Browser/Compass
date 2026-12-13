// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/text_from_image/text_recognizer.h"

#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "content/public/browser/shape_detection_service.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/shape_detection/public/mojom/shape_detection_service.mojom.h"
#include "services/shape_detection/public/mojom/textdetection.mojom.h"
#include "third_party/skia/include/core/SkBitmap.h"

namespace compass::text_from_image {

namespace {

// One recognition through upstream's shape detection service, which runs
// Windows.Media.Ocr in a sandboxed utility process
// (services/shape_detection/text_detection_impl_win.cc; patched to read the
// user's languages). Deletes itself once it answers or the service closes
// the pipe: it does at once when Windows has no recognizer for any of the
// user's languages, nor for English.
class Recognition {
 public:
  explicit Recognition(RecognizeTextCallback callback)
      : callback_(std::move(callback)) {}
  Recognition(const Recognition&) = delete;
  Recognition& operator=(const Recognition&) = delete;
  ~Recognition() = default;

  void Start(const SkBitmap& bitmap) {
    content::GetShapeDetectionService()->BindTextDetection(
        detection_.BindNewPipeAndPassReceiver());
    detection_.set_disconnect_handler(
        base::BindOnce(&Recognition::Finish, base::Unretained(this),
                       std::nullopt));
    detection_->Detect(bitmap, base::BindOnce(&Recognition::OnDetected,
                                              base::Unretained(this)));
  }

 private:
  void OnDetected(
      std::vector<shape_detection::mojom::TextDetectionResultPtr> results) {
    // Windows gives one result for each line, in reading order.
    std::string text;
    for (const auto& result : results) {
      if (result->raw_value.empty()) {
        continue;
      }
      if (!text.empty()) {
        text += '\n';
      }
      text += result->raw_value;
    }
    Finish(std::move(text));
  }

  void Finish(std::optional<std::string> text) {
    RecognizeTextCallback callback = std::move(callback_);
    delete this;
    std::move(callback).Run(std::move(text));
  }

  RecognizeTextCallback callback_;
  mojo::Remote<shape_detection::mojom::TextDetection> detection_;
};

}  // namespace

bool CanRecognizeText() {
  return true;
}

void RecognizeText(const SkBitmap& bitmap, RecognizeTextCallback callback) {
  (new Recognition(std::move(callback)))->Start(bitmap);  // Deletes itself.
}

}  // namespace compass::text_from_image
