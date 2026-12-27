// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/translate/translatekit_library.h"

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "components/on_device_translation/features.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass {
namespace {

using on_device_translation::kTranslateKitBinaryPath;

// The test binary sits in the out dir, next to the library (a data_dep).
TEST(TranslateKitLibraryTest, FindsTheBuiltLibrary) {
  base::FilePath library = GetBundledTranslateKitLibrary();
  ASSERT_FALSE(library.empty());
  EXPECT_TRUE(base::PathExists(library));
  EXPECT_NE(library.BaseName().value().find(FILE_PATH_LITERAL("translatekit")),
            base::FilePath::StringType::npos);
}

TEST(TranslateKitLibraryTest, SetsTheSwitch) {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  UseBundledTranslateKit(command_line);
  EXPECT_EQ(command_line.GetSwitchValuePath(kTranslateKitBinaryPath),
            GetBundledTranslateKitLibrary());
}

TEST(TranslateKitLibraryTest, KeepsTheUsersSwitch) {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath mine = dir.GetPath().AppendASCII("libmine.so");
  ASSERT_TRUE(base::WriteFile(mine, ""));
  command_line.AppendSwitchPath(kTranslateKitBinaryPath, mine);
  UseBundledTranslateKit(command_line);
  EXPECT_EQ(command_line.GetSwitchValuePath(kTranslateKitBinaryPath), mine);
}

// A relaunch to update passes on the old version's path, whose folder may
// already be gone, or go later.
TEST(TranslateKitLibraryTest, ReplacesAnOldVersionsLibrary) {
  const base::FilePath library = GetBundledTranslateKitLibrary();
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath old_library = dir.GetPath().Append(library.BaseName());
  for (bool exists : {false, true}) {
    SCOPED_TRACE(exists);
    if (exists) {
      ASSERT_TRUE(base::WriteFile(old_library, ""));
    }
    base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
    command_line.AppendSwitchPath(kTranslateKitBinaryPath, old_library);
    UseBundledTranslateKit(command_line);
    EXPECT_EQ(command_line.GetSwitchValuePath(kTranslateKitBinaryPath),
              library);
    // Once: the program and the switch.
    EXPECT_EQ(command_line.argv().size(), 2u);
  }
}

TEST(TranslateKitLibraryTest, ReplacesAMissingLibrary) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendSwitchPath(kTranslateKitBinaryPath,
                                dir.GetPath().AppendASCII("libmine.so"));
  UseBundledTranslateKit(command_line);
  EXPECT_EQ(command_line.GetSwitchValuePath(kTranslateKitBinaryPath),
            GetBundledTranslateKitLibrary());
}

}  // namespace
}  // namespace compass
