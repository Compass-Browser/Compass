// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_COMPONENTS_COMPASS_REPORTS_LOCAL_CRASHES_H_
#define COMPASS_COMPONENTS_COMPASS_REPORTS_LOCAL_CRASHES_H_

#include <cstdint>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/time/time.h"

// Crashpad's local reports (docs/design/analytics.md, "Crashes"): it writes a
// minidump for every crash and, in this build, never uploads one. Desktop
// and Android ask the user about them; nothing here sends anything.
namespace compass::reports {

struct LocalCrash {
  // Crashpad's report UUID.
  std::string id;
  base::Time time;
  // As the schema's crash.process: "browser", "renderer", "gpu",
  // "utility", "extension" or "other"; empty if not read.
  std::string process;
  int64_t size = 0;
  base::FilePath dump;
};

// The server takes dumps up to 15 MB.
inline constexpr int64_t kMaxDumpBytes = 15 * 1024 * 1024;

// Crashpad's reports newer than |since|, not uploaded, newest first,
// without those base::debug::DumpWithoutCrashing() wrote (the process went
// on); the first |read_processes| get their process type from the dump.
// Blocks: on a MayBlock sequence.
std::vector<LocalCrash> FindCrashes(base::Time since, size_t read_processes);

}  // namespace compass::reports

#endif  // COMPASS_COMPONENTS_COMPASS_REPORTS_LOCAL_CRASHES_H_
