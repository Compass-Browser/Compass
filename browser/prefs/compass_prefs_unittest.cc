// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/prefs/compass_prefs.h"

#include "components/prefs/persistent_pref_store.h"
#include "components/prefs/testing_pref_service.h"
#include "components/prefs/testing_pref_store.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass {
namespace {

// The pref store as a profile's at its first start (no Preferences file yet)
// or a later one.
void LoadProfile(TestingPrefServiceSimple& prefs, bool new_profile) {
  prefs.user_prefs_store()->set_read_error(
      new_profile ? PersistentPrefStore::PREF_READ_ERROR_NO_FILE
                  : PersistentPrefStore::PREF_READ_ERROR_NONE);
  MigrateCompassProfilePrefs(&prefs);
}

TEST(CompassPrefsTest, ToolbarActionsInSiteInfoForNewProfiles) {
  TestingPrefServiceSimple prefs;
  RegisterCompassProfilePrefs(prefs.registry());
  LoadProfile(prefs, /*new_profile=*/true);
  EXPECT_TRUE(prefs.GetBoolean(prefs::kToolbarActionsInSiteInfo));
  // Still on at the next start, which reads the file written at the first.
  LoadProfile(prefs, /*new_profile=*/false);
  EXPECT_TRUE(prefs.GetBoolean(prefs::kToolbarActionsInSiteInfo));
}

TEST(CompassPrefsTest, ExistingProfilesKeepTheRow) {
  TestingPrefServiceSimple prefs;
  RegisterCompassProfilePrefs(prefs.registry());
  LoadProfile(prefs, /*new_profile=*/false);
  EXPECT_FALSE(prefs.GetBoolean(prefs::kToolbarActionsInSiteInfo));

  // Turned on in settings, it stays on.
  prefs.SetBoolean(prefs::kToolbarActionsInSiteInfo, true);
  LoadProfile(prefs, /*new_profile=*/false);
  EXPECT_TRUE(prefs.GetBoolean(prefs::kToolbarActionsInSiteInfo));
}

}  // namespace
}  // namespace compass
