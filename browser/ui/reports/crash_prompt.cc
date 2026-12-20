// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/reports/crash_prompt.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

#include "base/barrier_callback.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "compass/browser/ui/reports/feedback_dialog.h"
#include "compass/browser/ui/reports/reports_service.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "compass/components/compass_reports/report_format.h"
#include "compass/components/compass_reports/report_uploader.h"
#include "components/prefs/pref_service.h"

namespace compass {
namespace {

// The most the prompt lists; older ones are only counted.
constexpr size_t kMaxPromptCrashes = 5;

std::vector<LocalCrash>& Crashes() {
  static base::NoDestructor<std::vector<LocalCrash>> crashes;
  return *crashes;
}

void OnCrashesFound(base::WeakPtr<BrowserWindowInterface> browser,
                    std::vector<LocalCrash> crashes) {
  PrefService* local_state = g_browser_process->local_state();
  for (size_t i = 0; i < crashes.size(); ++i) {
    reports::CountCrash(*local_state);
  }
  std::erase_if(crashes, [](const LocalCrash& c) {
    return c.size <= 0 || c.size > reports::kMaxDumpBytes || c.process.empty();
  });
  if (crashes.size() > kMaxPromptCrashes) {
    crashes.resize(kMaxPromptCrashes);
  }
  if (crashes.empty() || !browser) {
    return;
  }
  Crashes() = std::move(crashes);
  ShowFeedbackDialog(browser.get(), FeedbackDialogMode::kCrashes);
}

std::optional<std::vector<uint8_t>> ReadDump(const base::FilePath& path) {
  return base::ReadFileToBytes(path);
}

}  // namespace

const std::vector<LocalCrash>& PromptCrashes() {
  return Crashes();
}

void MaybeAskAboutCrashes(BrowserWindowInterface* browser) {
  PrefService* local_state = g_browser_process->local_state();
  const base::Time since =
      local_state->GetTime(reports::prefs::kCrashReportsCheckedTime);
  local_state->SetTime(reports::prefs::kCrashReportsCheckedTime,
                       base::Time::Now());
  // The first look: crashes from before the prompt existed aren't asked
  // about.
  if (since.is_null()) {
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce(&reports::FindCrashes, since, kMaxPromptCrashes),
      base::BindOnce(&OnCrashesFound, browser->GetWeakPtr()));
}

void SendCrashes(const std::vector<std::string>& ids,
                 const std::string& note,
                 base::OnceCallback<void(bool)> done) {
  std::vector<LocalCrash> chosen;
  for (const LocalCrash& c : Crashes()) {
    if (std::ranges::contains(ids, c.id)) {
      chosen.push_back(c);
    }
  }
  if (chosen.empty()) {
    std::move(done).Run(false);
    return;
  }
  auto all_sent = base::BarrierCallback<bool>(
      chosen.size(),
      base::BindOnce(
          [](base::OnceCallback<void(bool)> done, std::vector<bool> results) {
            std::move(done).Run(std::ranges::all_of(results, std::identity()));
          },
          std::move(done)));
  for (const LocalCrash& c : chosen) {
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(&ReadDump, c.dump),
        base::BindOnce(
            [](LocalCrash crash, std::string note,
               base::OnceCallback<void(bool)> sent,
               std::optional<std::vector<uint8_t>> bytes) {
              if (!bytes || bytes->empty() ||
                  static_cast<int64_t>(bytes->size()) > reports::kMaxDumpBytes) {
                std::move(sent).Run(false);
                return;
              }
              ReportsService& service = ReportsService::Get();
              service.uploader().SendReport(
                  "crash",
                  reports::BuildCrash(service.client(), crash.process, note),
                  "dump", "application/x-minidump", std::move(*bytes),
                  std::move(sent));
            },
            c, note, all_sent));
  }
}

void SetPromptCrashesForTesting(std::vector<LocalCrash> crashes) {
  Crashes() = std::move(crashes);
}

}  // namespace compass
