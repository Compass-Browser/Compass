// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Google refuses Compass's questions about downloaded files, which carry the
// file's address and hash: none are sent (docs/design/privacy.md, "Safe
// Browsing"). The checks made on the device stay, so files get the same
// warnings as when Google refused.

#include "chrome/browser/safe_browsing/download_protection/check_client_download_request_base.h"

// Only the constructor's initializer has the parenthesis.
#define pingback_enabled_(...) pingback_enabled_(false)
#include "src/chrome/browser/safe_browsing/download_protection/check_client_download_request_base.cc"
#undef pingback_enabled_
