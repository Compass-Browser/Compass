// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#import "compass/browser/ui/cocoa/app_icon_variants_mac.h"

#include "base/apple/foundation_util.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/path_service.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::app_icon {
namespace {

TEST(AppIconTest, OnlyBundledVariantsCanBeAppliedAndRestored) {
  // Never apply a test icon to the actual browser bundle.
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const auto path = temp.GetPath().AppendASCII("Test.app");
  const auto icons = path.AppendASCII("Contents/Resources/CompassIcons");
  ASSERT_TRUE(base::CreateDirectory(icons));
  base::FilePath root;
  ASSERT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
  const auto source =
      root.AppendASCII("compass/assets/mac/dock-icons/pixel-cat.icns");
  ASSERT_TRUE(base::CopyFile(source, icons.AppendASCII("pixel-cat.icns")));
  ASSERT_TRUE(base::CopyFile(source, icons.DirName().AppendASCII("app.icns")));
  NSBundle* app =
      [NSBundle bundleWithPath:base::apple::FilePathToNSString(path)];
  ASSERT_TRUE(app);
  EXPECT_EQ(Variants(app).count, 1u);

  NSImage* image = nil;
  const auto custom = path.AppendASCII("Icon\r");
  EXPECT_FALSE(Apply(app, @"../app", false, &image));
  EXPECT_FALSE(Apply(app, @"missing", true, &image));
  EXPECT_FALSE(base::PathExists(custom));
  ASSERT_TRUE(Apply(app, @"pixel-cat", false, &image));
  EXPECT_TRUE(image.valid);
  EXPECT_TRUE(base::PathExists(custom));

  ASSERT_TRUE(Apply(app, @"", false, &image));
  EXPECT_FALSE(image);
  EXPECT_FALSE(base::PathExists(custom));

  // An update can replace the app and leave only the saved preference.
  ASSERT_TRUE(Apply(app, @"pixel-cat", true, &image));
  EXPECT_TRUE(image.valid);
  EXPECT_TRUE(base::PathExists(custom));
}

}  // namespace
}  // namespace compass::app_icon
