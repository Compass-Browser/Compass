// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Links and files other people send: shared Boosts and room invites.

#include <optional>
#include <string>
#include <vector>

#include "base/base64url.h"
#include "compass/browser/boosts/boost_share.h"
#include "compass/components/sync/rooms/room_invite_link.h"
#include "net/base/url_util.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/fuzztest/src/fuzztest/fuzztest.h"
#include "url/gurl.h"

namespace compass {
namespace {

// What's accepted can be shared again, and is the same Boost then.
void SharedBoostJson(const std::string &json) {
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
FUZZ_TEST(LinksFuzzTest, SharedBoostJson)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        R"({"v":1,"name":"A","match":"example.com","css":"a{color:red}"})",
        R"({"v":1,"name":"B","match":"*.example.com","js":"let a","js_world":"page"})",
        R"({"v":2,"name":"C","match":"example.com"})",
    }));

void SharedBoostFragment(const std::string &fragment) {
  (void)boosts::DecodeShareFragment(fragment);
}
FUZZ_TEST(LinksFuzzTest, SharedBoostFragment)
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
void ShareFragmentFromUrl(const std::string &text) {
  const GURL url(text);
  if (boosts::ShareFragmentFromUrl(url)) {
    EXPECT_TRUE(url.SchemeIs("https"));
    EXPECT_TRUE(url.DomainIs("compassbrowser.org"));
  }
}
FUZZ_TEST(LinksFuzzTest, ShareFragmentFromUrl)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds({
        "https://compassbrowser.org/boost#abc",
        "https://www.compassbrowser.org/boost.html#abc",
    }));

// An accepted invite keeps the format's limits, and encodes to a link that
// reads the same.
void InviteLink(const std::string &text) {
  const std::optional<sync::rooms::InviteLink> link =
      sync::rooms::ParseInviteLink(text);
  if (!link) {
    return;
  }
  EXPECT_LE(link->invite_id.size(), sync::rooms::kMaxInviteIdSize);
  EXPECT_LE(link->name.size(), sync::rooms::kMaxRoomNameSize);
  const GURL server(link->server_url);
  EXPECT_TRUE(server.SchemeIs("https") ||
              (server.SchemeIs("http") && net::IsLocalhost(server)));
  EXPECT_FALSE(server.has_username());
  const std::optional<std::string> again = sync::rooms::EncodeInviteLink(*link);
  ASSERT_TRUE(again);
  EXPECT_EQ(link, sync::rooms::ParseInviteLink(*again));
}

std::vector<std::string> InviteSeeds() {
  sync::rooms::InviteLink link;
  link.server_url = "https://sync.example.com";
  link.invite_id = "abc_-1";
  link.epoch = 1;
  link.name = "Trip";
  std::vector<std::string> seeds;
  if (auto text = sync::rooms::EncodeInviteLink(link)) {
    seeds.push_back(*text);
  }
  return seeds;
}
FUZZ_TEST(LinksFuzzTest, InviteLink)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds(InviteSeeds));

// The same with the base64 done, so changes reach the JSON.
void InviteLinkJson(const std::string &json) {
  std::string payload;
  base::Base64UrlEncode(json, base::Base64UrlEncodePolicy::OMIT_PADDING,
                        &payload);
  InviteLink(sync::rooms::kInviteLinkPrefix + payload);
}
FUZZ_TEST(LinksFuzzTest, InviteLinkJson)
    .WithDomains(fuzztest::Arbitrary<std::string>().WithSeeds([] {
      sync::rooms::InviteLink link;
      link.server_url = "https://sync.example.com";
      link.invite_id = "abc_-1";
      link.epoch = 1;
      link.name = "Trip";
      std::vector<std::string> seeds;
      if (auto json = sync::rooms::InviteLinkJson(link)) {
        seeds.push_back(*json);
      }
      return seeds;
    }));

} // namespace
} // namespace compass
