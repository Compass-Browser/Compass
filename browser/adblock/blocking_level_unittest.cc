// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/adblock/blocking_level.h"

#include <memory>

#include "base/files/scoped_temp_dir.h"
#include "base/test/simple_test_clock.h"
#include "base/test/task_environment.h"
#include "compass/browser/adblock/adblock_prefs.h"
#include "compass/browser/adblock/adblock_service.h"
#include "compass/browser/adblock/filter_lists.h"
#include "components/prefs/testing_pref_service.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass::adblock {
namespace {

class BlockingLevelTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.CreateUniqueTempDir());
    RegisterAdBlockLocalStatePrefs(prefs_.registry());
    service_ = std::make_unique<AdBlockService>(
        &prefs_, dir_.GetPath(),
        base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
            &url_loader_factory_),
        /*ruleset_service=*/nullptr, &clock_);
  }

  bool Enabled(const char* id) {
    return FindFilterList(&prefs_, id)->enabled;
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  base::ScopedTempDir dir_;
  TestingPrefServiceSimple prefs_;
  base::SimpleTestClock clock_;
  network::TestURLLoaderFactory url_loader_factory_;
  std::unique_ptr<AdBlockService> service_;
};

TEST_F(BlockingLevelTest, DefaultIsStrictest) {
  EXPECT_EQ(GetBlockingLevel(&prefs_), BlockingLevel::kStrictest);
}

TEST_F(BlockingLevelTest, SetsTheBuiltInLists) {
  SetBlockingLevel(*service_, BlockingLevel::kStandard);
  EXPECT_TRUE(Enabled(kEasyListId));
  EXPECT_FALSE(Enabled(kEasyPrivacyId));
  EXPECT_FALSE(Enabled(kCookiesId));
  EXPECT_EQ(GetBlockingLevel(&prefs_), BlockingLevel::kStandard);

  SetBlockingLevel(*service_, BlockingLevel::kStrict);
  EXPECT_TRUE(Enabled(kEasyListId));
  EXPECT_TRUE(Enabled(kEasyPrivacyId));
  EXPECT_FALSE(Enabled(kCookiesId));
  EXPECT_EQ(GetBlockingLevel(&prefs_), BlockingLevel::kStrict);

  SetBlockingLevel(*service_, BlockingLevel::kStrictest);
  EXPECT_TRUE(Enabled(kEasyListId));
  EXPECT_TRUE(Enabled(kEasyPrivacyId));
  EXPECT_TRUE(Enabled(kCookiesId));
  EXPECT_EQ(GetBlockingLevel(&prefs_), BlockingLevel::kStrictest);
}

TEST_F(BlockingLevelTest, ListsChangedByHandAreCustom) {
  service_->SetListEnabled(kEasyListId, false);
  EXPECT_EQ(GetBlockingLevel(&prefs_), BlockingLevel::kCustom);
  // A level puts them back.
  SetBlockingLevel(*service_, BlockingLevel::kStrict);
  EXPECT_EQ(GetBlockingLevel(&prefs_), BlockingLevel::kStrict);
}

TEST_F(BlockingLevelTest, CustomListsAreUntouched) {
  ASSERT_TRUE(service_->AddList("https://lists.test/mine.txt").empty());
  const std::string id = GetFilterLists(&prefs_).back().id;
  ASSERT_FALSE(FindFilterList(&prefs_, id)->builtin);
  // Its switch doesn't change the level, and the level not its switch.
  EXPECT_EQ(GetBlockingLevel(&prefs_), BlockingLevel::kStrictest);
  SetBlockingLevel(*service_, BlockingLevel::kStandard);
  EXPECT_TRUE(FindFilterList(&prefs_, id)->enabled);
  service_->SetListEnabled(id, false);
  EXPECT_EQ(GetBlockingLevel(&prefs_), BlockingLevel::kStandard);
}

}  // namespace
}  // namespace compass::adblock
