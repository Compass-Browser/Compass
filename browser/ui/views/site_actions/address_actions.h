// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_SITE_ACTIONS_ADDRESS_ACTIONS_H_
#define COMPASS_BROWSER_UI_VIEWS_SITE_ACTIONS_ADDRESS_ACTIONS_H_

#include <memory>
#include <optional>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "components/sync_device_info/remote_device_info.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/context_menu_controller.h"

class BrowserWindowInterface;
class PrefService;

namespace content {
class WebContents;
}  // namespace content

namespace gfx {
struct VectorIcon;
}  // namespace gfx

namespace views {
class MenuRunner;
class View;
}  // namespace views

namespace compass {

// The site's actions that site information lists as tiles and the address
// can show as buttons (docs/design/command-bar.md, "Address actions"): each
// is always in site info, and pinned to the address too when the user
// chooses (right click, Pin to Address Bar).
enum class AddressAction {
  kPinTab,
  kScreenshot,
  kShare,
  kCopyLink,
  kReader,
  kTranslate,
  kShield,
};

// Whether |action| has a button in the address: prefs::kAddressActions, or
// prefs::kShowReaderButton for Reader (which settings also show).
bool IsInAddress(const PrefService& prefs, AddressAction action);
void SetInAddress(PrefService& prefs, AddressAction action, bool in_address);

// A right click on an action's tile or button: Pin to Address Bar, or Unpin
// from Address Bar.
class AddressActionMenu : public views::ContextMenuController,
                          public ui::SimpleMenuModel::Delegate {
 public:
  // The menu's one item.
  static constexpr int kToggleCommandId = 1;

  AddressActionMenu(PrefService* prefs, AddressAction action);
  AddressActionMenu(const AddressActionMenu&) = delete;
  AddressActionMenu& operator=(const AddressActionMenu&) = delete;
  ~AddressActionMenu() override;

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override;

 private:
  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

  raw_ptr<PrefService> prefs_;
  const AddressAction action_;
  std::unique_ptr<ui::SimpleMenuModel> model_;
  std::unique_ptr<views::MenuRunner> runner_;
};

// A right click on Downloads' tile in site info, or its button in the row
// under the address: Pin, or Unpin, there with the pinned extensions
// (prefs::kDownloadsInRow).
class DownloadsRowMenu : public views::ContextMenuController,
                         public ui::SimpleMenuModel::Delegate {
 public:
  static constexpr int kToggleCommandId = 1;

  explicit DownloadsRowMenu(PrefService* prefs);
  DownloadsRowMenu(const DownloadsRowMenu&) = delete;
  DownloadsRowMenu& operator=(const DownloadsRowMenu&) = delete;
  ~DownloadsRowMenu() override;

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override;

 private:
  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

  raw_ptr<PrefService> prefs_;
  std::unique_ptr<ui::SimpleMenuModel> model_;
  std::unique_ptr<views::MenuRunner> runner_;
};

// The menu item's label for |action|: Pin to Address Bar, or Unpin.
int AddressActionMenuLabel(const PrefService& prefs, AddressAction action);

// Pin Tab: whether the window's active entry can be pinned or unpinned
// (|pinned|: it is), as the command bar's Pin and Unpin.
bool CanTogglePinTab(BrowserWindowInterface* browser, bool* pinned);
void TogglePinTab(BrowserWindowInterface* browser);

// Screenshot: a region of the page, into an easel.
bool CanTakeScreenshot(content::WebContents* contents);
void TakeScreenshot(content::WebContents* contents);

const gfx::VectorIcon& ShareIcon();

// Share: the user's devices (Compass sync), a QR code, and on macOS the
// system's picker, elsewhere Cast and Save Page As. |done| runs before what
// was picked does, or as the macOS picker opens.
class SharePopup : public ui::SimpleMenuModel::Delegate {
 public:
  SharePopup(BrowserWindowInterface* browser, content::WebContents* contents);
  SharePopup(const SharePopup&) = delete;
  SharePopup& operator=(const SharePopup&) = delete;
  ~SharePopup() override;

  bool CanShare() const;
  void Show(views::View* anchor, base::OnceClosure done);

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdEnabled(int command_id) const override;
  void ExecuteCommand(int command_id, int event_flags) override;

 private:
  raw_ptr<BrowserWindowInterface> browser_;
  base::WeakPtr<content::WebContents> contents_;
  std::vector<syncer::RemoteDeviceInfo> targets_;
  base::OnceClosure done_;
  std::unique_ptr<ui::SimpleMenuModel> model_;
  std::unique_ptr<ui::SimpleMenuModel> devices_model_;
  std::unique_ptr<views::MenuRunner> runner_;
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_SITE_ACTIONS_ADDRESS_ACTIONS_H_
