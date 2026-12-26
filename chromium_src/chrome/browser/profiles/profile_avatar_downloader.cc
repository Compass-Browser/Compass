// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The large versions of profile pictures aren't downloaded from Google
// (docs/design/privacy.md): the built-in ones are used.

#include "chrome/browser/profiles/profile_avatar_downloader.h"

// These declare a GetURLLoaderFactory(), before the macro.
#include "chrome/browser/net/system_network_context_manager.h"
#include "chrome/browser/profiles/profile.h"

// Start() does nothing without a loader factory.
#define GetURLLoaderFactory() GetURLLoaderFactory() ? nullptr : nullptr
#include "src/chrome/browser/profiles/profile_avatar_downloader.cc"
#undef GetURLLoaderFactory
