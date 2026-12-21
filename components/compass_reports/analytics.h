// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_COMPONENTS_COMPASS_REPORTS_ANALYTICS_H_
#define COMPASS_COMPONENTS_COMPASS_REPORTS_ANALYTICS_H_

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "compass/components/compass_reports/report_format.h"
#include "components/prefs/pref_change_registrar.h"

class PrefService;

namespace network {
class SharedURLLoaderFactory;
}

// Optional, anonymous analytics (docs/design/analytics.md): off until the
// user turns it on, in the welcome flow or Settings › Privacy.
namespace compass::reports {

class ReportUploader;


// Sends the ping once a UTC day, a few minutes after Start() and then
// checking hourly, while analytics is on. A ping that fails is that day's:
// no retry. Turning analytics off clears what was counted.
class AnalyticsService {
 public:
  using StatesCallback = base::RepeatingCallback<FeatureStates()>;

  AnalyticsService(PrefService& local_state,
                   scoped_refptr<network::SharedURLLoaderFactory> factory,
                   ClientInfo client,
                   StatesCallback states);
  AnalyticsService(const AnalyticsService&) = delete;
  AnalyticsService& operator=(const AnalyticsService&) = delete;
  ~AnalyticsService();

  // Starts the schedule: the first check after |first_delay| (by default
  // two to ten minutes, at random).
  void Start(std::optional<base::TimeDelta> first_delay = std::nullopt);

  // The ping as it would be sent now, for "See what's sent".
  base::DictValue NextPing() const;

  // Sends today's ping if it's due. Called by the timers; public for tests.
  void MaybeSend();

  // For tests: |done| after each attempt.
  void SetSentCallbackForTesting(base::RepeatingCallback<void(bool)> done);

 private:
  void OnEnabledChanged();
  void OnSent(std::string json, bool ok);

  const raw_ref<PrefService> local_state_;
  const ClientInfo client_;
  const StatesCallback states_;
  std::unique_ptr<ReportUploader> uploader_;
  PrefChangeRegistrar registrar_;
  base::OneShotTimer first_check_;
  base::RepeatingTimer hourly_;
  base::RepeatingCallback<void(bool)> sent_for_testing_;
  base::WeakPtrFactory<AnalyticsService> weak_factory_{this};
};

}  // namespace compass::reports

#endif  // COMPASS_COMPONENTS_COMPASS_REPORTS_ANALYTICS_H_
