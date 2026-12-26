// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/safe_browsing/api_key.h"

#include "components/safe_browsing/core/browser/db/sb_protocol_config.h"
#include "components/safe_browsing/core/browser/db/v5_search_hashes_util.h"
#include "google_apis/google_api_keys.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass {
namespace {

class SafeBrowsingApiKeyTest : public testing::Test {
 protected:
  void TearDown() override { SetSafeBrowsingApiKey(""); }

  std::string ListsKey() {
    return safe_browsing::GetSBProtocolConfig("compass", false).key_param;
  }

  std::string HashesUrl() {
    safe_browsing::V5::SearchHashesRequest request;
    return safe_browsing::v5_search_hashes_util::GetResourceUrl(&request);
  }
};

// The lists and the hashes are asked for with Compass's key; the other
// Google services still have none.
TEST_F(SafeBrowsingApiKeyTest, OnlySafeBrowsingGetsTheKey) {
  const std::string upstream = google_apis::GetAPIKey();
  SetSafeBrowsingApiKey("compass-test-key");
  EXPECT_EQ(ListsKey(), "compass-test-key");
  EXPECT_THAT(HashesUrl(), testing::EndsWith("&key=compass-test-key"));
  EXPECT_EQ(google_apis::GetAPIKey(), upstream);
  EXPECT_NE(upstream, "compass-test-key");
}

TEST_F(SafeBrowsingApiKeyTest, WithoutOneItsUpstreams) {
  EXPECT_EQ(ListsKey(), google_apis::GetAPIKey());
}

}  // namespace
}  // namespace compass
