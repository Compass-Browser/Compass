// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The certificate error pages don't offer Enhanced protection, which Compass
// doesn't have (docs/design/privacy.md, "Safe Browsing").

#include "components/security_interstitials/content/ssl_blocking_page_base.h"

// Only the constructor's initializer has the parenthesis.
#define can_show_enhanced_protection_message_(...) \
  can_show_enhanced_protection_message_(false)
#include "src/components/security_interstitials/content/ssl_blocking_page_base.cc"
#undef can_show_enhanced_protection_message_
