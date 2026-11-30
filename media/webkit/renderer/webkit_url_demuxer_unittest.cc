// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/renderer/webkit_url_demuxer.h"

#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/test/task_environment.h"
#include "media/base/demuxer_stream.h"
#include "media/base/media_track.h"
#include "media/base/media_tracks.h"
#include "media/base/mock_demuxer_host.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"

namespace compass::webkit {
namespace {

using ::testing::NiceMock;

mojom::WebKitPlayerStatePtr State(double duration,
                                  gfx::Size natural_size,
                                  bool have_enough) {
  auto state = mojom::WebKitPlayerState::New();
  state->duration = duration;
  state->natural_size = natural_size;
  state->have_enough = have_enough;
  return state;
}

bool HasStream(media::Demuxer& demuxer, media::DemuxerStream::Type type) {
  for (media::DemuxerStream* stream : demuxer.GetAllStreams()) {
    if (stream->type() == type) {
      return true;
    }
  }
  return false;
}

class WebKitUrlDemuxerTest : public testing::Test {
 protected:
  WebKitUrlDemuxerTest()
      : demuxer_(GURL("https://example.com/title.m3u8"),
                 factory_receiver_.InitWithNewPipeAndPassRemote(),
                 base::DoNothing(),
                 base::BindRepeating(&WebKitUrlDemuxerTest::OnTracks,
                                     base::Unretained(this))) {
    // The player's factory never answers: the receiver is held, unbound.
    demuxer_.Initialize(&host_,
                        base::BindOnce(
                            [](std::optional<media::PipelineStatus>* status,
                               media::PipelineStatus result) {
                              *status = result;
                            },
                            &status_));
  }

  void OnTracks(std::unique_ptr<media::MediaTracks> tracks) {
    for (const auto& track : tracks->tracks()) {
      tracks_.push_back(*track);
    }
  }

  base::test::TaskEnvironment task_environment_;
  std::vector<media::MediaTrack> tracks_;
  mojo::PendingReceiver<mojom::WebKitPlayerFactory> factory_receiver_;
  NiceMock<media::MockDemuxerHost> host_;
  WebKitUrlDemuxer demuxer_;
  std::optional<media::PipelineStatus> status_;
};

TEST_F(WebKitUrlDemuxerTest, WaitsForMetadata) {
  demuxer_.OnPlayerState(*State(std::numeric_limits<double>::quiet_NaN(),
                               gfx::Size(), false));
  EXPECT_FALSE(status_);
}

// WebKit has an HLS title's duration before its video size. A pipeline
// without a video stream never shows a picture (Prime Video played black):
// the demuxer waits for the size.
TEST_F(WebKitUrlDemuxerTest, WaitsForTheVideoSize) {
  EXPECT_CALL(host_, SetDuration(base::Seconds(6)));
  demuxer_.OnPlayerState(*State(6, gfx::Size(), false));
  EXPECT_FALSE(status_);

  demuxer_.OnPlayerState(*State(6, gfx::Size(1280, 720), false));
  ASSERT_TRUE(status_);
  EXPECT_EQ(*status_, media::PIPELINE_OK);
  EXPECT_TRUE(HasStream(demuxer_, media::DemuxerStream::VIDEO));
  EXPECT_TRUE(HasStream(demuxer_, media::DemuxerStream::AUDIO));
  for (media::DemuxerStream* stream : demuxer_.GetAllStreams()) {
    if (stream->type() == media::DemuxerStream::VIDEO) {
      EXPECT_EQ(stream->video_decoder_config().natural_size(),
                gfx::Size(1280, 720));
    }
  }
}

// Enough data and still no size: audio only.
TEST_F(WebKitUrlDemuxerTest, AudioOnlyOnceItHasEnoughData) {
  demuxer_.OnPlayerState(*State(6, gfx::Size(), false));
  EXPECT_FALSE(status_);

  demuxer_.OnPlayerState(*State(6, gfx::Size(), true));
  ASSERT_TRUE(status_);
  EXPECT_EQ(*status_, media::PIPELINE_OK);
  EXPECT_FALSE(HasStream(demuxer_, media::DemuxerStream::VIDEO));
  EXPECT_TRUE(HasStream(demuxer_, media::DemuxerStream::AUDIO));
}

mojom::WebKitAudioTrackPtr AudioTrack(const std::string& id,
                                      const std::string& label,
                                      const std::string& language,
                                      bool enabled) {
  return mojom::WebKitAudioTrack::New(id, label, language, "main", enabled);
}

// The element gets WebKit's audio tracks (HLS renditions) before metadata,
// so it has them instead of a placeholder, and each only once.
TEST_F(WebKitUrlDemuxerTest, GivesTheElementWebKitsAudioTracks) {
  mojom::WebKitPlayerStatePtr state = State(6, gfx::Size(1280, 720), false);
  state->audio_tracks.push_back(AudioTrack("1", "English", "en-us", true));
  state->audio_tracks.push_back(AudioTrack("2", "Italiano", "it-it", false));
  demuxer_.OnPlayerState(*state);
  ASSERT_TRUE(status_);
  ASSERT_EQ(tracks_.size(), 2u);
  EXPECT_EQ(tracks_[0].track_id().value(), "1");
  EXPECT_EQ(tracks_[0].label().value(), "English");
  EXPECT_TRUE(tracks_[0].enabled());
  EXPECT_EQ(tracks_[1].track_id().value(), "2");
  EXPECT_EQ(tracks_[1].language().value(), "it-it");
  EXPECT_FALSE(tracks_[1].enabled());

  state->audio_tracks.push_back(AudioTrack("3", "Deutsch", "de-de", false));
  demuxer_.OnPlayerState(*state);
  ASSERT_EQ(tracks_.size(), 3u);
  EXPECT_EQ(tracks_[2].track_id().value(), "3");
}

TEST_F(WebKitUrlDemuxerTest, LiveIsNotSeekable) {
  EXPECT_CALL(host_, SetDuration(media::kInfiniteDuration));
  demuxer_.OnPlayerState(*State(std::numeric_limits<double>::infinity(),
                               gfx::Size(1280, 720), false));
  ASSERT_TRUE(status_);
  EXPECT_FALSE(demuxer_.IsSeekable());
}

TEST_F(WebKitUrlDemuxerTest, FailsWhenThePlayerFails) {
  demuxer_.OnPlayerError("unsupported URL");
  ASSERT_TRUE(status_);
  EXPECT_EQ(*status_, media::DEMUXER_ERROR_COULD_NOT_OPEN);
}

}  // namespace
}  // namespace compass::webkit
