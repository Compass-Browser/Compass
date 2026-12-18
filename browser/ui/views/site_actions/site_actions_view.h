// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_SITE_ACTIONS_SITE_ACTIONS_VIEW_H_
#define COMPASS_BROWSER_UI_VIEWS_SITE_ACTIONS_SITE_ACTIONS_VIEW_H_

#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/views/extensions/extension_context_menu_controller.h"
#include "compass/browser/ui/views/site_actions/address_actions.h"
#include "components/sync_device_info/remote_device_info.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/view.h"

class BrowserWindowInterface;

namespace content {
class WebContents;
}  // namespace content

namespace views {
class BubbleDialogDelegate;
class Button;
class Label;
class MenuRunner;
class Widget;
}  // namespace views

namespace compass {

class SidebarHeader;

// The site information popup's actions, under its header, as Zen's: a row of
// tiles, the address actions (address_actions.h: Pin or Unpin, Capture
// Screenshot, Share: the system's picker on macOS, a menu elsewhere, with the
// user's devices over Compass sync; Copy Link, Reader on an article,
// Translate, Compass Shield), each with a right-click menu to pin it to the
// address or unpin it, then Dark Mode for the site (dark-mode.md); and
// while the
// sidebar header shows them here (prefs::kToolbarActionsInSiteInfo) an
// "Extensions" grid: Downloads (always), other pinned actions that show, each
// extension with an action, then the extensions menu. A tile does what its
// button would and closes the popup. Bubbles a tile opens anchor to the site
// info button (SidebarHeader::GetSiteInfoAnchorView()).
// PageInfoLook leaves it uncarded: its tiles are cards of their own.
class SiteActionsView : public views::View,
                        public ExtensionContextMenuController::Observer {
  METADATA_HEADER(SiteActionsView, views::View)

 public:
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kPinTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kScreenshotTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kShareTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kCopyLinkTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kReaderTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kTranslateTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kShieldTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kDarkModeTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kExtensionsGridElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kDownloadsTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kExtensionsMenuTileElementId);

  // |contents| is the page's, or null without one (an empty window);
  // |quick_actions| adds the row of tiles (Pin, Screenshot, Share, Copy
  // Link), which only page info has.
  SiteActionsView(BrowserWindowInterface* browser,
                  SidebarHeader* header,
                  content::WebContents* contents,
                  bool quick_actions);
  SiteActionsView(const SiteActionsView&) = delete;
  SiteActionsView& operator=(const SiteActionsView&) = delete;
  ~SiteActionsView() override;

  // The extensions grid's tiles, in order, or empty without the grid.
  std::vector<views::Button*> GetToolbarActionTilesForTesting();

  // views::View:
  void OnThemeChanged() override;

 private:
  class Tile;
  class TileGrid;

  void AddQuickActions();
  void AddToolbarActions();
  Tile* AddTile(TileGrid* grid,
                ui::ElementIdentifier id,
                const std::u16string& name,
                base::RepeatingClosure pressed);
  // A quick action's tile: also a right-click menu to pin it to the address
  // or unpin it.
  Tile* AddAddressActionTile(ui::ElementIdentifier id,
                             AddressAction action,
                             const std::u16string& name,
                             base::RepeatingClosure pressed);

  void OnPinPressed();
  void OnScreenshotPressed();
  void OnSharePressed();
  void OnCopyLinkPressed();
  void OnReaderPressed();
  void OnTranslatePressed();
  void OnShieldPressed();
  void OnDarkModePressed();
  void OnExtensionPressed(const std::string& action_id);

  // ExtensionContextMenuController::Observer: an extension tile's right-click
  // menu, the toolbar button's (Pin, site access, Manage, Remove). Nothing
  // to do while it shows.
  void OnContextMenuShown() override {}
  void OnContextMenuClosed() override {}
  void OnDownloadsPressed();
  void OnPinnedActionPressed(int action_id);
  void OnExtensionsMenuPressed();

  // Closes the popup, after a tile's action.
  void CloseBubble();

  const raw_ptr<BrowserWindowInterface> browser_;
  const raw_ptr<SidebarHeader> header_;
  base::WeakPtr<content::WebContents> contents_;
  raw_ptr<TileGrid> quick_grid_ = nullptr;
  raw_ptr<TileGrid> toolbar_grid_ = nullptr;
  raw_ptr<views::Label> extensions_title_ = nullptr;
  raw_ptr<Tile> share_tile_ = nullptr;
  std::unique_ptr<SharePopup> share_popup_;
  std::vector<std::unique_ptr<AddressActionMenu>> address_action_menus_;
  std::unique_ptr<DownloadsRowMenu> downloads_row_menu_;
  std::vector<std::unique_ptr<ExtensionContextMenuController>>
      extension_menus_;
  base::WeakPtrFactory<SiteActionsView> weak_factory_{this};
};

// The site info button's popup where there's no page info (the new tab
// page, an empty window) while the header shows the extensions and
// downloads in site info: a SiteActionsView without the quick actions, in a
// bubble pointing at |anchor|. The caller owns it; |closed| runs as it
// closes (delete it later, not from there).
struct SiteActionsBubble {
  SiteActionsBubble();
  SiteActionsBubble(const SiteActionsBubble&) = delete;
  SiteActionsBubble& operator=(const SiteActionsBubble&) = delete;
  ~SiteActionsBubble();

  std::unique_ptr<views::BubbleDialogDelegate> delegate;
  std::unique_ptr<views::Widget> widget;
};
std::unique_ptr<SiteActionsBubble> ShowSiteActionsBubble(
    BrowserWindowInterface* browser,
    SidebarHeader* header,
    views::View* anchor,
    content::WebContents* contents,
    base::OnceClosure closed);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_SITE_ACTIONS_SITE_ACTIONS_VIEW_H_
