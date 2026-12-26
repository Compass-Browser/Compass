// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/prefs/compass_prefs.h"

#include <initializer_list>
#include <utility>

#include "base/memory/scoped_refptr.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/persistent_pref_store.h"
#include "components/prefs/pref_notifier_impl.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "components/prefs/testing_pref_store.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass {
namespace {

// The pref store as a profile's at its first start (no Preferences file yet)
// or a later one.
class ProfileStore : public TestingPrefStore {
 public:
  void set_new_profile(bool new_profile) { new_profile_ = new_profile; }

  PrefReadError GetReadError() const override {
    return new_profile_ ? PREF_READ_ERROR_NO_FILE : PREF_READ_ERROR_NONE;
  }

 private:
  ~ProfileStore() override = default;

  bool new_profile_ = false;
};

class ProfilePrefs : public TestingPrefServiceBase<PrefService, PrefRegistry> {
 public:
  ProfilePrefs() : ProfilePrefs(base::MakeRefCounted<ProfileStore>()) {}

  PrefRegistrySimple* registry() {
    return static_cast<PrefRegistrySimple*>(DeprecatedGetPrefRegistry());
  }

  void Load(bool new_profile) {
    store_->set_new_profile(new_profile);
    MigrateCompassProfilePrefs(this);
  }

 private:
  explicit ProfilePrefs(scoped_refptr<ProfileStore> store)
      : TestingPrefServiceBase(base::MakeRefCounted<TestingPrefStore>(),
                               base::MakeRefCounted<TestingPrefStore>(),
                               base::MakeRefCounted<TestingPrefStore>(),
                               store,
                               base::MakeRefCounted<TestingPrefStore>(),
                               base::MakeRefCounted<PrefRegistrySimple>(),
                               new PrefNotifierImpl()),
        store_(std::move(store)) {}

