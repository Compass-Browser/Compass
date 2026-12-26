// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Enhanced protection does nothing more in Compass and sends Google more, so
// whatever turns it on gets Standard (docs/design/privacy.md, "Safe
// Browsing").

#include "components/safe_browsing/core/common/safe_browsing_prefs.h"

#define SetSafeBrowsingState SetSafeBrowsingState_ChromiumImpl
#include "src/components/safe_browsing/core/common/safe_browsing_prefs.cc"
#undef SetSafeBrowsingState

namespace safe_browsing {

void SetSafeBrowsingState(PrefService* prefs,
                          SafeBrowsingState state,
                          bool is_esb_enabled_by_account_integration,
                          bool is_temporary_opt_out) {
  if (state == SafeBrowsingState::ENHANCED_PROTECTION) {
    state = SafeBrowsingState::STANDARD_PROTECTION;
  }
  SetSafeBrowsingState_ChromiumImpl(prefs, state,
                                    is_esb_enabled_by_account_integration,
                                    is_temporary_opt_out);
}

}  // namespace safe_browsing
