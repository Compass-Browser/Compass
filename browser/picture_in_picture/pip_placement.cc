// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/picture_in_picture/pip_placement.h"

#include "base/i18n/rtl.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"

namespace compass {

bool PipStartsOnLeft(content::WebContents* opener) {
  if (!opener) {
    return false;
  }
  const Profile* profile =
      Profile::FromBrowserContext(opener->GetBrowserContext());
  if (!profile || !profile->GetPrefs()->FindPreference(
                      prefs::kSidebarOnRight)) {
    return false;
  }
  // The pref is the side away from the UI's leading edge: the right in a
  // left-to-right language, the left in a right-to-left one.
  const bool other_side = profile->GetPrefs()->GetBoolean(
      prefs::kSidebarOnRight);
  return other_side != base::i18n::IsRTL();
}

gfx::Point PipDefaultOrigin(const gfx::Rect& work_area,
                            const gfx::Size& size,
                            bool on_left) {
  // Upstream's margin (VideoOverlayWindowViews and
  // PictureInPictureWindowManager): 2% of the average room left around the
  // window. Measured in the work area, so a display not at the origin
  // doesn't change it.
  const int room_x = work_area.width() - size.width();
  const int room_y = work_area.height() - size.height();
  const int buffer = (room_x + room_y) / 2 * 0.02;
  const int x = on_left ? work_area.x() + buffer
                        : work_area.right() - size.width() - buffer;
  return gfx::Point(x, work_area.bottom() - size.height() - buffer);
}

}  // namespace compass
