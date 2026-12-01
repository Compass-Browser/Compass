// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/sync/local_sync_folder.h"

#include <memory>

#include "base/files/file_path.h"
#include "base/path_service.h"
#include "build/build_config.h"
#include "chrome/browser/sync/chrome_sync_client.h"
#include "chrome/browser/sync/glue/extensions_activity_monitor.h"
#include "chrome/common/chrome_paths.h"
#include "components/prefs/testing_pref_service.h"
#include "components/sync/base/pref_names.h"
#include "components/sync/service/sync_prefs.h"
#include "components/sync/test/test_data_type_store_service.h"
#include "components/sync_device_info/fake_device_info_sync_service.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::sync {
namespace {

TEST(LocalSyncFolderTest, InTheProfileDirectory) {
  const base::FilePath profile_dir(FILE_PATH_LITERAL("/data/Profile 1"));
  EXPECT_EQ(profile_dir.Append(FILE_PATH_LITERAL("Compass Sync")),
            LocalSyncBackendFolder(profile_dir));
}

// Since Chromium 159 the folder Compass writes to the profile's prefs isn't
// read, and an empty folder means no sync service outside Windows (a friend's
// Mac, 2026-12-01: chrome://sync-internals said "Sync service does not
// exist"). Chromium's sync client must still hand back a folder.
TEST(LocalSyncFolderTest, ChromeSyncClientHasAFolderWithCompassPrefs) {
  content::BrowserTaskEnvironment task_environment;
  TestingPrefServiceSimple prefs;
  syncer::SyncPrefs::RegisterProfilePrefs(prefs.registry());
  syncer::FakeDeviceInfoSyncService device_info_sync_service;
  syncer::TestDataTypeStoreService data_type_store_service;

  const base::FilePath profile_base_name(FILE_PATH_LITERAL("Profile 1"));
  ChromeSyncClient client(profile_base_name, &prefs,
                          /*identity_manager=*/nullptr,
                          /*trusted_vault_service=*/nullptr,
                          /*sync_invalidations_service=*/nullptr,
                          &device_info_sync_service, &data_type_store_service,
                          /*family_link_settings_service=*/nullptr,
                          /*extensions_activity_monitor=*/nullptr);

  // What CompassSyncService writes when sync starts.
  base::FilePath user_data_dir;
  ASSERT_TRUE(base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir));
  const base::FilePath profile_dir = user_data_dir.Append(profile_base_name);
  prefs.SetBoolean(syncer::prefs::kEnableLocalSyncBackend, true);
  prefs.SetFilePath(syncer::prefs::kLocalSyncBackendDir,
                    LocalSyncBackendFolder(profile_dir));

  const base::FilePath folder = client.GetLocalSyncBackendFolder();
  EXPECT_FALSE(folder.empty());
#if !BUILDFLAG(IS_WIN)
  // Windows keeps upstream's roaming folder.
  EXPECT_EQ(LocalSyncBackendFolder(profile_dir), folder);
#endif
}

}  // namespace
}  // namespace compass::sync
