// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/leave_page.h"

#include <utility>

#include "base/functional/callback.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"

namespace compass {

namespace {

// Waits for the page's beforeunload handlers, then goes.
class LeaveWatcher : public content::WebContentsObserver {
 public:
  LeaveWatcher(content::WebContents* contents,
               base::OnceCallback<void(LeaveAnswer)> callback)
      : content::WebContentsObserver(contents),
        callback_(std::move(callback)) {}

  // content::WebContentsObserver:
  void BeforeUnloadFired(bool proceed) override {
    Answer(proceed ? LeaveAnswer::kLeaving : LeaveAnswer::kStaying);
  }
  void WebContentsDestroyed() override { Answer(LeaveAnswer::kStaying); }

 private:
  ~LeaveWatcher() override = default;

  void Answer(LeaveAnswer answer) {
    base::OnceCallback<void(LeaveAnswer)> callback = std::move(callback_);
    delete this;
    std::move(callback).Run(answer);
  }

  base::OnceCallback<void(LeaveAnswer)> callback_;
};

}  // namespace

void LeavePage(content::WebContents* contents,
               base::OnceCallback<void(LeaveAnswer)> callback) {
  if (!contents->NeedToFireBeforeUnloadOrUnloadEvents()) {
    std::move(callback).Run(LeaveAnswer::kFree);
    return;
  }
  // Deletes itself. The browser closes the tab if the page agrees
  // (UnloadController::BeforeUnloadFired()).
  new LeaveWatcher(contents, std::move(callback));
  contents->DispatchBeforeUnload(/*auto_cancel=*/false);
}

}  // namespace compass
