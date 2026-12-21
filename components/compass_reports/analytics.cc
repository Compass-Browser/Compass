// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/compass_reports/analytics.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/rand_util.h"
#include "base/strings/stringprintf.h"
#include "compass/components/compass_reports/report_uploader.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace compass::reports {
namespace {

// The UTC day, "2026-12-20".
std::string Today() {
  base::Time::Exploded now;
  base::Time::Now().UTCExplode(&now);
  return base::StringPrintf("%04d-%02d-%02d", now.year, now.month,
                            now.day_of_month);
}

void ClearCounts(PrefService& local_state) {
  local_state.ClearPref(prefs::kAnalyticsCounts);
  local_state.ClearPref(prefs::kAnalyticsCrashes);
}

}  // namespace

AnalyticsService::AnalyticsService(
    PrefService& local_state,
    scoped_refptr<network::SharedURLLoaderFactory> factory,
    ClientInfo client,
    StatesCallback states)
    : local_state_(local_state),
      client_(std::move(client)),
      states_(std::move(states)),
      uploader_(std::make_unique<ReportUploader>(std::move(factory),
                                                 ReportsServer())) {
  registrar_.Init(&local_state);
  registrar_.Add(prefs::kAnalyticsEnabled,
                 base::BindRepeating(&AnalyticsService::OnEnabledChanged,
                                     base::Unretained(this)));
}

AnalyticsService::~AnalyticsService() = default;

void AnalyticsService::Start(std::optional<base::TimeDelta> first_delay) {
  first_check_.Start(
      FROM_HERE,
      first_delay.value_or(base::RandTimeDelta(base::Minutes(2), base::Minutes(10))),
      base::BindOnce(&AnalyticsService::MaybeSend, base::Unretained(this)));
  hourly_.Start(FROM_HERE, base::Hours(1),
                base::BindRepeating(&AnalyticsService::MaybeSend,
                                    base::Unretained(this)));
}

base::DictValue AnalyticsService::NextPing() const {
  return BuildPing(client_, local_state_->GetDict(prefs::kAnalyticsCounts),
                   states_.Run(),
                   local_state_->GetInteger(prefs::kAnalyticsCrashes));
}

void AnalyticsService::MaybeSend() {
  if (!local_state_->GetBoolean(prefs::kAnalyticsEnabled)) {
    return;
  }
  const std::string today = Today();
  if (local_state_->GetString(prefs::kAnalyticsLastDay) == today) {
    return;
  }
  // Today's, whatever happens to it: a ping is never sent twice a day.
  local_state_->SetString(prefs::kAnalyticsLastDay, today);
  base::DictValue ping = NextPing();
  ClearCounts(*local_state_);
  std::string json = ToPrettyJson(ping);
  uploader_->SendPing(ping, base::BindOnce(&AnalyticsService::OnSent,
                                           weak_factory_.GetWeakPtr(),
                                           std::move(json)));
}

void AnalyticsService::OnSent(std::string json, bool ok) {
  if (ok && local_state_->GetBoolean(prefs::kAnalyticsEnabled)) {
    local_state_->SetString(prefs::kAnalyticsLastPing, json);
  }
  if (sent_for_testing_) {
    sent_for_testing_.Run(ok);
  }
}

void AnalyticsService::OnEnabledChanged() {
  // A choice made anywhere (Settings, the welcome) answers the question, so
  // an install that turned it on or off itself isn't asked later.
  local_state_->SetBoolean(prefs::kAnalyticsAsked, true);
  if (!local_state_->GetBoolean(prefs::kAnalyticsEnabled)) {
    ClearCounts(*local_state_);
    local_state_->ClearPref(prefs::kAnalyticsLastPing);
  }
}

void AnalyticsService::SetSentCallbackForTesting(
    base::RepeatingCallback<void(bool)> done) {
  sent_for_testing_ = std::move(done);
}

}  // namespace compass::reports
