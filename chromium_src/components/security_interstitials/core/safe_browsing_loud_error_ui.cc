// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The dangerous site page doesn't offer Enhanced protection, which Compass
// doesn't have (docs/design/privacy.md, "Safe Browsing").

#include "components/security_interstitials/core/safe_browsing_loud_error_ui.h"

#define CanShowEnhancedProtectionMessage() false
#include "src/components/security_interstitials/core/safe_browsing_loud_error_ui.cc"
#undef CanShowEnhancedProtectionMessage
