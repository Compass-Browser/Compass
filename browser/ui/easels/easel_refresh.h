// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_EASELS_EASEL_REFRESH_H_
#define COMPASS_BROWSER_UI_EASELS_EASEL_REFRESH_H_

#include <string>

#include "base/functional/callback.h"

class Profile;

namespace compass::easels {

// |error| is "" when it worked. |confirm_url|: nothing was taken, and the
// user must be asked first (see below).
using RefreshCallback =
    base::OnceCallback<void(std::string error, std::string confirm_url)>;

// Refresh (docs/design/easels.md, "Captures"): takes the capture
// |object_uuid| again. Its URL loads in a page no window shows, with the
// profile's cookies, at the saved viewport size; once it has loaded and
// 1.5 s more have passed, it's scrolled to the saved offset and the same
// region is copied. The new image replaces the old one (image_asset and
// capture_time). Desktop only: on Android it says so.
//
// The page opens as the user and its picture goes to everyone on the board,
// so a capture that wasn't made here (EaselStore::IsCaptureMadeHere()) isn't
// taken on its own: with |automatic| that's an error, else |done| gets the
// page's URL to ask the user about, and |confirmed_url| is the one they agreed
// to. A local file is only ever taken for a capture made here.
void RefreshCapture(Profile* profile,
                    const std::string& object_uuid,
                    bool automatic,
                    const std::string& confirmed_url,
                    RefreshCallback done);

}  // namespace compass::easels

#endif  // COMPASS_BROWSER_UI_EASELS_EASEL_REFRESH_H_
