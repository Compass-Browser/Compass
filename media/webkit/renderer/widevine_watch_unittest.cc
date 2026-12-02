// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/renderer/widevine_watch.h"

#include <optional>

#include "base/test/task_environment.h"
#include "compass/media/webkit/public/mojom/webkit_player.mojom.h"
#include "base/functional/callback_helpers.h"
#include "media/base/cdm_callback_promise.h"
#include "media/base/cdm_key_information.h"
#include "media/base/cdm_promise.h"
#include "media/base/mock_filters.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::webkit {
namespace {

using Failure = mojom::WidevineFailure;

class WidevineWatchTest : public testing::Test {
 protected:
  // A CDM's watch, in the test's one frame.
  scoped_refptr<WidevineWatch> MakeWatch() {
    if (!frame_) {
      frame_ = base::MakeRefCounted<WidevineFrame>(base::BindOnce(
          [](std::optional<Failure>* out, int* count, Failure failure) {
            *out = failure;
            ++*count;
          },
          &reported_, &count_));
    }
    return base::MakeRefCounted<WidevineWatch>(frame_);
  }

  static media::CdmKeysInfo Keys(
      std::vector<media::CdmKeyInformation::KeyStatus> statuses) {
    media::CdmKeysInfo keys;
    for (auto status : statuses) {
      keys.push_back(std::make_unique<media::CdmKeyInformation>(
          "key", status, /*system_code=*/0));
    }
    return keys;
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  scoped_refptr<WidevineFrame> frame_;
  std::optional<Failure> reported_;
  int count_ = 0;
};

TEST_F(WidevineWatchTest, KeySystems) {
  EXPECT_TRUE(IsWidevineKeySystem("com.widevine.alpha"));
  EXPECT_TRUE(IsWidevineKeySystem("com.widevine.alpha.experiment"));
  EXPECT_FALSE(IsWidevineKeySystem("com.widevine.alphabet"));
  EXPECT_FALSE(IsWidevineKeySystem("com.apple.fps"));
  EXPECT_FALSE(IsWidevineKeySystem("org.w3.clearkey"));
}

TEST_F(WidevineWatchTest, UsableKeysInTime) {
  auto watch = MakeWatch();
  watch->OnLicenceRequest("s1");
  task_environment_.FastForwardBy(base::Seconds(9));
  watch->OnKeysChange("s1", Keys({media::CdmKeyInformation::USABLE}));
  task_environment_.FastForwardBy(base::Minutes(1));
  EXPECT_FALSE(reported_);
}

// The licence server refused, so the page never passed a licence on.
TEST_F(WidevineWatchTest, NoLicenceIn10Seconds) {
  auto watch = MakeWatch();
  watch->OnLicenceRequest("s1");
  task_environment_.FastForwardBy(base::Seconds(9));
  EXPECT_FALSE(reported_);
  task_environment_.FastForwardBy(base::Seconds(1));
  EXPECT_EQ(reported_, Failure::kNoLicence);
}

TEST_F(WidevineWatchTest, PendingKeysKeepWaiting) {
  auto watch = MakeWatch();
  watch->OnLicenceRequest("s1");
  watch->OnKeysChange("s1",
                      Keys({media::CdmKeyInformation::KEY_STATUS_PENDING}));
  task_environment_.FastForwardBy(base::Seconds(10));
  EXPECT_EQ(reported_, Failure::kNoLicence);
}

// No Verified Media Path: the HD keys are restricted, even with SD usable.
TEST_F(WidevineWatchTest, RestrictedKeys) {
  auto watch = MakeWatch();
  watch->OnLicenceRequest("s1");
  watch->OnKeysChange("s1",
                      Keys({media::CdmKeyInformation::USABLE,
                            media::CdmKeyInformation::OUTPUT_RESTRICTED}));
  EXPECT_EQ(reported_, Failure::kKeysRestricted);
}

TEST_F(WidevineWatchTest, LicenceRefused) {
  auto watch = MakeWatch();
  watch->OnUpdateRejected();
  EXPECT_EQ(reported_, Failure::kLicenceRefused);
}

// One session closed while waiting for its licence could be a player's probe.
TEST_F(WidevineWatchTest, OneClosedSessionIsNotAFailure) {
  auto watch = MakeWatch();
  watch->OnLicenceRequest("s1");
  watch->OnClosed("s1");
  task_environment_.FastForwardBy(base::Minutes(1));
  EXPECT_FALSE(reported_);
}

// Netflix without VMP: its licence server refuses, so the page closes the
// session without calling update() and tries again with a new CDM.
TEST_F(WidevineWatchTest, SessionsClosedWithoutALicence) {
  auto first = MakeWatch();
  first->OnLicenceRequest("s1");
  first->OnClosed("s1");
  EXPECT_FALSE(reported_);
  auto second = MakeWatch();
  second->OnLicenceRequest("s2");
  second->OnClosed("s2");
  EXPECT_EQ(reported_, Failure::kLicenceRefused);
}

// Closed after its keys came (playback over): not a failure.
TEST_F(WidevineWatchTest, ClosedAfterUsableKeys) {
  auto watch = MakeWatch();
  for (const char* id : {"s1", "s2", "s3"}) {
    watch->OnLicenceRequest(id);
    watch->OnKeysChange(id, Keys({media::CdmKeyInformation::USABLE}));
    watch->OnClosed(id);
  }
  task_environment_.FastForwardBy(base::Minutes(1));
  EXPECT_FALSE(reported_);
}

TEST_F(WidevineWatchTest, ReportsOnce) {
  auto watch = MakeWatch();
  watch->OnLicenceRequest("s1");
  watch->OnLicenceRequest("s2");
  watch->OnUpdateRejected();
  watch->OnKeysChange("s2", Keys({media::CdmKeyInformation::INTERNAL_ERROR}));
  task_environment_.FastForwardBy(base::Minutes(1));
  EXPECT_EQ(reported_, Failure::kLicenceRefused);
  EXPECT_EQ(count_, 1);
}

// The wrapped CDM's UpdateSession() reports a rejection and passes it on;
// the rest goes straight to the page's CDM.
TEST_F(WidevineWatchTest, WrappedCdm) {
  auto mock = base::MakeRefCounted<testing::NiceMock<media::MockCdm>>();
  media::MockCdmContext cdm_context;
  ON_CALL(*mock, GetCdmContext()).WillByDefault(testing::Return(&cdm_context));
  auto watch = MakeWatch();
  scoped_refptr<media::ContentDecryptionModule> cdm = watch->WrapCdm(mock);

  bool rejected = false;
  EXPECT_CALL(*mock, UpdateSession("s1", testing::_, testing::_))
      .WillOnce([](const std::string&, const std::vector<uint8_t>&,
                   std::unique_ptr<media::SimpleCdmPromise> promise) {
        promise->reject(media::CdmPromise::Exception::NOT_SUPPORTED_ERROR, 0,
                        "refused");
      });
  cdm->UpdateSession(
      "s1", {1, 2, 3},
      std::make_unique<media::CdmCallbackPromise<>>(
          base::DoNothing(),
          base::BindOnce([](bool* out, media::CdmPromise::Exception, uint32_t,
                            const std::string&) { *out = true; },
                         &rejected)));
  EXPECT_TRUE(rejected);
  EXPECT_EQ(reported_, Failure::kLicenceRefused);
  EXPECT_EQ(cdm->GetCdmContext(), &cdm_context);
}

}  // namespace
}  // namespace compass::webkit
