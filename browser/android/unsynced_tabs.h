// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_ANDROID_UNSYNCED_TABS_H_
#define COMPASS_BROWSER_ANDROID_UNSYNCED_TABS_H_

class Profile;

namespace compass {

// Whether Chrome's tab |tab_id| (its Android ID, loaded or not) of |profile|
// is in a space that stays on this device, or its space isn't known yet, so
// that other devices' "Tabs from other devices" must not list it
// (docs/design/sync.md, "Spaces that don't sync"). Chrome's session sync asks
// (patches); it can't depend on SpacesAndroid, which depends on it, so that
// sets the answer here.
bool IsTabInUnsyncedSpace(Profile* profile, int tab_id);

using UnsyncedTabCheck = bool (*)(Profile* profile, int tab_id);
void SetUnsyncedTabCheck(UnsyncedTabCheck check);

}  // namespace compass

#endif  // COMPASS_BROWSER_ANDROID_UNSYNCED_TABS_H_
