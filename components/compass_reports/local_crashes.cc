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

struct DumpInfo {
  std::string process = "other";
  // base::debug::DumpWithoutCrashing() writes reports too, with this
  // annotation: the process went on, so they aren't crashes.
  bool crashed = true;
};

// The crashed process's type, from the dump's annotations ("ptype"):
// the handler's process annotations, or a module's annotation objects.
DumpInfo ReadDump(const base::FilePath& dump) {
  DumpInfo info;
  crashpad::FileReader reader;
  if (!reader.Open(dump)) {
    return info;
  }
  crashpad::ProcessSnapshotMinidump snapshot;
  if (!snapshot.Initialize(&reader)) {
    return info;
  }
  std::optional<std::string> ptype;
  auto note = [&](const std::string& name, const std::string& value) {
    if (name == "ptype" && !ptype) {
      ptype = value;
    } else if (name == "DumpWithoutCrashing-file") {
      info.crashed = false;
    }
  };
  for (const auto& [name, value] : snapshot.AnnotationsSimpleMap()) {
    note(name, value);
  }
  for (const crashpad::ModuleSnapshot* module : snapshot.Modules()) {
    for (const auto& [name, value] : module->AnnotationsSimpleMap()) {
      note(name, value);
    }
    for (const crashpad::AnnotationSnapshot& a : module->AnnotationObjects()) {
      note(a.name, std::string(a.value.begin(), a.value.end()));
    }
  }
  info.process = ProcessOf(ptype.value_or("browser"));
  return info;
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
  // Each dump is read (a few at most, newer than the last look) to leave
  // out those that weren't crashes; the listed ones get their process.
  std::vector<LocalCrash> crashes;
  for (LocalCrash& crash : found) {
    const DumpInfo info = ReadDump(crash.dump);
    if (!info.crashed) {
      continue;
    }
    if (crashes.size() < read_processes) {
      crash.process = info.process;
    }
    crashes.push_back(std::move(crash));
  }
  return crashes;
}


}  // namespace compass::reports