  scoped_refptr<ProfileStore> store_;
};

TEST(CompassPrefsTest, EnhancedSafeBrowsingBecomesStandard) {
  ProfilePrefs prefs;
  RegisterCompassProfilePrefs(prefs.registry());
  prefs.registry()->RegisterBooleanPref("safebrowsing.enabled", true);
  prefs.registry()->RegisterBooleanPref("safebrowsing.enhanced", false);
  prefs.SetBoolean("safebrowsing.enhanced", true);
  prefs.Load(/*new_profile=*/false);
  EXPECT_TRUE(prefs.GetBoolean("safebrowsing.enabled"));
  EXPECT_FALSE(prefs.GetBoolean("safebrowsing.enhanced"));

  // Off stays off.
  prefs.SetBoolean("safebrowsing.enabled", false);
  prefs.Load(/*new_profile=*/false);
  EXPECT_FALSE(prefs.GetBoolean("safebrowsing.enabled"));
}

TEST(CompassPrefsTest, ToolbarActionsInSiteInfoForNewProfiles) {
  ProfilePrefs prefs;
  RegisterCompassProfilePrefs(prefs.registry());
  prefs.Load(/*new_profile=*/true);
  EXPECT_TRUE(prefs.GetBoolean(prefs::kToolbarActionsInSiteInfo));
  // Still on at the next start, which reads the file written at the first.
  prefs.Load(/*new_profile=*/false);
  EXPECT_TRUE(prefs.GetBoolean(prefs::kToolbarActionsInSiteInfo));
}

TEST(CompassPrefsTest, ExistingProfilesKeepTheRow) {
  ProfilePrefs prefs;
  RegisterCompassProfilePrefs(prefs.registry());
  prefs.Load(/*new_profile=*/false);
  EXPECT_FALSE(prefs.GetBoolean(prefs::kToolbarActionsInSiteInfo));

  // Turned on in settings, it stays on.
  prefs.SetBoolean(prefs::kToolbarActionsInSiteInfo, true);
  prefs.Load(/*new_profile=*/false);
  EXPECT_TRUE(prefs.GetBoolean(prefs::kToolbarActionsInSiteInfo));
}

// Tab search and the tab groups menu are removed: pinned from before, they
// come unpinned (GitHub #57).
TEST(CompassPrefsTest, UnpinsTabSearchAndTheGroupsMenu) {
  ProfilePrefs prefs;
  RegisterCompassProfilePrefs(prefs.registry());
  prefs.registry()->RegisterBooleanPref(::prefs::kTabSearchPinnedToTabstrip,
                                        false);
  prefs.registry()->RegisterBooleanPref(
      ::prefs::kEverythingMenuPinnedToTabstrip, false);
  prefs.SetBoolean(::prefs::kTabSearchPinnedToTabstrip, true);
  prefs.SetBoolean(::prefs::kEverythingMenuPinnedToTabstrip, true);
  prefs.Load(/*new_profile=*/false);
  EXPECT_FALSE(prefs.GetBoolean(::prefs::kTabSearchPinnedToTabstrip));
  EXPECT_FALSE(prefs.GetBoolean(::prefs::kEverythingMenuPinnedToTabstrip));
}

base::ListValue AddressActions(std::initializer_list<const char*> ids) {
  base::ListValue list;
  for (const char* id : ids) {
    list.Append(id);
  }
  return list;
}

TEST(CompassPrefsTest, NothingPinnedToTheAddressForNewProfiles) {
  ProfilePrefs prefs;
  RegisterCompassProfilePrefs(prefs.registry());
  prefs.Load(/*new_profile=*/true);
  EXPECT_TRUE(prefs.GetList(prefs::kAddressActions).empty());
  EXPECT_FALSE(prefs.GetBoolean(prefs::kShowReaderButton));
  // Still nothing at the next start.
  prefs.Load(/*new_profile=*/false);
  EXPECT_TRUE(prefs.GetList(prefs::kAddressActions).empty());
  EXPECT_FALSE(prefs.GetBoolean(prefs::kShowReaderButton));
}

TEST(CompassPrefsTest, ExistingProfilesKeepTheirAddressActions) {
  ProfilePrefs prefs;
  RegisterCompassProfilePrefs(prefs.registry());
  prefs.Load(/*new_profile=*/false);
  EXPECT_EQ(prefs.GetList(prefs::kAddressActions),
            AddressActions({"translate", "shield", "copy_link"}));
  EXPECT_TRUE(prefs.GetBoolean(prefs::kShowReaderButton));

  // What the user chose stays.
  prefs.SetList(prefs::kAddressActions, AddressActions({"share"}));
  prefs.SetBoolean(prefs::kShowReaderButton, false);
  prefs.Load(/*new_profile=*/false);
  EXPECT_EQ(prefs.GetList(prefs::kAddressActions), AddressActions({"share"}));
  EXPECT_FALSE(prefs.GetBoolean(prefs::kShowReaderButton));
}

// The user's name records when it was set; the first use is set once, from
// the install date when there is one (docs/design/onboarding.md).
TEST(CompassPrefsTest, UserNameAndFirstUse) {
  TestingPrefServiceSimple local_state;
  RegisterCompassLocalStatePrefs(local_state.registry());
  SetUserName(local_state, "Ada");
  EXPECT_EQ(local_state.GetString(prefs::kUserName), "Ada");
  EXPECT_FALSE(local_state.GetTime(prefs::kUserNameTime).is_null());
  EXPECT_EQ(local_state.GetInteger(prefs::kCardHue), -1);
  SetCardHue(local_state, 200);
  EXPECT_EQ(local_state.GetInteger(prefs::kCardHue), 200);
  EXPECT_FALSE(local_state.GetTime(prefs::kCardHueTime).is_null());

  // No install date: now.
  const base::Time before = base::Time::Now();
  EnsureFirstUseTime(local_state);
  EXPECT_GE(local_state.GetTime(prefs::kFirstUseTime), before);

  // The install date (seconds since the Unix epoch, as a string).
  TestingPrefServiceSimple installed;
  RegisterCompassLocalStatePrefs(installed.registry());
  installed.registry()->RegisterStringPref(
      "uninstall_metrics.installation_date2", "1700000000");
  EnsureFirstUseTime(installed);
  const base::Time install =
      base::Time::UnixEpoch() + base::Seconds(1700000000);
  EXPECT_EQ(installed.GetTime(prefs::kFirstUseTime), install);
  // Once set, it stays.
  installed.SetString("uninstall_metrics.installation_date2", "1800000000");
  EnsureFirstUseTime(installed);
  EXPECT_EQ(installed.GetTime(prefs::kFirstUseTime), install);
}

}  // namespace
}  // namespace compass
