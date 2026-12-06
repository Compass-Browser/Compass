// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/last_active_profiles.h"

#include <set>
#include <string>

#include "base/auto_reset.h"
#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/lifetime/application_lifetime_desktop.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_manager_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "compass/browser/window_sync/window_features.h"

namespace compass {

namespace {

class LastActiveProfiles;
LastActiveProfiles* g_instance = nullptr;

class LastActiveProfiles : public ProfileManagerObserver {
 public:
  LastActiveProfiles(ProfileManager* profile_manager, PrefService* local_state)
      : local_state_(local_state) {
    profile_manager_observation_.Observe(profile_manager);
    registrar_.Init(local_state);
    // ProfileManager writes the list as windows open and close, and as every
    // window starts closing (while they're all still there).
    registrar_.Add(prefs::kProfilesLastActive,
                   base::BindRepeating(&LastActiveProfiles::Update,
                                       base::Unretained(this)));
    closing_subscription_ = chrome::AddClosingAllBrowsersCallback(
        base::BindRepeating(&LastActiveProfiles::OnClosingAllBrowsers,
                            base::Unretained(this)));
    Update();
  }
  LastActiveProfiles(const LastActiveProfiles&) = delete;
  LastActiveProfiles& operator=(const LastActiveProfiles&) = delete;
  ~LastActiveProfiles() override = default;

  // Once the window is in the browser collection, or out of it: one update
  // for a burst of changes.
  void OnWindowShownOrHidden() {
    if (update_pending_) {
      return;
    }
    update_pending_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&LastActiveProfiles::UpdateAfterChange,
                                  weak_factory_.GetWeakPtr()));
  }

  // ProfileManagerObserver:
  void OnProfileManagerDestroying() override {
    profile_manager_observation_.Reset();
    g_instance = nullptr;
    delete this;
  }

 private:
  void OnClosingAllBrowsers(bool closing) { closing_all_ = closing; }

  void UpdateAfterChange() {
    update_pending_ = false;
    // As ProfileManager, which stops writing then: the list stays the one
    // from before the windows started closing.
    if (closing_all_ || browser_shutdown::IsTryingToQuit()) {
      return;
    }
    Update();
  }

  void Update() {
    if (updating_) {
      return;
    }
    // Profiles with a window ProfileManager counts, and those with one the
    // person sees.
    std::set<std::string> with_window;
    std::set<std::string> shown;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          Profile* profile = browser->GetProfile();
          if (profile->IsOffTheRecord() ||
              browser->GetType() == BrowserWindowInterface::TYPE_APP) {
            return true;
          }
          const std::string name = profile->GetBaseName().AsUTF8Unsafe();
          with_window.insert(name);
          WindowFeatures* features = WindowFeatures::From(browser);
          if (!features ||
              (!features->is_parking_window() && !features->swapped_away())) {
            shown.insert(name);
          }
          return true;
        });

    const base::ListValue& current =
        local_state_->GetList(prefs::kProfilesLastActive);
    base::ListValue updated;
    for (const base::Value& entry : current) {
      const std::string* name = entry.GetIfString();
      if (name && with_window.contains(*name) && !shown.contains(*name)) {
        removed_.insert(*name);
        continue;
      }
      updated.Append(entry.Clone());
    }
    // Profiles taken out that show a window again, while ProfileManager still
    // counts them (it doesn't write when a hidden window shows).
    for (auto it = removed_.begin(); it != removed_.end();) {
      if (!with_window.contains(*it)) {
        it = removed_.erase(it);
        continue;
      }
      if (shown.contains(*it)) {
        if (!updated.contains(*it)) {
          updated.Append(*it);
        }
        it = removed_.erase(it);
        continue;
      }
      ++it;
    }
    if (updated == current) {
      return;
    }
    base::AutoReset<bool> updating(&updating_, true);
    ScopedListPrefUpdate update(local_state_, prefs::kProfilesLastActive);
    update.Get() = std::move(updated);
  }

  const raw_ptr<PrefService> local_state_;
  PrefChangeRegistrar registrar_;
  base::CallbackListSubscription closing_subscription_;
  base::ScopedObservation<ProfileManager, ProfileManagerObserver>
      profile_manager_observation_{this};
  // Profiles this took out of the list that ProfileManager still counts.
  std::set<std::string> removed_;
  bool closing_all_ = false;
  bool updating_ = false;
  bool update_pending_ = false;
  base::WeakPtrFactory<LastActiveProfiles> weak_factory_{this};
};

}  // namespace

void WatchLastActiveProfiles() {
  if (g_instance || !g_browser_process ||
      !g_browser_process->profile_manager() ||
      !g_browser_process->local_state()) {
    return;
  }
  g_instance = new LastActiveProfiles(g_browser_process->profile_manager(),
                                      g_browser_process->local_state());
}

void OnWindowShownOrHidden() {
  if (g_instance) {
    g_instance->OnWindowShownOrHidden();
  }
}

}  // namespace compass
