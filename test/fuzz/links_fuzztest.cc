// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The links that invite to a room.

#include <optional>
#include <string>
#include <vector>

#include "base/base64url.h"
#include "compass/components/sync/rooms/room_invite_link.h"
#include "net/base/url_util.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/fuzztest/src/fuzztest/fuzztest.h"
#include "url/gurl.h"

namespace compass {
namespace {

// An accepted invite keeps the format's limits, and encodes to a link that
// reads the same.
void InviteLink(const std::string& text) {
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
void InviteLinkJson(const std::string& json) {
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

}  // namespace
}  // namespace compass
