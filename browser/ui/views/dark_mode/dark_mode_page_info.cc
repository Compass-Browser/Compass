// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/dark_mode/dark_mode_page_info.h"

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "compass/browser/dark_mode/dark_mode.h"
#include "content/public/browser/web_contents.h"
#include "ui/gfx/vector_icon_types.h"

namespace compass {

namespace {

// Solar's "moon-linear" (third_party/solar, CC BY 4.0;
// docs/design/icons.md), as tools/solar_icons.py converts it: drawn here
// since no upstream icon it could replace is a moon. Round joins are
// paint_vector_icon.cc's (patch). The tile's icon while the site isn't dark.
constexpr gfx::PathElement kMoonPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 12, 22,
    gfx::CUBIC_TO, 17.523f, 22, 22, 17.523f, 22, 12,
    gfx::CUBIC_TO, 22, 11.537f, 21.306f, 11.461f, 21.067f, 11.857f,
    gfx::CUBIC_TO, 19.929f, 13.741f, 17.861f, 15, 15.5f, 15,
    gfx::CUBIC_TO, 11.91f, 15, 9, 12.09f, 9, 8.5f,
    gfx::CUBIC_TO, 9, 6.138f, 10.259f, 4.071f, 12.143f, 2.933f,
    gfx::CUBIC_TO, 12.539f, 2.693f, 12.463f, 2, 12, 2,
    gfx::CUBIC_TO, 6.477f, 2, 2, 6.477f, 2, 12,
    gfx::CUBIC_TO, 2, 17.523f, 6.477f, 22, 12, 22,
    gfx::CLOSE,
};
constexpr gfx::VectorIconRep kMoonRep[] = {{kMoonPath}};
constexpr gfx::VectorIcon kMoonIcon(kMoonRep, 1u, "compass_dark_mode");

// Solar's "sun-linear", as the moon: the tile's icon while the site is
// dark, to turn it off.
constexpr gfx::PathElement kSunPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 6, 12,
    gfx::ARC_TO, 6, 6, 0, 1, 0, 18, 12,
    gfx::ARC_TO, 6, 6, 0, 1, 0, 6, 12,
    gfx::CLOSE,
    gfx::NEW_PATH,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 12, 2,
    gfx::LINE_TO, 12, 3,
    gfx::NEW_PATH,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 12, 21,
    gfx::LINE_TO, 12, 22,
    gfx::NEW_PATH,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 22, 12,
    gfx::LINE_TO, 21, 12,
    gfx::NEW_PATH,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 3, 12,
    gfx::LINE_TO, 2, 12,
    gfx::NEW_PATH,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 19.07f, 4.929f,
    gfx::LINE_TO, 18.677f, 5.322f,
    gfx::NEW_PATH,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 5.322f, 18.678f,
    gfx::LINE_TO, 4.929f, 19.071f,
    gfx::NEW_PATH,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 19.07f, 19.071f,
    gfx::LINE_TO, 18.677f, 18.678f,
    gfx::NEW_PATH,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 5.322f, 5.322f,
    gfx::LINE_TO, 4.929f, 4.929f,
};
constexpr gfx::VectorIconRep kSunRep[] = {{kSunPath}};
constexpr gfx::VectorIcon kSunIcon(kSunRep, 1u, "compass_light_mode");

}  // namespace

const gfx::VectorIcon& GetDarkModeTileIcon(bool dark) {
  return dark ? kSunIcon : kMoonIcon;
}

void SetDarkModeForSite(content::WebContents* contents, bool enabled) {
  if (!contents) {
    return;
  }
  Profile* profile =
      Profile::FromBrowserContext(contents->GetBrowserContext());
  dark_mode::SetEnabledFor(profile->GetPrefs(),
                           contents->GetLastCommittedURL(), enabled);
  // Every page of the profile asks again (ChromeContentBrowserClient::
  // OverrideWebPreferences()); only the site's change.
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetProfile() != profile) {
          return true;
        }
        TabStripModel* strip = browser->GetTabStripModel();
        for (int i = 0; strip && i < strip->count(); ++i) {
          strip->GetWebContentsAt(i)->OnWebPreferencesChanged();
        }
        return true;
      });
  contents->OnWebPreferencesChanged();
}

}  // namespace compass
