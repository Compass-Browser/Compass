// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/present_as_user_agent.h"

#include "base/version_info/version_info.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"
#include "url/gurl.h"

namespace compass::webkit {
namespace {

TEST(PresentAsEdgeTest, UserAgent) {
  const std::string major = version_info::GetMajorVersionNumber();
  EXPECT_EQ(EdgeUserAgent(),
            "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
            "(KHTML, like Gecko) Chrome/" +
                major + ".0.0.0 Safari/537.36 Edg/" + major + ".0.0.0");
}

// Edge's brand comes before Chromium's, at its version, in both lists; the
// rest stays as it was.
TEST(PresentAsEdgeTest, ClientHints) {
  blink::UserAgentMetadata chromium;
  chromium.brand_version_list = {{"Chromium", "159"}, {"Not/A)Brand", "8"}};
  chromium.brand_full_version_list = {{"Chromium", "159.0.8154.34"},
                                      {"Not/A)Brand", "8.0.0.0"}};
  chromium.platform = "Windows";
  const blink::UserAgentMetadata edge = EdgeUserAgentMetadata(chromium);
  EXPECT_EQ(edge.brand_version_list,
            (blink::UserAgentBrandList{{"Microsoft Edge", "159"},
                                       {"Chromium", "159"},
                                       {"Not/A)Brand", "8"}}));
  EXPECT_EQ(edge.brand_full_version_list,
            (blink::UserAgentBrandList{{"Microsoft Edge", "159.0.8154.34"},
                                       {"Chromium", "159.0.8154.34"},
                                       {"Not/A)Brand", "8.0.0.0"}}));
  EXPECT_EQ(edge.platform, "Windows");
  // Not twice.
  EXPECT_EQ(EdgeUserAgentMetadata(edge).brand_version_list,
            edge.brand_version_list);
}

TEST(PresentAsEdgeTest, BuiltInSites) {
  EXPECT_TRUE(IsBuiltInEdgeSite(GURL("https://www.netflix.com/watch/1")));
  EXPECT_TRUE(IsBuiltInEdgeSite(GURL("https://www.primevideo.com/")));
  EXPECT_FALSE(IsBuiltInEdgeSite(GURL("http://www.netflix.com/")));
  EXPECT_FALSE(IsBuiltInEdgeSite(GURL("https://tv.apple.com/")));
  EXPECT_FALSE(IsBuiltInEdgeSite(GURL("https://notnetflix.com/")));
}

}  // namespace
}  // namespace compass::webkit
