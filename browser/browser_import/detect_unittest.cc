// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/browser_import/detect.h"

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "build/build_config.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::browser_import {
namespace {

class DetectTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(dir_.CreateUniqueTempDir()); }
  void TearDown() override { SetRootsForTesting(std::nullopt); }

  base::FilePath Make(const std::string& name) {
    const base::FilePath path = dir_.GetPath().AppendASCII(name);
    EXPECT_TRUE(base::CreateDirectory(path));
    return path;
  }

  base::ScopedTempDir dir_;
};

TEST_F(DetectTest, FindsChromiumProfilesNamedAsInTheBrowser) {
  const base::FilePath chrome = Make("chrome");
  ASSERT_TRUE(base::CreateDirectory(chrome.AppendASCII("Default")));
  ASSERT_TRUE(base::CreateDirectory(chrome.AppendASCII("Profile 1")));
  ASSERT_TRUE(base::WriteFile(chrome.AppendASCII("Local State"), R"({
    "profile": {"info_cache": {
      "Default": {"name": "Home"},
      "Profile 1": {"name": "Work"},
      "Profile 9": {"name": "Gone"}
    }}
  })"));
  const base::FilePath edge = Make("edge");
  ASSERT_TRUE(base::CreateDirectory(edge.AppendASCII("Default")));
  ASSERT_TRUE(base::WriteFile(edge.AppendASCII("Local State"),
                              R"({"profile": {"info_cache": {
                                  "Default": {"name": "Profile 1"}}}})"));
  // A browser that isn't there.
  SetRootsForTesting(std::vector<BrowserRoot>{
      {Browser::kBrave, dir_.GetPath().AppendASCII("brave")},
      {Browser::kChrome, chrome},
      {Browser::kEdge, edge},
  });

  std::vector<SourceProfile> profiles = DetectProfiles();
  ASSERT_EQ(profiles.size(), 3u);
  EXPECT_EQ(profiles[0].browser, Browser::kChrome);
  EXPECT_EQ(profiles[0].id, "chrome:Default");
  EXPECT_EQ(profiles[0].name, u"Home");
  EXPECT_EQ(profiles[0].path, chrome.AppendASCII("Default"));
  EXPECT_EQ(profiles[0].root, chrome);
  EXPECT_TRUE(profiles[0].several);
  EXPECT_EQ(SpaceNameFor(profiles[0]), u"Chrome – Home");
  EXPECT_EQ(profiles[1].id, "chrome:Profile 1");
  EXPECT_EQ(profiles[2].browser, Browser::kEdge);
  EXPECT_FALSE(profiles[2].several);
  EXPECT_EQ(SpaceNameFor(profiles[2]), u"Edge");
  EXPECT_FALSE(IsRunning(profiles[0]));
}

#if BUILDFLAG(IS_POSIX)
// macOS refuses another app's protected data the way an unreadable file is
// refused: the browser shows up, blocked, instead of not at all.
TEST_F(DetectTest, UnreadableBrowserIsBlocked) {
  const base::FilePath chrome = Make("chrome");
  ASSERT_TRUE(base::CreateDirectory(chrome.AppendASCII("Default")));
  const base::FilePath local_state = chrome.AppendASCII("Local State");
  ASSERT_TRUE(base::WriteFile(
      local_state, R"({"profile": {"info_cache": {"Default": {}}}})"));
  ASSERT_TRUE(base::SetPosixFilePermissions(local_state, 0));
  const base::FilePath firefox = Make("firefox");
  const base::FilePath ini = firefox.AppendASCII("profiles.ini");
  ASSERT_TRUE(base::WriteFile(ini, "[Profile0]\nName=default\n"));
  ASSERT_TRUE(base::SetPosixFilePermissions(ini, 0));
  if (base::PathIsReadable(local_state)) {
    GTEST_SKIP() << "Running as root: every file is readable.";
  }
  // A folder without Local State isn't a browser, blocked or not.
  SetRootsForTesting(std::vector<BrowserRoot>{
      {Browser::kChrome, chrome},
      {Browser::kEdge, Make("edge")},
      {Browser::kFirefox, firefox},
  });

  std::vector<SourceProfile> profiles = DetectProfiles();
  ASSERT_EQ(profiles.size(), 2u);
  EXPECT_EQ(profiles[0].browser, Browser::kChrome);
  EXPECT_TRUE(profiles[0].blocked);
  EXPECT_EQ(profiles[0].id, "chrome:*");
  EXPECT_EQ(profiles[0].root, chrome);
  EXPECT_EQ(profiles[1].browser, Browser::kFirefox);
  EXPECT_TRUE(profiles[1].blocked);
  EXPECT_EQ(profiles[1].id, "firefox:*");
}
#endif  // BUILDFLAG(IS_POSIX)

TEST_F(DetectTest, ChromiumMajorVersion) {
  const base::FilePath chrome = Make("chrome");
  EXPECT_EQ(ChromiumMajorVersion(chrome), std::nullopt);
  ASSERT_TRUE(
      base::WriteFile(chrome.AppendASCII("Last Version"), "157.0.8103.51\n"));
  EXPECT_EQ(ChromiumMajorVersion(chrome), 157);
  ASSERT_TRUE(base::WriteFile(chrome.AppendASCII("Last Version"), "garbage"));
  EXPECT_EQ(ChromiumMajorVersion(chrome), std::nullopt);
}

}  // namespace
}  // namespace compass::browser_import
