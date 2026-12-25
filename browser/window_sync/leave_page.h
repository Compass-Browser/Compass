// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_LEAVE_PAGE_H_
#define COMPASS_BROWSER_WINDOW_SYNC_LEAVE_PAGE_H_

#include "base/functional/callback_forward.h"

namespace content {
class WebContents;
}

namespace compass {

enum class LeaveAnswer {
  // The page has nothing to ask. The caller closes its tab.
  kFree,
  // It agreed, or the user did ("Leave site?"). It's closing by now, once its
  // unload handlers have run.
  kLeaving,
  // The user chose to stay on it, or the tab closed some other way.
  kStaying,
};

// Closes |contents|, a page in a tab the user can see, as the tab's × does if
// it has beforeunload or unload handlers to run, and tells |callback| what
// came of it: for something that takes the page's place, and mustn't if the
// user stays. The answer kFree comes at once; the others while content
// notifies, so the callback changes no tabs, and does the rest in a task.
void LeavePage(content::WebContents* contents,
               base::OnceCallback<void(LeaveAnswer)> callback);

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_LEAVE_PAGE_H_
