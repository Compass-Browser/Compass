// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/omnibox/bangs.h"

#include <algorithm>
#include <vector>

#include "base/check.h"
#include "base/strings/escape.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"

namespace compass::bangs {

namespace {

// Sorted by trigger (BangsTest.SortedAndUnique checks).
constexpr Bang kBangs[] = {
    {"a", "Amazon", "https://www.amazon.com/s?k={q}"},
    {"ait", "Amazon.it", "https://www.amazon.it/s?k={q}"},
    {"ali", "AliExpress", "https://www.aliexpress.com/wholesale?SearchText={q}"},
    {"am", "Apple Maps", "https://maps.apple.com/?q={q}"},
    {"amazon", "Amazon", "https://www.amazon.com/s?k={q}"},
    {"archive", "Internet Archive", "https://archive.org/search?query={q}"},
    {"arxiv", "arXiv", "https://arxiv.org/search/?query={q}&searchtype=all"},
    {"aur", "AUR", "https://aur.archlinux.org/packages?K={q}"},
    {"aw", "ArchWiki", "https://wiki.archlinux.org/index.php?search={q}"},
    {"b", "Bing", "https://www.bing.com/search?q={q}"},
    {"baidu", "Baidu", "https://www.baidu.com/s?wd={q}"},
    {"bbc", "BBC", "https://www.bbc.co.uk/search?q={q}"},
    {"bc", "Bandcamp", "https://bandcamp.com/search?q={q}"},
    {"bi", "Bing Images", "https://www.bing.com/images/search?q={q}"},
    {"bing", "Bing", "https://www.bing.com/search?q={q}"},
    {"brave", "Brave Search", "https://search.brave.com/search?q={q}"},
    {"bs", "Bluesky", "https://bsky.app/search?q={q}"},
    {"bsky", "Bluesky", "https://bsky.app/search?q={q}"},
    {"caniuse", "Can I use", "https://caniuse.com/?search={q}"},
    {"chatgpt", "ChatGPT", "https://chatgpt.com/?q={q}"},
    {"claude", "Claude", "https://claude.ai/new?q={q}"},
    {"crates", "crates.io", "https://crates.io/search?q={q}"},
    {"cs", "Chromium Code Search", "https://source.chromium.org/search?q={q}"},
    {"cws", "Chrome Web Store", "https://chromewebstore.google.com/search/{q}"},
    {"ddg", "DuckDuckGo", "https://duckduckgo.com/?q={q}"},
    {"deepl", "DeepL", "https://www.deepl.com/translator#auto/en/{q}"},
    {"discogs", "Discogs", "https://www.discogs.com/search/?q={q}"},
    {"docker", "Docker Hub", "https://hub.docker.com/search?q={q}"},
    {"dribbble", "Dribbble", "https://dribbble.com/search/{q}"},
    {"ebay", "eBay", "https://www.ebay.com/sch/i.html?_nkw={q}"},
    {"eco", "Ecosia", "https://www.ecosia.org/search?q={q}"},
    {"etsy", "Etsy", "https://www.etsy.com/search?q={q}"},
    {"fb", "Facebook", "https://www.facebook.com/search/top?q={q}"},
    {"flathub", "Flathub", "https://flathub.org/apps/search?q={q}"},
    {"g", "Google", "https://www.google.com/search?q={q}"},
    {"genius", "Genius", "https://genius.com/search?q={q}"},
    {"gh", "GitHub", "https://github.com/search?q={q}"},
    {"gi", "Google Images", "https://www.google.com/search?tbm=isch&q={q}"},
    {"gl", "GitLab", "https://gitlab.com/search?search={q}"},
    {"gm", "Google Maps", "https://www.google.com/maps/search/{q}"},
    {"gn", "Google News", "https://news.google.com/search?q={q}"},
    {"go", "Go Packages", "https://pkg.go.dev/search?q={q}"},
    {"gp", "Google Play", "https://play.google.com/store/search?q={q}"},
    {"gr", "Goodreads", "https://www.goodreads.com/search?q={q}"},
    {"gs", "Google Scholar", "https://scholar.google.com/scholar?q={q}"},
    {"gt", "Google Translate", "https://translate.google.com/?sl=auto&text={q}"},
    {"hn", "Hacker News", "https://hn.algolia.com/?q={q}"},
    {"imdb", "IMDb", "https://www.imdb.com/find/?q={q}"},
    {"k", "Kagi", "https://kagi.com/search?q={q}"},
    {"kagi", "Kagi", "https://kagi.com/search?q={q}"},
    {"lb", "Letterboxd", "https://letterboxd.com/search/{q}/"},
    {"li", "LinkedIn", "https://www.linkedin.com/search/results/all/?keywords={q}"},
    {"maps", "Google Maps", "https://www.google.com/maps/search/{q}"},
    {"mdn", "MDN Web Docs", "https://developer.mozilla.org/search?q={q}"},
    {"medium", "Medium", "https://medium.com/search?q={q}"},
    {"mw", "Merriam-Webster", "https://www.merriam-webster.com/dictionary/{q}"},
    {"nf", "Netflix", "https://www.netflix.com/search?q={q}"},
    {"npm", "npm", "https://www.npmjs.com/search?q={q}"},
    {"osm", "OpenStreetMap", "https://www.openstreetmap.org/search?query={q}"},
    {"perplexity", "Perplexity", "https://www.perplexity.ai/search?q={q}"},
    {"pin", "Pinterest", "https://www.pinterest.com/search/pins/?q={q}"},
    {"pplx", "Perplexity", "https://www.perplexity.ai/search?q={q}"},
    {"protondb", "ProtonDB", "https://www.protondb.com/search?q={q}"},
    {"py", "Python docs", "https://docs.python.org/3/search.html?q={q}"},
    {"pypi", "PyPI", "https://pypi.org/search/?q={q}"},
    {"quora", "Quora", "https://www.quora.com/search?q={q}"},
    {"qw", "Qwant", "https://www.qwant.com/?q={q}"},
    {"r", "Reddit", "https://www.reddit.com/search/?q={q}"},
    {"reddit", "Reddit", "https://www.reddit.com/search/?q={q}"},
    {"rs", "Rust std docs", "https://doc.rust-lang.org/std/?search={q}"},
    {"rt", "Rotten Tomatoes", "https://www.rottentomatoes.com/search?search={q}"},
    {"sc", "SoundCloud", "https://soundcloud.com/search?q={q}"},
    {"so", "Stack Overflow", "https://stackoverflow.com/search?q={q}"},
    {"sp", "Startpage", "https://www.startpage.com/do/search?q={q}"},
    {"spotify", "Spotify", "https://open.spotify.com/search/{q}"},
    {"steam", "Steam", "https://store.steampowered.com/search/?term={q}"},
    {"subito", "Subito", "https://www.subito.it/annunci-italia/vendita/usato/?q={q}"},
    {"ta", "Tripadvisor", "https://www.tripadvisor.com/Search?q={q}"},
    {"tmdb", "TMDB", "https://www.themoviedb.org/search?query={q}"},
    {"tt", "TikTok", "https://www.tiktok.com/search?q={q}"},
    {"tw", "X", "https://x.com/search?q={q}"},
    {"twitch", "Twitch", "https://www.twitch.tv/search?term={q}"},
    {"ud", "Urban Dictionary", "https://www.urbandictionary.com/define.php?term={q}"},
    {"unsplash", "Unsplash", "https://unsplash.com/s/photos/{q}"},
    {"w", "Wikipedia", "https://en.wikipedia.org/wiki/Special:Search?search={q}"},
    {"wa", "Wolfram|Alpha", "https://www.wolframalpha.com/input?i={q}"},
    {"wd", "Wikidata", "https://www.wikidata.org/w/index.php?search={q}"},
    {"wde", "Wikipedia (Deutsch)", "https://de.wikipedia.org/wiki/Special:Search?search={q}"},
    {"wes", "Wikipedia (Español)", "https://es.wikipedia.org/wiki/Special:Search?search={q}"},
    {"wfr", "Wikipedia (Français)", "https://fr.wikipedia.org/wiki/Special:Search?search={q}"},
    {"wit", "Wikipedia (Italiano)", "https://it.wikipedia.org/wiki/Special:Search?search={q}"},
    {"wr", "WordReference", "https://www.wordreference.com/enit/{q}"},
    {"wt", "Wiktionary", "https://en.wiktionary.org/wiki/Special:Search?search={q}"},
    {"x", "X", "https://x.com/search?q={q}"},
    {"yahoo", "Yahoo", "https://search.yahoo.com/search?p={q}"},
    {"yandex", "Yandex", "https://yandex.com/search/?text={q}"},
    {"yelp", "Yelp", "https://www.yelp.com/search?find_desc={q}"},
    {"yt", "YouTube", "https://www.youtube.com/results?search_query={q}"},
    {"ytm", "YouTube Music", "https://music.youtube.com/search?q={q}"},
};

constexpr std::string_view kPlaceholder = "{q}";

bool IsBangWord(std::u16string_view word) {
  return word.size() > 1 && word[0] == u'!';
}

}  // namespace

base::span<const Bang> GetBangs() {
  return kBangs;
}

const Bang* FindBang(std::string_view trigger) {
  const std::string lower = base::ToLowerASCII(trigger);
  const auto* it = std::lower_bound(
      std::begin(kBangs), std::end(kBangs), lower,
      [](const Bang& bang, const std::string& key) {
        return bang.trigger < key;
      });
  if (it == std::end(kBangs) || it->trigger != lower) {
    return nullptr;
  }
  return it;
}

std::optional<ParsedBang> ParseBang(std::u16string_view text) {
  std::vector<std::u16string_view> words = base::SplitStringPiece(
      text, base::kWhitespaceUTF16, base::TRIM_WHITESPACE,
      base::SPLIT_WANT_NONEMPTY);
  if (words.empty()) {
    return std::nullopt;
  }
  size_t at;
  if (IsBangWord(words.front())) {
    at = 0;
  } else if (IsBangWord(words.back())) {
    at = words.size() - 1;
  } else {
    return std::nullopt;
  }
  const std::u16string_view trigger = words[at].substr(1);
  if (!base::IsStringASCII(trigger)) {
    return std::nullopt;
  }
  ParsedBang parsed;
  parsed.trigger = base::ToLowerASCII(base::UTF16ToASCII(trigger));
  words.erase(words.begin() + at);
  parsed.query = base::JoinString(words, u" ");
  return parsed;
}

GURL FillSearchURL(std::string_view url, std::u16string_view query) {
  const size_t at = url.find(kPlaceholder);
  CHECK_NE(at, std::string_view::npos);
  if (query.empty()) {
    return GURL(url.substr(0, at)).GetWithEmptyPath();
  }
  // In the query a space is "+". In the path a space is %20 and a "/" is
  // escaped too; in the fragment, %20 as well: pages read it themselves,
  // and decodeURIComponent() leaves "+" alone.
  const size_t query_start = url.find('?');
  const size_t fragment_start = url.find('#');
  const bool in_query =
      query_start != std::string_view::npos && query_start < at &&
      (fragment_start == std::string_view::npos ||
       (query_start < fragment_start && at < fragment_start));
  const std::string escaped =
      base::EscapeQueryParamValue(base::UTF16ToUTF8(query), in_query);
  std::string spec(url);
  spec.replace(at, kPlaceholder.size(), escaped);
  return GURL(spec);
}

GURL GetBangURL(const Bang& bang, std::u16string_view query) {
  return FillSearchURL(bang.url, query);
}

}  // namespace compass::bangs
