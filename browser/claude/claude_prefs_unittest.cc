// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/claude/claude_prefs.h"

#include "base/uuid.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::claude::prefs {
namespace {

class ClaudeSpacePrefsTest : public testing::Test {
 protected:
  ClaudeSpacePrefsTest() {
    RegisterProfilePrefs(prefs_.registry());
    RegisterProfilePrefs(other_.registry());
  }

  TestingPrefServiceSimple prefs_;
  TestingPrefServiceSimple other_;
  const base::Uuid home_ = base::Uuid::GenerateRandomV4();
  const base::Uuid work_ = base::Uuid::GenerateRandomV4();
};

TEST_F(ClaudeSpacePrefsTest, FollowsTheProfile) {
  EXPECT_EQ(GetSpaceMode(prefs_, home_), SpaceMode::kProfile);
  EXPECT_TRUE(AiOnIn(prefs_, home_));
  EXPECT_FALSE(BrowserScopeOnIn(prefs_, home_));
  prefs_.SetBoolean(kBrowserScope, true);
  EXPECT_TRUE(BrowserScopeOnIn(prefs_, home_));
  // No space: the profile's too.
  EXPECT_TRUE(BrowserScopeOnIn(prefs_, base::Uuid()));
  // Only a space with its own settings takes a value.
  SetSpaceValue(&prefs_, home_, kBrowserScope, base::Value(false));
  EXPECT_TRUE(BrowserScopeOnIn(prefs_, home_));
}

TEST_F(ClaudeSpacePrefsTest, OwnSettingsStartAsTheProfiles) {
  prefs_.SetBoolean(kDevTools, true);
  prefs_.SetInteger(kFilesAccess, static_cast<int>(FilesAccess::kSave));
  SetSpaceMode(&prefs_, work_, SpaceMode::kOwn);
  EXPECT_TRUE(GroupOnIn(prefs_, work_, kDevTools));
  EXPECT_EQ(FilesAccessIn(prefs_, work_), FilesAccess::kSave);

  // From here on, each changes alone.
  prefs_.SetBoolean(kDevTools, false);
  EXPECT_TRUE(GroupOnIn(prefs_, work_, kDevTools));
  EXPECT_FALSE(GroupOnIn(prefs_, home_, kDevTools));
  EXPECT_TRUE(GroupOnAnywhere(prefs_, kDevTools));
  SetSpaceValue(&prefs_, work_, kDevTools, base::Value(false));
  EXPECT_FALSE(GroupOnAnywhere(prefs_, kDevTools));

  // God mode covers the groups, in its space only.
  SetSpaceValue(&prefs_, work_, kGodMode, base::Value(true));
  EXPECT_TRUE(GroupOnIn(prefs_, work_, kBoosts));
  EXPECT_FALSE(GroupOnIn(prefs_, home_, kBoosts));

  SetSpaceMode(&prefs_, work_, SpaceMode::kProfile);
  EXPECT_TRUE(prefs_.GetDict(kSpaces).empty());
  EXPECT_FALSE(GroupOnIn(prefs_, work_, kBoosts));
}

TEST_F(ClaudeSpacePrefsTest, OffTurnsEverythingOff) {
  prefs_.SetBoolean(kGodMode, true);
  prefs_.SetInteger(kFilesAccess, static_cast<int>(FilesAccess::kFolder));
  SetSpaceMode(&prefs_, work_, SpaceMode::kOff);
  EXPECT_FALSE(AiOnIn(prefs_, work_));
  EXPECT_FALSE(BrowserScopeOnIn(prefs_, work_));
  EXPECT_FALSE(SwitchOnIn(prefs_, work_, kMemoryEnabled));
  EXPECT_EQ(FilesAccessIn(prefs_, work_), FilesAccess::kOff);
  EXPECT_TRUE(BrowserScopeOnIn(prefs_, home_));
}

TEST_F(ClaudeSpacePrefsTest, OffKeepsItsOwnSettings) {
  SetSpaceMode(&prefs_, work_, SpaceMode::kOwn);
  SetSpaceValue(&prefs_, work_, kPlugins, base::Value(true));
  SetSpaceMode(&prefs_, work_, SpaceMode::kOff);
  EXPECT_FALSE(GroupOnIn(prefs_, work_, kPlugins));
  SetSpaceMode(&prefs_, work_, SpaceMode::kOwn);
  EXPECT_TRUE(GroupOnIn(prefs_, work_, kPlugins));
}

TEST_F(ClaudeSpacePrefsTest, MovesWithItsSpace) {
  SetSpaceMode(&prefs_, work_, SpaceMode::kOff);
  MoveSpace(&prefs_, work_, &other_, work_);
  EXPECT_TRUE(AiOnIn(prefs_, work_));
  EXPECT_FALSE(AiOnIn(other_, work_));
  // Nothing to move: nothing changes.
  MoveSpace(&prefs_, home_, &other_, home_);
  EXPECT_EQ(other_.GetDict(kSpaces).size(), 1u);
}

// A broken entry (an edited Preferences file) is the profile's setting.
TEST_F(ClaudeSpacePrefsTest, IgnoresValuesOfAnotherType) {
  SetSpaceMode(&prefs_, work_, SpaceMode::kOwn);
  SetSpaceValue(&prefs_, work_, kBrowserScope, base::Value("yes"));
  EXPECT_FALSE(BrowserScopeOnIn(prefs_, work_));
}

}  // namespace
}  // namespace compass::claude::prefs
