// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/text_from_image/text_recognizer.h"

#import <Vision/Vision.h>

#include <utility>

#include "base/apple/scoped_cftyperef.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/strings/sys_string_conversions.h"
#include "base/task/thread_pool.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/utils/mac/SkCGUtils.h"

namespace compass::text_from_image {

namespace {

// Vision's accurate recognizer, in the languages it detects, on a pool
// thread: it takes from a fraction of a second to a few on a large image.
std::optional<std::string> RecognizeOnPool(const SkBitmap& bitmap) {
  @autoreleasepool {
    base::apple::ScopedCFTypeRef<CGImageRef> image(
        SkCreateCGImageRef(bitmap));
    if (!image) {
      return std::nullopt;
    }
    VNRecognizeTextRequest* request = [[VNRecognizeTextRequest alloc] init];
    request.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
    request.usesLanguageCorrection = YES;
    request.automaticallyDetectsLanguage = YES;
    VNImageRequestHandler* handler =
        [[VNImageRequestHandler alloc] initWithCGImage:image.get()
                                               options:@{}];
    NSError* error = nil;
    if (![handler performRequests:@[ request ] error:&error]) {
      return std::nullopt;
    }
    // Vision gives the lines in reading order.
    NSMutableArray<NSString*>* lines = [NSMutableArray array];
    for (VNRecognizedTextObservation* observation in request.results) {
      VNRecognizedText* best = [observation topCandidates:1].firstObject;
      if (best.string.length) {
        [lines addObject:best.string];
      }
    }
    return base::SysNSStringToUTF8([lines componentsJoinedByString:@"\n"]);
  }
}

}  // namespace

bool CanRecognizeText() {
  return true;
}

void RecognizeText(const SkBitmap& bitmap, RecognizeTextCallback callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&RecognizeOnPool, bitmap), std::move(callback));
}

}  // namespace compass::text_from_image
