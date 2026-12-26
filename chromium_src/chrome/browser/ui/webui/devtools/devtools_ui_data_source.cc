// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The descriptions DevTools shows for a CSS property under the pointer aren't
// fetched from Google (docs/design/privacy.md): DevTools shows none, as when
// it's offline. What else it asks for, such as a language that isn't built in,
// still loads.

#include "chrome/browser/ui/webui/devtools/devtools_ui_data_source.h"

#include "chrome/browser/devtools/devtools_ui_bindings.h"
#include "url/gurl.h"

namespace {

// third_party/devtools-frontend/src/front_end/panels/elements/
// WebCustomData.ts.
bool IsCssDescriptions(const GURL& url) {
  return url.path().ends_with(
      "/third_party/vscode.web-custom-data/browsers.css-data.json");
}

}  // namespace

#define IsValidRemoteFrontendURL(url) \
  IsValidRemoteFrontendURL(url) && !IsCssDescriptions(url)
#include "src/chrome/browser/ui/webui/devtools/devtools_ui_data_source.cc"
#undef IsValidRemoteFrontendURL
