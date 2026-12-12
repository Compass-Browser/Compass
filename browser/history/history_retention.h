// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_HISTORY_HISTORY_RETENTION_H_
#define COMPASS_BROWSER_HISTORY_HISTORY_RETENTION_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"

class Profile;

namespace history {
class HistoryService;
}

namespace compass::history {

// The "Keep history" setting's choices, in days (compass::prefs::
// kHistoryKeepDays): upstream's 90, a year, or no limit.
inline constexpr int kKeepDaysDefault = 90;
inline constexpr int kKeepDaysYear = 365;
inline constexpr int kKeepDaysForever = 0;

// Whether |days| is one of the choices.
bool IsValidKeepDays(int days);

// How old a visit gets before history deletes it. "Forever" is two
// centuries: before any visit, and still a plain date for the expirer's
// queries.
base::TimeDelta ExpireThresholdForKeepDays(int days);

// Gives the profile's history the setting, at start and on every change
// (docs/design/privacy.md, "Keeping history").
class HistoryRetention : public KeyedService {
 public:
  HistoryRetention(Profile* profile, ::history::HistoryService* history);
  HistoryRetention(const HistoryRetention&) = delete;
  HistoryRetention& operator=(const HistoryRetention&) = delete;
  ~HistoryRetention() override;

  // KeyedService:
  void Shutdown() override;

 private:
  void Apply();

  raw_ptr<Profile> profile_;
  raw_ptr<::history::HistoryService> history_;
  PrefChangeRegistrar registrar_;
};

class HistoryRetentionFactory : public ProfileKeyedServiceFactory {
 public:
  static HistoryRetentionFactory* GetInstance();

 private:
  friend base::NoDestructor<HistoryRetentionFactory>;

  HistoryRetentionFactory();
  ~HistoryRetentionFactory() override;

  // ProfileKeyedServiceFactory:
  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
  bool ServiceIsCreatedWithBrowserContext() const override;
  bool ServiceIsNULLWhileTesting() const override;
};

}  // namespace compass::history

#endif  // COMPASS_BROWSER_HISTORY_HISTORY_RETENTION_H_
