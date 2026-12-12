// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_COMPONENTS_OMNIBOX_BANG_PROVIDER_H_
#define COMPASS_COMPONENTS_OMNIBOX_BANG_PROVIDER_H_

#include "base/memory/raw_ptr.h"
#include "components/omnibox/browser/autocomplete_provider.h"

class AutocompleteInput;
class AutocompleteProviderClient;

namespace compass {

// A bang ("!yt cats", "cats !yt") as the default match: the site's search
// for the rest of the line (docs/design/command-bar.md, "Bangs"). The
// built-in list first (compass/components/omnibox/bangs.h), then the user's
// site search shortcuts ("!wiki" for the shortcut "wiki"). Built into
// //components/omnibox/browser (patch), as one of the builtin providers, so
// the command bar, the omnibox and Android's all have it.
class BangProvider : public AutocompleteProvider {
 public:
  // Above every other provider's default match (an exact keyword is 1500).
  static constexpr int kRelevance = 1600;

  explicit BangProvider(AutocompleteProviderClient* client);
  BangProvider(const BangProvider&) = delete;
  BangProvider& operator=(const BangProvider&) = delete;

  // AutocompleteProvider:
  void Start(const AutocompleteInput& input, bool minimal_changes) override;

 private:
  ~BangProvider() override;

  bool Enabled() const;

  raw_ptr<AutocompleteProviderClient> client_;
};

}  // namespace compass

#endif  // COMPASS_COMPONENTS_OMNIBOX_BANG_PROVIDER_H_
