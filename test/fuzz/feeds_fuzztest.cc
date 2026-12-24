// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Files and answers from servers: filter lists, update manifests, live
// plugins, streamed AI answers and the pages of an easel's links.

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/json/json_reader.h"
#include "base/strings/string_util.h"
#include "compass/browser/adblock/abp_preprocessor.h"
#include "compass/browser/adblock/ruleset_builder.h"
#include "compass/browser/claude/sse_parser.h"
#include "compass/browser/live_folders/live_plugin_manifest.h"
#include "compass/browser/live_folders/live_result.h"
#include "compass/browser/ui/webui/easel/link_metadata.h"
#include "compass/browser/updates/update_manifest.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/fuzztest/src/fuzztest/fuzztest.h"
#include "url/gurl.h"

namespace compass {
namespace {

void FilterListLine(const std::string &line) {
  std::vector<std::string> rules;
  const adblock::LineKind kind = adblock::PreprocessLine(line, rules);
  EXPECT_EQ(kind == adblock::LineKind::kRules, !rules.empty());
}
FUZZ_TEST(FeedsFuzzTest, FilterListLine)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        "||ads.example^$3p,xhr,domain=a.com|~b.a.com",
        "a.com,~b.a.com##.ad",
        "@@||cdn.example^$script",
        "example.com#@#.banner",
        "! Title: A list",
        "/banner[0-9]+/$image",
        "a.com##+js(set, a, 1)",
    }));

void FilterList(const std::string &text) {
  (void)adblock::FindListTitle(text);
  std::map<std::string, adblock::ListCounts> counts;
  const std::vector<adblock::ListText> lists = {{"list", text}};
  (void)adblock::BuildUnindexedRuleset(lists, &counts);
  EXPECT_EQ(adblock::ComputeContentVersion(lists),
            adblock::ComputeContentVersion(lists));
}
FUZZ_TEST(FeedsFuzzTest, FilterList)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        "[Adblock Plus 2.0]\n! Title: A\n||ads.example^$3p\n##.ad\n"
        "a.com,~b.a.com##.ad\n@@||ok.example^\n",
    }));

// An update only ever comes from our server or our GitHub releases.
void UpdateManifest(const std::string &json) {
  for (std::string_view platform : {"win", "win-arm64", "mac"}) {
    const std::optional<updates::ManifestEntry> entry =
        updates::ParseChannelManifest(json, platform);
    if (!entry) {
      continue;
    }
    EXPECT_TRUE(entry->url.SchemeIs("https"));
    EXPECT_TRUE(
        base::StartsWith(entry->url.spec(),
                         std::string(updates::kUpdateServer) + "/") ||
        base::StartsWith(entry->url.spec(), updates::kGitHubReleaseDownloads))
        << entry->url;
    EXPECT_GE(entry->size, 0);
  }
  (void)updates::PickWindowsUpdate(json, "20261224.0134",
                                   updates::WindowsCpu::kX64OnArm64);
}
FUZZ_TEST(FeedsFuzzTest, UpdateManifest)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        R"({"win":{"version":"20261224.0134","chromium":"159.0.8154.113",)"
        R"("url":"https://github.com/Compass-Browser/Compass/releases/)"
        R"(download/v1/a.exe","size":10,"sha256":")"
        R"(0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef")"
        R"(,"ed_signature":"AAAA"}})",
    }));

void LivePluginManifestJson(const std::string &json) {
  const std::optional<base::Value> value =
      base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  if (!value) {
    return;
  }
  const auto manifest = ParseLivePluginManifest(*value);
  if (!manifest.has_value()) {
    EXPECT_FALSE(manifest.error().empty());
    return;
  }
  const auto config = ValidateLiveConfig(*manifest, base::DictValue());
  if (config.has_value()) {
    (void)ResolveLiveHosts(*manifest, *config, LiveSecrets());
  }
}
FUZZ_TEST(FeedsFuzzTest, LivePluginManifestJson)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        R"({"manifest_version":1,"id":"org.example.a","name":"A",)"
        R"("version":"1.0.0","hosts":["api.example.com"],)"
        R"("config":[{"key":"q","label":"Query","type":"text"}],)"
        R"("refresh":{"default":600,"min":300}})",
    }));

// A plugin only reaches web addresses of its hosts.
void LiveUrl(const std::string &text) {
  const GURL url(text);
  if (LiveUrlAllowed(url, {"example.com", "*.example.org"})) {
    EXPECT_TRUE(url.SchemeIsHTTPOrHTTPS());
    EXPECT_FALSE(url.has_username());
    EXPECT_TRUE(url.host() == "example.com" || url.DomainIs("example.org"));
  }
}
FUZZ_TEST(FeedsFuzzTest, LiveUrl)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds(
        {"https://example.com/a", "http://a.example.org:80/",
         "https://example.com@evil.test/"}));

void LiveResultJson(const std::string &json) {
  const auto result = ParseLiveResult(json);
  if (result.has_value()) {
    EXPECT_LE(result->items.size(), kMaxLiveItems);
  }
  const auto preview =
      ParseLivePreviewResult(json, [](const GURL &) { return false; });
  if (preview.has_value()) {
    EXPECT_LE(preview->items.size(), kMaxLivePreviewItems);
    for (const LivePreviewItem &item : preview->items) {
      EXPECT_TRUE(item.icon.is_empty());
      EXPECT_TRUE(item.url.is_empty() || item.url.SchemeIsHTTPOrHTTPS());
    }
  }
}
FUZZ_TEST(FeedsFuzzTest, LiveResultJson)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        R"({"items":[{"id":"1","title":"A","url":"https://example.com/",)"
        R"("subtitle":"b","badge":"3","time":1700000000000}],"title":"T",)"
        R"("footer":"F","count":2,"nextRefresh":600})",
    }));

// The same events however the stream is cut.
void ServerSentEvents(const std::string &stream, size_t cut) {
  claude::SseParser whole;
  const size_t expected = whole.Feed(stream).size();
  claude::SseParser parts;
  const std::string_view view(stream);
  cut = stream.empty() ? 0 : cut % (stream.size() + 1);
  const size_t first = parts.Feed(view.substr(0, cut)).size();
  EXPECT_EQ(expected, first + parts.Feed(view.substr(cut)).size());
  EXPECT_EQ(whole.HasPartialEvent(), parts.HasPartialEvent());
}
FUZZ_TEST(FeedsFuzzTest, ServerSentEvents)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds(
                     {"event: ping\ndata: {}\n\n", "data: a\r\ndata: b\r\n\r\n",
                      ": c\n\ndata:x\n"}),
                 fuzztest::Arbitrary<size_t>());

void LinkPage(const std::string &html) {
  const easel::LinkMetadata data =
      easel::ParseLinkMetadata(html, GURL("https://example.com/a"));
  EXPECT_TRUE(data.image_url.is_empty() ||
              data.image_url.SchemeIsHTTPOrHTTPS());
  (void)easel::FindMetaCharset(html);
  (void)easel::DecodeHtmlEntities(html);
}
FUZZ_TEST(FeedsFuzzTest, LinkPage)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        "<meta charset=utf-8><title>A &amp; B&#39;</title>"
        "<meta property=\"og:image\" content=\"/a.png\">"
        "<meta name=description content='c'>",
    }));

} // namespace
} // namespace compass
