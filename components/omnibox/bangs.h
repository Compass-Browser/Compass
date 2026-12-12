// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_COMPONENTS_OMNIBOX_BANGS_H_
#define COMPASS_COMPONENTS_OMNIBOX_BANGS_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "url/gurl.h"

// Bangs: "!yt cats" (or "cats !yt") searches YouTube for "cats", whatever the
// default search engine (docs/design/command-bar.md, "Bangs"). Compass's own
// list; the user's site search shortcuts work as bangs too
// (compass::BangProvider).
namespace compass::bangs {

// The profile pref that turns bangs on (default on).
inline constexpr char kEnabledPref[] = "compass.search.bangs";

struct Bang {
  // What follows the "!", lowercase.
  std::string_view trigger;
  // The site, as the result shows it.
  std::string_view name;
  // The search URL, with "{q}" where the query goes (FillSearchURL()).
  std::string_view url;
};

// The built-in bangs, sorted by trigger.
base::span<const Bang> GetBangs();

// The built-in bang for |trigger| ("yt", without the "!"), ASCII case
// ignored.
const Bang* FindBang(std::string_view trigger);

// A line split into its bang and its query: the first word or the last one
// starting with "!" and something after it.
struct ParsedBang {
  // Without the "!", lowercase.
  std::string trigger;
  // The other words, trimmed.
  std::u16string query;
};
std::optional<ParsedBang> ParseBang(std::u16string_view text);

// |url| (with "{q}" where the query goes) for |query|; for an empty query,
// its site's front page. In the query a space is "+"; in the path or the
// fragment, "%20".
GURL FillSearchURL(std::string_view url, std::u16string_view query);

// |bang|'s URL for |query|; for an empty query, its site's front page.
GURL GetBangURL(const Bang& bang, std::u16string_view query);

}  // namespace compass::bangs

#endif  // COMPASS_COMPONENTS_OMNIBOX_BANGS_H_
