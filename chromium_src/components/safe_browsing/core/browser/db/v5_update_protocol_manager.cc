// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Safe Browsing's lists are asked for with Compass's own key
// (docs/design/privacy.md, "Safe Browsing").

#include "compass/browser/safe_browsing/api_key.h"

#define GetAPIKey CompassSafeBrowsingApiKey
#include "src/components/safe_browsing/core/browser/db/v5_update_protocol_manager.cc"
#undef GetAPIKey
