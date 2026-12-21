// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/compass_reports/analytics.h"

#include "base/json/json_reader.h"
#include "base/test/task_environment.h"
#include "components/prefs/testing_pref_service.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "services/network/test/test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::reports {
namespace {

constexpr char kPingUrl[] = "https://metrics.compassbrowser.org/v1/ping";

class CompassAnalyticsTest : public testing::Test {
 protected:
  CompassAnalyticsTest() {
    RegisterAnalyticsPrefs(local_state_.registry());
    service_ = std::make_unique<AnalyticsService>(
        local_state_,
        base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
            &factory_),
        MakeClientInfo("143.0.7499.40", "stable", "en-US"),
        base::BindRepeating([] {
          FeatureStates states;
          states.spaces = 3;
          states.adblock_enabled = true;
          return states;
        }));
    service_->SetSentCallbackForTesting(
        base::BindRepeating(&CompassAnalyticsTest::OnSent,
                            base::Unretained(this)));
  }

  void OnSent(bool ok) { sent_.push_back(ok); }

  // The pings sent so far, parsed.
  std::vector<base::DictValue> Pings() {
    std::vector<base::DictValue> pings;
    for (const auto& p : *factory_.pending_requests()) {
      if (p.request.url == GURL(kPingUrl)) {
        pings.push_back(*base::JSONReader::ReadDict(
            network::GetUploadData(p.request), base::JSON_PARSE_RFC));
      }
    }
    return pings;
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  TestingPrefServiceSimple local_state_;
  network::TestURLLoaderFactory factory_;
  std::unique_ptr<AnalyticsService> service_;
  std::vector<bool> sent_;
};

TEST_F(CompassAnalyticsTest, OffSendsAndCountsNothing) {
  CountFeature(local_state_, kFeaturePeekOpens);
  CountCrash(local_state_);
  service_->Start(base::Minutes(1));
  task_environment_.FastForwardBy(base::Days(3));
  EXPECT_EQ(factory_.NumPending(), 0);
  EXPECT_TRUE(local_state_.GetDict(prefs::kAnalyticsCounts).empty());
  EXPECT_EQ(local_state_.GetInteger(prefs::kAnalyticsCrashes), 0);
}

TEST_F(CompassAnalyticsTest, OncePerDayWithWhatWasCounted) {
  local_state_.SetBoolean(prefs::kAnalyticsEnabled, true);
  CountFeature(local_state_, kFeaturePeekOpens);
  CountFeature(local_state_, kFeaturePeekOpens);
  CountFeature(local_state_, "url");  // not a count: ignored
  CountFeature(local_state_, kUseFindOpens);
  CountSettingsOpen(local_state_);
  CountSettingsPane(local_state_, "privacy");
  CountSettingsChange(local_state_, "privacy");
  CountSettingsChange(local_state_, "nowhere");  // not a pane: ignored
  CountCrash(local_state_);
  service_->Start(base::Minutes(1));
  task_environment_.FastForwardBy(base::Minutes(2));
  std::vector<base::DictValue> pings = Pings();
  ASSERT_EQ(pings.size(), 1u);
  EXPECT_EQ(pings[0].FindIntByDottedPath("features.peek_opens"), 2);
  EXPECT_EQ(pings[0].FindIntByDottedPath("features.spaces"), 3);
  EXPECT_EQ(pings[0].FindBoolByDottedPath("features.adblock_enabled"), true);
  EXPECT_EQ(pings[0].FindInt("crashes"), 1);
  EXPECT_FALSE(pings[0].FindDict("features")->contains("url"));
  EXPECT_EQ(pings[0].FindIntByDottedPath("uses.find_opens"), 1);
  EXPECT_EQ(pings[0].FindIntByDottedPath("settings.opens"), 1);
  EXPECT_EQ(pings[0].FindIntByDottedPath("settings.panes.privacy"), 1);
  EXPECT_EQ(pings[0].FindIntByDottedPath("settings.changes.privacy"), 1);
  EXPECT_FALSE(pings[0].FindDictByDottedPath("settings.changes")
                   ->contains("nowhere"));
  // Counted from scratch for the next one.
  EXPECT_TRUE(local_state_.GetDict(prefs::kAnalyticsCounts).empty());

  factory_.SimulateResponseForPendingRequest(kPingUrl, R"({"ok":true})");
  EXPECT_EQ(sent_, std::vector<bool>{true});
  EXPECT_NE(local_state_.GetString(prefs::kAnalyticsLastPing).find("peek_opens"),
            std::string::npos);

  // The hourly checks don't send again today.
  service_->MaybeSend();
  task_environment_.FastForwardBy(base::Hours(3));
  EXPECT_EQ(factory_.NumPending(), 0);
}

TEST_F(CompassAnalyticsTest, AFailedPingIsntRetriedTheSameDay) {
  local_state_.SetBoolean(prefs::kAnalyticsEnabled, true);
  service_->MaybeSend();
  factory_.SimulateResponseForPendingRequest(kPingUrl, "", net::HTTP_TOO_MANY_REQUESTS);
  EXPECT_EQ(sent_, std::vector<bool>{false});
  EXPECT_TRUE(local_state_.GetString(prefs::kAnalyticsLastPing).empty());
  service_->MaybeSend();
  EXPECT_EQ(factory_.NumPending(), 0);
}

TEST_F(CompassAnalyticsTest, TurningOffClearsWhatWasCounted) {
  local_state_.SetBoolean(prefs::kAnalyticsEnabled, true);
  CountFeature(local_state_, kFeatureTranslations);
  CountCrash(local_state_);
  local_state_.SetString(prefs::kAnalyticsLastPing, "{}");
  local_state_.SetBoolean(prefs::kAnalyticsEnabled, false);
  EXPECT_TRUE(local_state_.GetDict(prefs::kAnalyticsCounts).empty());
  EXPECT_EQ(local_state_.GetInteger(prefs::kAnalyticsCrashes), 0);
  EXPECT_TRUE(local_state_.GetString(prefs::kAnalyticsLastPing).empty());
}

TEST_F(CompassAnalyticsTest, ChoosingInSettingsAnswersTheQuestion) {
  EXPECT_FALSE(local_state_.GetBoolean(prefs::kAnalyticsAsked));
  local_state_.SetBoolean(prefs::kAnalyticsEnabled, true);
  EXPECT_TRUE(local_state_.GetBoolean(prefs::kAnalyticsAsked));
}

TEST_F(CompassAnalyticsTest, NextPingIsWhatWouldBeSent) {
  local_state_.SetBoolean(prefs::kAnalyticsEnabled, true);
  CountFeature(local_state_, kFeatureCommandBarOpens);
  base::DictValue next = service_->NextPing();
  EXPECT_EQ(next.FindIntByDottedPath("features.command_bar_opens"), 1);
  EXPECT_EQ(*next.FindStringByDottedPath("client.language"), "en");
  EXPECT_EQ(factory_.NumPending(), 0);
}

}  // namespace
}  // namespace compass::reports
