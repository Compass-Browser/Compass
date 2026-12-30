// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/renderer/webkit_mse_relay.h"

#include <vector>

#include "base/time/time.h"
#include "media/base/ranges.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::webkit {
namespace {

using Relay = WebKitMseRelay;

std::vector<uint8_t> Bytes(size_t size, uint8_t value) {
  return std::vector<uint8_t>(size, value);
}

TEST(WebKitMseRelayTest, MediaSeen) {
  Relay audio;
  audio.OnAddId("1", "audio/mp4", "mp4a.40.2");
  EXPECT_EQ(Relay::MediaSeen(), mojom::ProtectedMedia::kAudio);
  // A moving cover beside it.
  Relay cover;
  cover.OnAddId("1", "video/mp4", "avc1.64001f");
  EXPECT_EQ(Relay::MediaSeen(), mojom::ProtectedMedia::kAudio);

  Relay video;
  video.OnAddId("1", "video/mp4", "avc1.64001f");
  video.OnAddId("2", "audio/mp4", "mp4a.40.2");
  EXPECT_EQ(Relay::MediaSeen(), mojom::ProtectedMedia::kVideo);

  Relay next;
  next.OnAddId("1", "audio/mp4", "mp4a.40.2");
  EXPECT_EQ(Relay::MediaSeen(), mojom::ProtectedMedia::kAudio);
  Relay both;
  both.OnAddId("1", "video/mp4", "avc1.64001f, mp4a.40.2");
  EXPECT_EQ(Relay::MediaSeen(), mojom::ProtectedMedia::kVideo);
}

TEST(WebKitMseRelayTest, KeepsOpsInOrderUntilAttached) {
  Relay relay;
  relay.OnAddId("1", "video/mp4", "avc1.64001f");
  relay.OnSetDuration(10);
  relay.OnRemove("1", base::Seconds(1), base::Seconds(2));
  relay.OnMarkEndOfStream(false);

  std::vector<Relay::Op> ops = relay.TakeCachedOpsForTesting();
  ASSERT_EQ(ops.size(), 4u);
  ASSERT_TRUE(std::holds_alternative<Relay::AddSourceBuffer>(ops[0]));
  EXPECT_EQ(std::get<Relay::AddSourceBuffer>(ops[0]).codecs, "avc1.64001f");
  EXPECT_EQ(std::get<Relay::SetDuration>(ops[1]).duration, 10);
  EXPECT_EQ(std::get<Relay::Remove>(ops[2]).end, base::Seconds(2));
  EXPECT_FALSE(std::get<Relay::MarkEndOfStream>(ops[3]).error);
}

// One appendBuffer() is one Append, with the offset and window of the first
// parser run; Blink can run the parser several times for it.
TEST(WebKitMseRelayTest, AppendTakesTheFirstParserRunsOffset) {
  Relay relay;
  relay.OnAddId("1", "video/mp4", "");
  relay.OnAppendToParseBuffer("1", Bytes(3, 1));
  relay.OnRunSegmentParserLoop("1", base::Seconds(0), base::TimeDelta::Max(),
                               base::Seconds(5));
  relay.OnRunSegmentParserLoop("1", base::Seconds(0), base::TimeDelta::Max(),
                               base::Seconds(7));

  std::vector<Relay::Op> ops = relay.TakeCachedOpsForTesting();
  ASSERT_EQ(ops.size(), 2u);
  const auto& append = std::get<Relay::Append>(ops[1]);
  EXPECT_EQ(append.data, Bytes(3, 1));
  EXPECT_EQ(append.timestamp_offset, base::Seconds(5));
  EXPECT_TRUE(append.window_end.is_max());
}

TEST(WebKitMseRelayTest, AbortDropsBytesNotYetParsed) {
  Relay relay;
  relay.OnAddId("1", "video/mp4", "");
  relay.OnAppendToParseBuffer("1", Bytes(3, 1));
  relay.OnResetParserState("1");
  relay.OnRunSegmentParserLoop("1", base::TimeDelta(), base::TimeDelta::Max(),
                               base::TimeDelta());

  std::vector<Relay::Op> ops = relay.TakeCachedOpsForTesting();
  ASSERT_EQ(ops.size(), 2u);
  EXPECT_TRUE(std::holds_alternative<Relay::ResetParserState>(ops[1]));
}

// What Chromium evicted is removed from WebKit too.
TEST(WebKitMseRelayTest, EvictionBecomesRemoves) {
  Relay relay;
  media::Ranges<base::TimeDelta> before;
  before.Add(base::Seconds(0), base::Seconds(10));
  before.Add(base::Seconds(20), base::Seconds(30));
  media::Ranges<base::TimeDelta> after;
  after.Add(base::Seconds(4), base::Seconds(10));
  after.Add(base::Seconds(20), base::Seconds(25));
  relay.OnEvicted("1", before, after);

  std::vector<Relay::Op> ops = relay.TakeCachedOpsForTesting();
  ASSERT_EQ(ops.size(), 2u);
  EXPECT_EQ(std::get<Relay::Remove>(ops[0]).start, base::Seconds(0));
  EXPECT_EQ(std::get<Relay::Remove>(ops[0]).end, base::Seconds(4));
  EXPECT_EQ(std::get<Relay::Remove>(ops[1]).start, base::Seconds(25));
  EXPECT_EQ(std::get<Relay::Remove>(ops[1]).end, base::Seconds(30));
}

// Before a renderer attaches, appends are kept up to a bound per
// SourceBuffer: the oldest go first, except the first (the init segment).
TEST(WebKitMseRelayTest, CacheIsBoundedAndKeepsTheFirstAppend) {
  Relay relay;
  const size_t quarter = Relay::kMaxCachedBytesPerSourceBuffer / 4;
  relay.OnAddId("1", "video/mp4", "");
  relay.OnAddId("2", "audio/mp4", "");
  for (uint8_t i = 0; i < 6; ++i) {
    relay.OnAppendToParseBuffer("1", Bytes(quarter, i));
    relay.OnRunSegmentParserLoop("1", base::TimeDelta(),
                                 base::TimeDelta::Max(), base::TimeDelta());
  }
  relay.OnAppendToParseBuffer("2", Bytes(10, 9));
  relay.OnRunSegmentParserLoop("2", base::TimeDelta(), base::TimeDelta::Max(),
                               base::TimeDelta());
  EXPECT_EQ(relay.cached_bytes_for_testing("1"), 4 * quarter);
  EXPECT_EQ(relay.cached_bytes_for_testing("2"), 10u);

  std::vector<uint8_t> kept;
  for (const auto& op : relay.TakeCachedOpsForTesting()) {
    if (const auto* append = std::get_if<Relay::Append>(&op);
        append && append->id == "1") {
      kept.push_back(append->data[0]);
    }
  }
  EXPECT_EQ(kept, (std::vector<uint8_t>{0, 3, 4, 5}));
}

// Relays that wait for the browser's answers: let go when the last answer
// comes and none was yes; kept from the first yes on. (The answers are the
// process's, so this is one test.)
TEST(WebKitMseRelayTest, KeptUntilTheSiteIsKnown) {
  const std::vector<uint8_t> bytes(10);
  auto append = [&](WebKitMseRelay& relay) {
    relay.OnAppendToParseBuffer("a", bytes);
    relay.OnRunSegmentParserLoop("a", base::TimeDelta(),
                                 base::TimeDelta::Max(), base::TimeDelta());
  };
  WebKitMseRelay::OnSiteAsked();
  WebKitMseRelay::OnSiteAsked();
  auto relay = WebKitMseRelay::CreateUntilAnswered();
  append(*relay);
  WebKitMseRelay::OnSiteAnswered(false);
  EXPECT_EQ(relay->cached_bytes_for_testing("a"), 10u);
  WebKitMseRelay::OnSiteAnswered(false);
  append(*relay);
  EXPECT_EQ(relay->cached_bytes_for_testing("a"), 0u);
  EXPECT_TRUE(relay->TakeCachedOpsForTesting().empty());

  // Its demuxer made after the answer.
  auto late = WebKitMseRelay::CreateUntilAnswered();
  append(*late);
  EXPECT_EQ(late->cached_bytes_for_testing("a"), 0u);

  WebKitMseRelay::OnSiteAsked();
  auto wanted = WebKitMseRelay::CreateUntilAnswered();
  WebKitMseRelay::OnSiteAnswered(true);
  WebKitMseRelay::OnSiteAsked();
  WebKitMseRelay::OnSiteAnswered(false);
  append(*wanted);
  EXPECT_EQ(wanted->cached_bytes_for_testing("a"), 10u);
}

}  // namespace
}  // namespace compass::webkit
