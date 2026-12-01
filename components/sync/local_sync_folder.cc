// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/sync/local_sync_folder.h"

namespace compass::sync {

base::FilePath LocalSyncBackendFolder(const base::FilePath& profile_dir) {
  return profile_dir.Append(kLocalSyncDirName);
}

}  // namespace compass::sync
