// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_NEW_TAB_NEW_TAB_PAGE_H_
#define COMPASS_BROWSER_UI_NEW_TAB_NEW_TAB_PAGE_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "url/gurl.h"

class BrowserWindowInterface;
class Profile;

namespace compass {

// The start page (docs/design/command-bar.md, "Start page"). By default there
// is none: New Tab opens the command bar, and a tab exists once a result is
// picked. With "New Tab opens a tab" (prefs::kNewTabOpensTab), New Tab opens
// a "New Tab" entry showing the empty page, with the picture the user chose
// over it, or loads the website they chose or an extension's new tab page.

// prefs::kNewTabPage while New Tab opens a tab; kEmpty otherwise. A picture
// that's gone, a website that isn't set, or an extension that's off or gone,
// is kEmpty too.
prefs::NewTabPage GetNewTabPage(Profile* profile);

// New Tab, if it opens a tab: the website or the extension's page, or a New
// Tab entry with the command bar over it (at the address field with the
// toolbar shown), which loads what's picked in place. Returns false if New Tab
// opens the command bar instead (or |browser| isn't a sidebar window).
bool OpenStartPage(BrowserWindowInterface* browser);

// An installed extension that's on and has a new tab page.
struct NewTabExtension {
  std::string id;
  std::string name;
  // Its page, on its own origin.
  GURL url;
};

// The profile's, by name. None off the record, as in Chromium.
std::vector<NewTabExtension> GetNewTabExtensions(Profile* profile);

// The start page's picture, in the profile's folder, or empty if none is set.
base::FilePath GetNewTabImagePath(Profile* profile);

// Whether |path| (a picture's) has one of the extensions the start page shows.
bool IsNewTabImageFile(const base::FilePath& path);

// Copies the picture at |source| into the profile's folder, off the UI thread,
// then sets it as the start page's (prefs::kNewTabImage and kNewTabPage) and
// deletes the one before. |done| gets whether it worked.
void SetNewTabImage(Profile* profile,
                    const base::FilePath& source,
                    base::OnceCallback<void(bool)> done);

// What the user typed as the start page's website, as a URL: "example.com"
// is https://example.com/. Only http(s) URLs; nullopt otherwise.
std::optional<GURL> FixupNewTabURL(std::string_view text);

// The path chrome://compass-empty serves the picture at, with its file name
// so each picture is a new URL ("start-page/<file>").
inline constexpr char kNewTabImagePathPrefix[] = "start-page/";

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_NEW_TAB_NEW_TAB_PAGE_H_
