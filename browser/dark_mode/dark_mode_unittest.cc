// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/dark_mode/dark_mode.h"

#include "compass/browser/prefs/compass_prefs.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass::dark_mode {
namespace {

class DarkModeTest : public testing::Test {
 protected:
  void SetUp() override {
    prefs_.registry()->RegisterListPref(prefs::kDarkModeHosts);
  }
  TestingPrefServiceSimple prefs_;
};

TEST_F(DarkModeTest, OnAndOffForASite) {
  const GURL page("https://www.example.com/a?b");
  EXPECT_FALSE(IsEnabledFor(&prefs_, page));
  SetEnabledFor(&prefs_, page, true);
  EXPECT_TRUE(IsEnabledFor(&prefs_, page));
  // The whole host, any page, with or without www.
  EXPECT_TRUE(IsEnabledFor(&prefs_, GURL("http://example.com/other")));
  EXPECT_FALSE(IsEnabledFor(&prefs_, GURL("https://example.org/")));
  // Once.
  SetEnabledFor(&prefs_, page, true);
  EXPECT_EQ(prefs_.GetList(prefs::kDarkModeHosts).size(), 1u);

  SetEnabledFor(&prefs_, GURL("https://example.com/x"), false);
  EXPECT_FALSE(IsEnabledFor(&prefs_, page));
  EXPECT_TRUE(prefs_.GetList(prefs::kDarkModeHosts).empty());
}

TEST_F(DarkModeTest, OnlyWebPages) {
  EXPECT_FALSE(CanEnable(GURL("chrome://settings")));
  EXPECT_FALSE(CanEnable(GURL("file:///tmp/a.html")));
  EXPECT_TRUE(CanEnable(GURL("http://localhost:3000/")));
  SetEnabledFor(&prefs_, GURL("chrome://settings"), true);
  EXPECT_TRUE(prefs_.GetList(prefs::kDarkModeHosts).empty());
}

}  // namespace
}  // namespace compass::dark_mode
