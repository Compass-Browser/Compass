// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_SIDEBAR_SIDEBAR_SWAP_H_
#define COMPASS_BROWSER_UI_VIEWS_SIDEBAR_SIDEBAR_SWAP_H_

#include "base/time/time.h"

class BrowserWindowInterface;

namespace compass {

// Makes a switch to another profile's space (SwitchWindowToSpace(),
// window_features.h) happen in the same native window: once the new
// profile's window, built hidden, has its sidebar tree, its BrowserView takes
// the shown native window (BrowserViewExchange), which keeps its last frame
// until the sidebar and the page have painted (at most kMaxSwapWait). See
// docs/design/profiles-in-place.md. Idempotent.
void InstallSwapPresenter();

// A while after |browser|'s window settles, builds the standby window of
// each listed profile other than its own that has none (BuildStandbyWindow(),
// window_features.h), one per idle moment and never during a switch or a
// swipe, so the first switch to one of their spaces builds nothing either.
// Calls while one is pending are ignored.
void ScheduleStandbyPrebuild(BrowserWindowInterface* browser);
void SetStandbyPrebuildDelayForTesting(base::TimeDelta delay);

// How long an exchange waits for the new sidebar's tree (the debug build is
// slower than kMaxTreeWait allows).
void SetMaxTreeWaitForTesting(base::TimeDelta wait);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_SIDEBAR_SIDEBAR_SWAP_H_
