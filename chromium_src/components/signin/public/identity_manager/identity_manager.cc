// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// With AvoidAutoTriggerListAccountsOnStale on, which Compass turns on
// (browser/feature_overrides.cc), upstream asks accounts.google.com for the
// Google accounts in the cookies once, when the network is ready. Compass has
// no browser sign-in, so it isn't asked at launch: only when a Google cookie
// changes (docs/design/privacy.md).

#include "components/signin/public/identity_manager/identity_manager.h"

// Declares ListAccounts(), before the macro.
#include "components/signin/internal/identity_manager/gaia_cookie_manager_service.h"

#define ListAccounts() GetCachedListAccounts()
#include "src/components/signin/public/identity_manager/identity_manager.cc"
#undef ListAccounts
