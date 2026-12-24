// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Shared Boosts: the links and files people send.

#include <string>
#include <vector>

#include "compass/browser/boosts/boost_share.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/fuzztest/src/fuzztest/fuzztest.h"
#include "url/gurl.h"

namespace compass {
namespace {

// What's accepted can be shared again, and is the same Boost then.
void SharedBoostJson(const std::string& json) {
  const auto boost = boosts::ParseSharedJson(json);
  if (!boost.has_value()) {
    EXPECT_FALSE(boost.error().message.empty());
    return;
  }
  EXPECT_TRUE(boost->id.empty());
  const std::string again = boosts::ToSharedJson(*boost, /*pretty=*/false);
  const auto second = boosts::ParseSharedJson(again);
  ASSERT_TRUE(second.has_value()) << second.error().message;
  EXPECT_EQ(again, boosts::ToSharedJson(*second, /*pretty=*/false));
}
FUZZ_TEST(BoostsFuzzTest, SharedBoostJson)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        R"({"v":1,"name":"A","match":"example.com","css":"a{color:red}"})",
        R"({"v":1,"name":"B","match":"*.example.com","js":"let a","js_world":"page"})",
        R"({"v":2,"name":"C","match":"example.com"})",
    }));

void SharedBoostFragment(const std::string& fragment) {
  (void)boosts::DecodeShareFragment(fragment);
}
FUZZ_TEST(BoostsFuzzTest, SharedBoostFragment)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds([] {
      std::vector<std::string> seeds;
      const auto boost = boosts::ParseSharedJson(
          R"({"v":1,"name":"A","match":"example.com","css":"a{color:red}"})");
      if (boost.has_value()) {
        seeds.push_back(boosts::EncodeShareFragment(*boost));
      }
      return seeds;
    }));

// Only our own page's links share a Boost.
void ShareFragmentFromUrl(const std::string& text) {
  const GURL url(text);
  if (boosts::ShareFragmentFromUrl(url)) {
    EXPECT_TRUE(url.SchemeIs("https"));
    EXPECT_TRUE(url.DomainIs("compassbrowser.org"));
  }
}
FUZZ_TEST(BoostsFuzzTest, ShareFragmentFromUrl)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        "https://compassbrowser.org/boost#abc",
        "https://www.compassbrowser.org/boost.html#abc",
    }));

}  // namespace
}  // namespace compass
