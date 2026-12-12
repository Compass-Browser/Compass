// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/history/history_retention.h"

#include "base/functional/bind.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "components/history/core/browser/history_service.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/prefs/pref_service.h"

namespace compass::history {

bool IsValidKeepDays(int days) {
  return days == kKeepDaysDefault || days == kKeepDaysYear ||
         days == kKeepDaysForever;
}

base::TimeDelta ExpireThresholdForKeepDays(int days) {
  if (days == kKeepDaysForever) {
    return base::Days(365 * 200);
  }
  return base::Days(IsValidKeepDays(days) ? days : kKeepDaysDefault);
}

HistoryRetention::HistoryRetention(Profile* profile,
                                   ::history::HistoryService* history)
    : profile_(profile), history_(history) {
  registrar_.Init(profile->GetPrefs());
  registrar_.Add(prefs::kHistoryKeepDays,
                 base::BindRepeating(&HistoryRetention::Apply,
                                     base::Unretained(this)));
  Apply();
}

HistoryRetention::~HistoryRetention() = default;

void HistoryRetention::Shutdown() {
  registrar_.RemoveAll();
  history_ = nullptr;
}

void HistoryRetention::Apply() {
  if (!history_) {
    return;
  }
  history_->SetExpireThreshold(ExpireThresholdForKeepDays(
      profile_->GetPrefs()->GetInteger(prefs::kHistoryKeepDays)));
}

// static
HistoryRetentionFactory* HistoryRetentionFactory::GetInstance() {
  static base::NoDestructor<HistoryRetentionFactory> instance;
  return instance.get();
}

HistoryRetentionFactory::HistoryRetentionFactory()
    : ProfileKeyedServiceFactory(
          "CompassHistoryRetention",
          ProfileSelections::Builder()
              .WithRegular(ProfileSelection::kOriginalOnly)
              .WithGuest(ProfileSelection::kNone)
              .WithSystem(ProfileSelection::kNone)
              .WithAshInternals(ProfileSelection::kNone)
              .Build()) {
  DependsOn(HistoryServiceFactory::GetInstance());
}

HistoryRetentionFactory::~HistoryRetentionFactory() = default;

std::unique_ptr<KeyedService>
HistoryRetentionFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  Profile* profile = Profile::FromBrowserContext(context);
  ::history::HistoryService* history = HistoryServiceFactory::GetForProfile(
      profile, ServiceAccessType::IMPLICIT_ACCESS);
  if (!history) {
    return nullptr;
  }
  return std::make_unique<HistoryRetention>(profile, history);
}

bool HistoryRetentionFactory::ServiceIsCreatedWithBrowserContext() const {
  // Before history starts expiring (HistoryBackend::InitImpl() takes the
  // threshold set by then).
  return true;
}

bool HistoryRetentionFactory::ServiceIsNULLWhileTesting() const {
  return true;
}

}  // namespace compass::history
