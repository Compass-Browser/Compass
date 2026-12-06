// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_LAST_ACTIVE_PROFILES_H_
#define COMPASS_BROWSER_WINDOW_SYNC_LAST_ACTIVE_PROFILES_H_

namespace compass {

// Keeps profiles whose windows are all hidden out of the profiles a restart
// opens (local state's "profile.last_active_profiles"). ProfileManager lists
// every profile with a window, and startup opens a window for each: with
// other profiles' parking and standby windows open, a restart came back with
// a window per profile. Here a profile counts only with a window the person
// sees: not a parking window, and not swapped away (a standby window, or one
// leaving for a swap). See docs/design/spaces.md, "Restarting".
//
// Desktop only. Starts with the first WindowFeatures, and goes with the
// profile manager.
void WatchLastActiveProfiles();

// Called by WindowFeatures when a window opens or closes, is swapped away or
// comes back from standby: updates the list soon after, unless every window
// is closing by then. (ProfileManager writes it only when a profile's first
// window opens or its last closes, hidden ones included.)
void OnWindowShownOrHidden();

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_LAST_ACTIVE_PROFILES_H_
