// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/compass_reports/local_crashes.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

#include "base/files/file_util.h"
#include "components/crash/core/app/crashpad.h"
#include "third_party/crashpad/crashpad/client/crash_report_database.h"
#include "third_party/crashpad/crashpad/snapshot/minidump/process_snapshot_minidump.h"
#include "third_party/crashpad/crashpad/snapshot/module_snapshot.h"
#include "third_party/crashpad/crashpad/util/file/file_reader.h"

namespace compass::reports {
namespace {

// Chromium's "ptype" annotation, as the schema names processes.
std::string ProcessOf(const std::string& ptype) {
  if (ptype.empty() || ptype == "browser") {
    return "browser";
  }
  if (ptype == "renderer") {
    return "renderer";
  }
  if (ptype == "gpu-process") {
    return "gpu";
  }
  if (ptype == "utility") {
    return "utility";
  }
  if (ptype == "extension") {
    return "extension";
  }
  return "other";
}

// The crashed process's type, from the dump's annotations ("ptype"):
// the handler's process annotations, or a module's annotation objects.
std::string ReadProcess(const base::FilePath& dump) {
  crashpad::FileReader reader;
  if (!reader.Open(dump)) {
    return "other";
  }
  crashpad::ProcessSnapshotMinidump snapshot;
  if (!snapshot.Initialize(&reader)) {
    return "other";
  }
  auto it = snapshot.AnnotationsSimpleMap().find("ptype");
  if (it != snapshot.AnnotationsSimpleMap().end()) {
    return ProcessOf(it->second);
  }
  for (const crashpad::ModuleSnapshot* module : snapshot.Modules()) {
    const auto simple = module->AnnotationsSimpleMap();
    if (auto m = simple.find("ptype"); m != simple.end()) {
      return ProcessOf(m->second);
    }
    for (const crashpad::AnnotationSnapshot& a : module->AnnotationObjects()) {
      if (a.name == "ptype") {
        return ProcessOf(std::string(a.value.begin(), a.value.end()));
      }
    }
  }
  return "browser";
}

}  // namespace

// Crashpad's reports newer than |since|, not uploaded, newest first.
std::vector<LocalCrash> FindCrashes(base::Time since, size_t read_processes) {
  std::vector<LocalCrash> found;
  std::optional<base::FilePath> path = crash_reporter::GetCrashpadDatabasePath();
  if (!path) {
    return found;
  }
  std::unique_ptr<crashpad::CrashReportDatabase> database =
      crashpad::CrashReportDatabase::InitializeWithoutCreating(*path);
  if (!database) {
    return found;
  }
  std::vector<crashpad::CrashReportDatabase::Report> reports;
  std::vector<crashpad::CrashReportDatabase::Report> completed;
  database->GetPendingReports(&reports);
  database->GetCompletedReports(&completed);
  for (auto& r : completed) {
    if (!r.uploaded) {
      reports.push_back(std::move(r));
    }
  }
  for (const auto& r : reports) {
    const base::Time time = base::Time::FromTimeT(r.creation_time);
    if (time <= since) {
      continue;
    }
    LocalCrash crash;
    crash.id = r.uuid.ToString();
    crash.time = time;
    crash.dump = r.file_path;
    crash.size = base::GetFileSize(r.file_path).value_or(0);
    found.push_back(std::move(crash));
  }
  std::ranges::sort(found, std::ranges::greater(), &LocalCrash::time);
  // Only the listed ones' dumps are read.
  for (size_t i = 0; i < found.size() && i < read_processes; ++i) {
    found[i].process = ReadProcess(found[i].dump);
  }
  return found;
}


}  // namespace compass::reports
