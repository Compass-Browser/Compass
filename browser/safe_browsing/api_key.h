// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_SAFE_BROWSING_API_KEY_H_
#define COMPASS_BROWSER_SAFE_BROWSING_API_KEY_H_

#include <string>
#include <utility>

#include "base/no_destructor.h"
#include "google_apis/google_api_keys.h"

// The Google API key for Safe Browsing's lists only (docs/design/privacy.md,
// "Safe Browsing"). Not Chromium's google_api_key: that one would turn on
// every Google service that waits for a key.
//
// Header only, so upstream's targets can use it (chromium_src/components/
// safe_browsing) without depending on a target of Compass's.
namespace compass {

inline std::string& SafeBrowsingApiKeyStorage() {
  static base::NoDestructor<std::string> key;
  return *key;
}

// Before the Safe Browsing service starts.
inline void SetSafeBrowsingApiKey(std::string key) {
  SafeBrowsingApiKeyStorage() = std::move(key);
}

}  // namespace compass

namespace google_apis {

// Compass's key, or upstream's in builds without one (a dummy, unless the
// GOOGLE_API_KEY environment variable has a developer's). Here for the
// overrides, which put it in place of GetAPIKey().
inline std::string CompassSafeBrowsingApiKey() {
  const std::string& key = compass::SafeBrowsingApiKeyStorage();
  return key.empty() ? GetAPIKey() : key;
}

}  // namespace google_apis

#endif  // COMPASS_BROWSER_SAFE_BROWSING_API_KEY_H_
