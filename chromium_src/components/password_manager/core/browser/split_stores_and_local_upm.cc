// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Compass keeps Android's passwords in the login database, not in Google Play
// services (docs/design/android.md, "Passwords"), so no version of it is ever
// required. Upstream's answer made sync report "update Google Play services"
// for passwords on a phone with an old one, or none.

// Declared first, under its own name, before the renaming below.
#include "components/password_manager/core/browser/split_stores_and_local_upm.h"

#define IsGmsCoreUpdateRequired IsGmsCoreUpdateRequired_ChromiumImpl
#include "src/components/password_manager/core/browser/split_stores_and_local_upm.cc"
#undef IsGmsCoreUpdateRequired

namespace password_manager {

bool IsGmsCoreUpdateRequired() {
  return false;
}

}  // namespace password_manager
