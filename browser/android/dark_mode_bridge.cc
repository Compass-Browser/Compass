// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// DarkModeBridge.java's natives (docs/design/dark-mode.md, "Android").

#include "base/android/jni_android.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/dark_mode/dark_mode.h"
#include "url/android/gurl_android.h"
#include "url/gurl.h"

// Must come after the includes it uses.
#include "compass/android/jni_headers/DarkModeBridge_jni.h"

namespace compass {

static bool JNI_DarkModeBridge_IsEnabledFor(JNIEnv* env,
                                            Profile* profile,
                                            const GURL& url,
                                            bool compass_dark) {
  return dark_mode::IsEnabledFor(profile->GetPrefs(), url, compass_dark);
}

static void JNI_DarkModeBridge_SetEnabledFor(JNIEnv* env,
                                             Profile* profile,
                                             const GURL& url,
                                             bool enabled) {
  // Open pages follow (DarkModeWatcher).
  dark_mode::SetEnabledFor(profile->GetPrefs(), url, enabled);
}

}  // namespace compass

DEFINE_JNI(DarkModeBridge)
