// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_MOVE_ENTRY_TO_PROFILE_H_
#define COMPASS_BROWSER_WINDOW_SYNC_MOVE_ENTRY_TO_PROFILE_H_

#include "compass/browser/window_sync/space_directory.h"

class GURL;
class Profile;

namespace compass {

class SidebarNode;

// Moving a sidebar entry to a space of another profile (docs/design/spaces.md,
// "Moving entries to another profile"): its tab can't change profile, so its
// page loads again there, with that profile's sign-ins, and the tab here
// closes.

// Whether |url| would show the same page in |profile|. Not an extension's
// page if |profile| doesn't have the extension on, nor a board, which is its
// profile's, nor a page that only exists in its tab (blob:).
bool CanReopenInProfile(const GURL& url, Profile* profile);

// Whether |entry| can move to |profile|: a tab, or a split, whose pages
// CanReopenInProfile(), or a folder, whose entries go as they are.
bool CanMoveEntryToProfile(const SidebarNode& entry, Profile* profile);

// Moves |entry|, one of |from|'s spaces', to |target|, a space of another
// profile: a pinned entry to the end of its Pinned, a Today entry to the end
// of its Today, as MoveEntryToSpace() does within a profile. It stays the same
// entry, with its name, pinned URL and icon.
//
// An open tab, or a split's panes, open again there in the background, on the
// page they show; a folder's entries stay unloaded until they're clicked. The
// tabs here close once the entry has moved. A page that asks before it closes
// ("Leave site?") asks first, and nothing moves if the user stays.
void MoveEntryToProfile(Profile* from,
                        const SidebarNode& entry,
                        const SpaceDirectory::Entry& target);

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_MOVE_ENTRY_TO_PROFILE_H_
