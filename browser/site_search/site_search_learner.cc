// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/site_search/site_search_learner.h"

#include <algorithm>
#include <array>
#include <vector>

#include "base/i18n/case_conversion.h"
#include "base/strings/escape.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/url_util.h"

namespace compass::site_search {

namespace {

// Names search fields take, lowercase.
constexpr auto kQueryNames = std::to_array<std::string_view>({
    "q",           "query",      "search",     "search_query", "searchquery",
    "searchterm",  "search_term", "searchtext", "keyword",     "keywords",
    "k",           "term",       "text",       "s",            "wd",
    "find",        "field-keywords",
});

// Parameters a search URL doesn't need: tracking, paging, a search engine's
// own bookkeeping. Lowercase; "utm_" is a prefix.
constexpr auto kDroppedNames = std::to_array<std::string_view>({
    "aqs",   "bih",    "biw",     "client",  "crid",   "ei",     "fbclid",
    "gclid", "gs_lcp", "gs_lp",   "ie",      "iflsig", "oe",     "offset",
    "oq",    "page",   "pbx",     "qid",     "ref",    "ref_",   "rlz",
    "sa",    "sca_esv", "sclient", "si",     "source", "sourceid", "sprefix",
    "sr",    "start",  "sxsrf",   "uact",    "ved",
});

bool IsQueryName(std::string_view name) {
  return std::ranges::contains(kQueryNames, base::ToLowerASCII(name));
}

bool IsDroppedName(std::string_view name) {
  const std::string lower = base::ToLowerASCII(name);
  return base::StartsWith(lower, "utm_") || std::ranges::contains(kDroppedNames, lower);
}

// |raw| (a parameter's value as the URL has it) as words someone searched
// for, or nothing.
std::optional<std::u16string> ReadQuery(std::string_view raw) {
  std::string value(raw);
  base::ReplaceChars(value, "+", " ", &value);
  value = base::UnescapeURLComponent(
      value, base::UnescapeRule::SPACES | base::UnescapeRule::PATH_SEPARATORS |
                 base::UnescapeRule::URL_SPECIAL_CHARS_EXCEPT_PATH_SEPARATORS);
  if (!base::IsStringUTF8(value)) {
    return std::nullopt;
  }
  std::u16string query = base::CollapseWhitespace(
      base::UTF8ToUTF16(value), /*trim_sequences_with_line_breaks=*/true);
  if (query.empty() || query.size() > 100 ||
      query.find(u"://") != std::u16string::npos) {
    return std::nullopt;
  }
  bool letter = false;
  bool digit = false;
  for (char16_t c : query) {
    letter |= base::IsAsciiAlpha(c) || c > 0x7f;
    digit |= base::IsAsciiDigit(c);
  }
  // Words have letters; a long run of letters and digits is an id.
  if (!letter ||
      (digit && query.size() > 24 && query.find(u' ') == std::u16string::npos)) {
    return std::nullopt;
  }
  return query;
}

// |params| ("a=1&q=cats") with the search field's value as "{q}" and the
// parameters a search doesn't need left out; nothing without a search field.
std::optional<LearnedSearch> LearnParams(std::string_view params) {
  std::vector<std::string> kept;
  std::optional<std::u16string> query;
  for (std::string_view part : base::SplitStringPiece(
           params, "&", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const size_t equals = part.find('=');
    const std::string_view name = part.substr(0, equals);
    const std::string_view value = equals == std::string_view::npos
                                       ? std::string_view()
                                       : part.substr(equals + 1);
    if (!query && IsQueryName(name)) {
      if ((query = ReadQuery(value))) {
        kept.push_back(std::string(name) + "={q}");
        continue;
      }
    }
    if (!IsDroppedName(name)) {
      kept.emplace_back(part);
    }
  }
  if (!query) {
    return std::nullopt;
  }
  return LearnedSearch{base::JoinString(kept, "&"), *std::move(query)};
}

}  // namespace

std::optional<LearnedSearch> LearnSearch(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.host().empty()) {
    return std::nullopt;
  }
  const std::string base = url.GetWithEmptyPath().spec() +
                           std::string(url.path()).substr(1);
  // A page's own search ("?q=cats").
  if (url.has_query()) {
    if (std::optional<LearnedSearch> learned = LearnParams(url.query())) {
      learned->url_template = base + "?" + learned->url_template;
      return learned;
    }
  }
  // An app's, in its fragment ("#!/search?query=cats").
  if (url.has_ref()) {
    const std::string_view ref = url.ref();
    const size_t mark = ref.find('?');
    if (mark != std::string_view::npos) {
      if (std::optional<LearnedSearch> learned =
              LearnParams(ref.substr(mark + 1))) {
        std::string spec = base;
        if (url.has_query()) {
          spec += "?" + std::string(url.query());
        }
        learned->url_template = spec + "#" +
                                std::string(ref.substr(0, mark + 1)) +
                                learned->url_template;
        return learned;
      }
    }
  }
  return std::nullopt;
}

std::string SiteKey(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::string();
  }
  std::string host = base::ToLowerASCII(url.host());
  if (base::StartsWith(host, "www.")) {
    host.erase(0, 4);
  }
  return host;
}

std::string DomainLabel(std::string_view site_key) {
  std::string domain =
      net::registry_controlled_domains::GetDomainAndRegistry(
          site_key,
          net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  if (!domain.empty()) {
    return domain.substr(0, domain.find('.'));
  }
  // An address, or a suffix the list doesn't know: the label before the
  // last ("plex" for "app.plex.test").
  if (url::HostIsIPAddress(site_key)) {
    return std::string(site_key);
  }
  std::vector<std::string_view> labels = base::SplitStringPiece(
      site_key, ".", base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  if (labels.size() < 2) {
    return std::string(site_key);
  }
  return std::string(labels[labels.size() - 2]);
}

std::u16string NameForSite(std::string_view site_key) {
  std::u16string name = base::UTF8ToUTF16(DomainLabel(site_key));
  if (!name.empty()) {
    name = base::i18n::ToUpper(name.substr(0, 1)) + name.substr(1);
  }
  return name;
}

}  // namespace compass::site_search
