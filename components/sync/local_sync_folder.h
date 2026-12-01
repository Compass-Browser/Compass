// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_COMPONENTS_SYNC_LOCAL_SYNC_FOLDER_H_
#define COMPASS_COMPONENTS_SYNC_LOCAL_SYNC_FOLDER_H_

#include "base/files/file_path.h"

namespace compass::sync {

// Where local sync would keep its file, in the profile's directory. Never
// written (the engine talks to the server instead), but Chromium creates no
// local-sync service on macOS or Linux without a folder.
inline constexpr base::FilePath::CharType kLocalSyncDirName[] =
    FILE_PATH_LITERAL("Compass Sync");

// The local-sync folder of the profile in |profile_dir|.
//
// Since Chromium 159 `ChromeSyncClient::GetLocalSyncBackendFolder()` reads
// `sync.local_sync_backend_dir` only from policy or the command line, so the
// value Compass writes to the profile's prefs no longer counts and, outside
// Windows, the profile got no sync service at all. The upstream function
// falls back to this one instead (see
// patches/chrome-browser-sync-chrome_sync_client.cc.patch;
// docs/design/sync.md, "When sync runs").
base::FilePath LocalSyncBackendFolder(const base::FilePath& profile_dir);

}  // namespace compass::sync

#endif  // COMPASS_COMPONENTS_SYNC_LOCAL_SYNC_FOLDER_H_
