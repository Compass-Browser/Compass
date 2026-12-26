// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The suggestions for an empty address bar aren't fetched ahead of time, which
// upstream does as a new tab opens, at launch too: only when the address bar is
// used (docs/design/privacy.md).

#include "components/omnibox/browser/omnibox_field_trial.h"

#define IsZeroSuggestPrefetchingEnabledInContext \
  IsZeroSuggestPrefetchingEnabledInContextUpstream
#include "src/components/omnibox/browser/omnibox_field_trial.cc"
#undef IsZeroSuggestPrefetchingEnabledInContext

namespace OmniboxFieldTrial {

bool IsZeroSuggestPrefetchingEnabledInContext(
    metrics::OmniboxEventProto::PageClassification page_classification) {
  return false;
}

}  // namespace OmniboxFieldTrial
