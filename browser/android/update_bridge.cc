// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// UpdateBridge.java's native (docs/design/updates.md, "Android").

#include <string>

#include "base/android/jni_string.h"
#include "base/files/file_path.h"
#include "base/files/memory_mapped_file.h"
#include "base/threading/scoped_blocking_call.h"
#include "compass/browser/updates/buildflags.h"
#include "compass/browser/updates/update_manifest.h"

// Must come after the includes it uses.
#include "compass/android/jni_headers/UpdateBridge_jni.h"

namespace compass {

static bool JNI_UpdateBridge_Verify(JNIEnv* env,
                                    const std::string& path,
                                    int64_t size,
                                    const std::string& sha256,
                                    const std::string& signature) {
  base::ScopedBlockingCall blocking(FROM_HERE, base::BlockingType::MAY_BLOCK);
  base::MemoryMappedFile file;
  if (!file.Initialize(base::FilePath(path))) {
    return false;
  }
  updates::ManifestEntry entry;
  entry.size = size;
  entry.sha256 = sha256;
  entry.ed_signature = signature;
  return updates::VerifyDownload(file.bytes(), entry,
                                 BUILDFLAG(COMPASS_UPDATE_PUBLIC_KEY));
}

}  // namespace compass

DEFINE_JNI(UpdateBridge)
