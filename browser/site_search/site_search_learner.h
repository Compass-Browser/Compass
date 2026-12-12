// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_SITE_SEARCH_SITE_SEARCH_LEARNER_H_
#define COMPASS_BROWSER_SITE_SEARCH_SITE_SEARCH_LEARNER_H_

#include <optional>
#include <string>
#include <string_view>

#include "url/gurl.h"

// The pure parts of searching a site from the command bar (Tab to search,
// docs/design/command-bar.md, "Searching a site"): reading a site's search
// URL out of a page of its results in history.
namespace compass::site_search {

struct LearnedSearch {
  // The page's URL with "{q}" where the query was (bangs::FillSearchURL()).
  std::string url_template;
  // What was searched.
  std::u16string query;
};

// |url| as a site's search results page: a query or fragment parameter
// named as search fields are (q, query, search, k, ...) whose value reads as
// words, not a number or an id. Other parameters stay, but for tracking and
// paging ones. Nothing for other pages.
std::optional<LearnedSearch> LearnSearch(const GURL& url);

// The site a URL belongs to: its host, lowercase, without "www.". Empty for
// URLs that aren't http or https.
std::string SiteKey(const GURL& url);

// A name for a site known only from history: its domain's first label,
// capitalized ("app.plex.tv" is "Plex").
std::u16string NameForSite(std::string_view site_key);

// The part of a site's key typed names can match: its domain's first label
// ("plex" for "app.plex.tv").
std::string DomainLabel(std::string_view site_key);

}  // namespace compass::site_search

#endif  // COMPASS_BROWSER_SITE_SEARCH_SITE_SEARCH_LEARNER_H_
