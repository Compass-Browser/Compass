// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/prefs/testing_pref_service.h"
#include "components/safe_browsing/core/common/safe_browsing_prefs.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass {
namespace {

// Whatever asks for Enhanced protection gets Standard (docs/design/
// privacy.md, "Safe Browsing"); Standard and Off are upstream's.
TEST(SafeBrowsingLevelTest, EnhancedBecomesStandard) {
  using safe_browsing::SafeBrowsingState;
  TestingPrefServiceSimple prefs;
  safe_browsing::RegisterProfilePrefs(prefs.registry());
  for (auto [asked, got] :
       {std::pair(SafeBrowsingState::NO_SAFE_BROWSING,
                  SafeBrowsingState::NO_SAFE_BROWSING),
        std::pair(SafeBrowsingState::ENHANCED_PROTECTION,
                  SafeBrowsingState::STANDARD_PROTECTION),
        std::pair(SafeBrowsingState::STANDARD_PROTECTION,
                  SafeBrowsingState::STANDARD_PROTECTION)}) {
    safe_browsing::SetSafeBrowsingState(&prefs, asked);
    EXPECT_EQ(safe_browsing::GetSafeBrowsingState(prefs), got);
    EXPECT_FALSE(prefs.GetBoolean(::prefs::kSafeBrowsingEnhanced));
  }
}

}  // namespace
}  // namespace compass
