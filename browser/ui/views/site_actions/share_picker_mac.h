// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_SITE_ACTIONS_SHARE_PICKER_MAC_H_
#define COMPASS_BROWSER_UI_VIEWS_SITE_ACTIONS_SHARE_PICKER_MAC_H_

#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "ui/gfx/native_ui_types.h"

class GURL;

namespace base {
class FilePath;
}  // namespace base

namespace gfx {
class Rect;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

namespace compass {

// One of Compass's own entries in the system's share picker, before the
// system's (AirDrop, Messages, Mail, ...).
struct SharePickerItem {
  SharePickerItem();
  SharePickerItem(std::u16string title,
                  std::string symbol,
                  base::RepeatingClosure action);
  SharePickerItem(SharePickerItem&&);
  SharePickerItem& operator=(SharePickerItem&&);
  ~SharePickerItem();

  std::u16string title;
  // An SF Symbol's name, for its icon.
  std::string symbol;
  base::RepeatingClosure action;
};

// Shows macOS's share picker (NSSharingServicePicker) for |url| beside
// |anchor|, toward the page, with |items| first.
void ShowSharePicker(views::View* anchor,
                     const GURL& url,
                     std::vector<SharePickerItem> items);

// Shows macOS's share picker for the file at |file| beside |anchor| (in
// screen coordinates) in |view|'s window, with |items| first.
void ShowSharePickerForFile(gfx::NativeView view,
                            const gfx::Rect& anchor,
                            const base::FilePath& file,
                            std::vector<SharePickerItem> items);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_SITE_ACTIONS_SHARE_PICKER_MAC_H_
