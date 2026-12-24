// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Streamed AI answers, and the pages of an easel's links.

#include <string>
#include <string_view>

#include "compass/browser/claude/sse_parser.h"
#include "compass/browser/ui/webui/easel/link_metadata.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/fuzztest/src/fuzztest/fuzztest.h"
#include "url/gurl.h"

namespace compass {
namespace {

// The same events however the stream is cut.
void ServerSentEvents(const std::string& stream, size_t cut) {
  claude::SseParser whole;
  const size_t expected = whole.Feed(stream).size();
  claude::SseParser parts;
  const std::string_view view(stream);
  cut = stream.empty() ? 0 : cut % (stream.size() + 1);
  const size_t first = parts.Feed(view.substr(0, cut)).size();
  EXPECT_EQ(expected, first + parts.Feed(view.substr(cut)).size());
  EXPECT_EQ(whole.HasPartialEvent(), parts.HasPartialEvent());
}
FUZZ_TEST(PagesFuzzTest, ServerSentEvents)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds(
                     {"event: ping\ndata: {}\n\n", "data: a\r\ndata: b\r\n\r\n",
                      ": c\n\ndata:x\n"}),
                 fuzztest::Arbitrary<size_t>());

void LinkPage(const std::string& html) {
  const easel::LinkMetadata data =
      easel::ParseLinkMetadata(html, GURL("https://example.com/a"));
  EXPECT_TRUE(data.image_url.is_empty() ||
              data.image_url.SchemeIsHTTPOrHTTPS());
  (void)easel::FindMetaCharset(html);
  (void)easel::DecodeHtmlEntities(html);
}
FUZZ_TEST(PagesFuzzTest, LinkPage)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        "<meta charset=utf-8><title>A &amp; B&#39;</title>"
        "<meta property=\"og:image\" content=\"/a.png\">"
        "<meta name=description content='c'>",
    }));

}  // namespace
}  // namespace compass
