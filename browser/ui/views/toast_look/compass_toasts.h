// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_TOAST_LOOK_COMPASS_TOASTS_H_
#define COMPASS_BROWSER_UI_VIEWS_TOAST_LOOK_COMPASS_TOASTS_H_

class ToastRegistry;

namespace compass::toasts {

// Registers Compass's own toasts (ToastId::kCompassWebKitPlayer, ...) with a
// window's registry, and installs what shows them. Called by upstream's
// ToastService::RegisterToasts() for each window
// (patches/chrome-browser-ui-toasts-toast_service.cc.patch); declared in a
// target with no dependencies, defined in //compass/browser/ui.
void RegisterCompassToasts(ToastRegistry* registry);

}  // namespace compass::toasts

#endif  // COMPASS_BROWSER_UI_VIEWS_TOAST_LOOK_COMPASS_TOASTS_H_
