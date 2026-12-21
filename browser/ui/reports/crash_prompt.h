// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_REPORTS_CRASH_PROMPT_H_
#define COMPASS_BROWSER_UI_REPORTS_CRASH_PROMPT_H_

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "compass/components/compass_reports/local_crashes.h"
#include "base/functional/callback.h"
#include "base/time/time.h"

class BrowserWindowInterface;

// Crash reports (docs/design/analytics.md, "Crash reports"). Crashpad writes
// a minidump for every crash and, in this build, never uploads it. At the
// first window of a run, crashes newer than the last look are counted (for
// analytics, if on) and the user is asked about them in compass://compass-feedback:
// each one is sent only if they tick it and press Send.
namespace compass {

using reports::LocalCrash;

// The crashes the prompt shows (the newest first, a few at most); empty
// when there's no prompt.
const std::vector<LocalCrash>& PromptCrashes();

// Looks for crashes since the last look and, if there are any, asks over
// |browser|. The first look ever only remembers the time.
void MaybeAskAboutCrashes(BrowserWindowInterface* browser);

// Sends the crashes |ids| (of PromptCrashes()), each with |note|. |done|
// says whether all went.
void SendCrashes(const std::vector<std::string>& ids,
                 const std::string& note,
                 base::OnceCallback<void(bool)> done);

// Tests: crashes to ask about, as if found.
void SetPromptCrashesForTesting(std::vector<LocalCrash> crashes);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_REPORTS_CRASH_PROMPT_H_
