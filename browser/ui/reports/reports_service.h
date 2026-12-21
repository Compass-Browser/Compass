// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_REPORTS_REPORTS_SERVICE_H_
#define COMPASS_BROWSER_UI_REPORTS_REPORTS_SERVICE_H_

#include <memory>
#include <optional>
#include <string_view>

#include "base/no_destructor.h"
#include "base/values.h"
#include "compass/components/compass_reports/report_format.h"

class BrowserWindowInterface;

namespace compass {

namespace reports {
class AnalyticsService;
class ReportUploader;
}  // namespace reports

// The browser's side of analytics, feedback and crash reports
// (docs/design/analytics.md): the daily ping's schedule and current
// states, and the uploader the feedback form and crash prompt send with.
// One for the browser process, made on first use; UI thread only.
class ReportsService {
 public:
  static ReportsService& Get();

  ReportsService(const ReportsService&) = delete;
  ReportsService& operator=(const ReportsService&) = delete;

  // Called once the first normal window is up (onboarding.cc): starts the
  // daily ping's schedule.
  void Start();

  // This app, as reports name it.
  const reports::ClientInfo& client() const { return client_; }

  // The ping as it would be sent now ("See what's sent").
  base::DictValue NextPing();

  reports::ReportUploader& uploader() { return *uploader_; }

 private:
  friend class base::NoDestructor<ReportsService>;
  ReportsService();
  ~ReportsService();

  reports::FeatureStates CurrentStates();
  void AddMoreStates(reports::FeatureStates& states);
  void OnDefaultBrowser(bool is_default);

  const reports::ClientInfo client_;
  std::unique_ptr<reports::ReportUploader> uploader_;
  std::unique_ptr<reports::AnalyticsService> analytics_;
  bool started_ = false;
  // Checked off the UI thread at Start(); unknown until then.
  std::optional<bool> default_browser_;
};

// Counts one use of |feature| (reports::kDayCounts) for the next ping, if
// analytics is on.
void CountFeatureUse(std::string_view feature);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_REPORTS_REPORTS_SERVICE_H_
