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
// tiles (Pin or Unpin, Capture Screenshot, Share: the system's picker on
// macOS, a menu elsewhere, with the user's devices over Compass sync; Copy
// Link), and while the
// sidebar header shows them here (prefs::kToolbarActionsInSiteInfo) an
// "Extensions" grid: Downloads (always), other pinned actions that show, each
// extension with an action, then the extensions menu. A tile does what its
// button would and closes the popup. Bubbles a tile opens anchor to the site
// info button (SidebarHeader::GetSiteInfoAnchorView()).
// PageInfoLook leaves it uncarded: its tiles are cards of their own.
class SiteActionsView : public views::View,
                        public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(SiteActionsView, views::View)

 public:
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kPinTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kScreenshotTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kShareTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kCopyLinkTileElementId);
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kReaderTileElementId);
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

  // ui::SimpleMenuModel::Delegate (the Share menu):
  bool IsCommandIdEnabled(int command_id) const override;
  void ExecuteCommand(int command_id, int event_flags) override;

 private:
  class Tile;
  class TileGrid;

  void AddQuickActions();
  void AddToolbarActions();
  Tile* AddTile(TileGrid* grid,
                ui::ElementIdentifier id,
                const std::u16string& name,
                base::RepeatingClosure pressed);

  void OnPinPressed();
  void OnScreenshotPressed();
  void OnSharePressed();
  void OnCopyLinkPressed();
  void OnReaderPressed();
  void OnExtensionPressed(const std::string& action_id);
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
  std::unique_ptr<ui::SimpleMenuModel> share_menu_model_;
  std::unique_ptr<ui::SimpleMenuModel> devices_menu_model_;
  // The devices Share can send the page to (Compass sync).
  std::vector<syncer::RemoteDeviceInfo> send_targets_;
  std::unique_ptr<views::MenuRunner> share_menu_runner_;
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
