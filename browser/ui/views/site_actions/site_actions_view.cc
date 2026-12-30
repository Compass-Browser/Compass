// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/site_actions/site_actions_view.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/extensions/extension_context_menu_model.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/extensions/extensions_toolbar_view_model.h"
#include "chrome/browser/ui/toolbar/toolbar_action_view_model.h"
#include "chrome/browser/ui/views/download/bubble/download_toolbar_ui_controller.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_button.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "chrome/browser/ui/views/toolbar/pinned_action_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions_container.h"
#include "chrome/grit/generated_resources.h"
#include "compass/browser/ui/views/corner_radius.h"
#include "compass/browser/ui/views/reader/reader_mode.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "components/prefs/pref_service.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/easels/easel_capture.h"
#include "compass/browser/ui/send_tab/send_to_devices.h"
#include "compass/browser/dark_mode/dark_mode.h"
#include "compass/browser/ui/views/bubble_look.h"
#include "compass/browser/ui/views/dark_mode/dark_mode_page_info.h"
#include "compass/browser/ui/views/frame/sidebar_side.h"
#include "compass/browser/ui/views/sidebar/sidebar_header.h"
#include "compass/browser/ui/views/site_actions/site_actions_page_info.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/omnibox/browser/vector_icons.h"
#include "components/send_tab_to_self/metrics_util.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "ui/actions/actions.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/color/color_variant.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_item_view.h"
#include "ui/views/controls/menu/menu_model_adapter.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_MAC)
#include "compass/browser/ui/views/site_actions/share_picker_mac.h"
#endif

namespace compass {

namespace {

// Four tiles a row, as Zen's, as wide as the popup's cards
// (page_info_look.cc: 12 pixels in from its edges).
constexpr int kColumns = 4;
constexpr int kTileGap = 8;
constexpr int kTileHeight = 44;
constexpr int kTileMinWidth = 56;
constexpr int kTileRadius = radius::kMd;
constexpr int kIconSize = 20;
// Extension icons come with their badge, at the toolbar's size.
constexpr int kExtensionIconSize = 28;
constexpr int kSectionInset = 12;
constexpr int kSectionGap = 8;

}  // namespace

// A tile: an icon on a rounded card, its name as the tooltip.
class SiteActionsView::Tile : public views::Button {
  METADATA_HEADER(Tile, views::Button)

 public:
  explicit Tile(PressedCallback callback) : views::Button(std::move(callback)) {
    views::FocusRing::Install(this);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                  kTileRadius);
  }

  void SetName(const std::u16string& name) {
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
  }
  // A vector icon takes the popup's text color; an image (an extension's,
  // with its badge, or a pinned action's) is drawn as it is.
  void SetVectorIcon(const gfx::VectorIcon& icon) {
    vector_icon_ = &icon;
    UpdateImage();
  }
  void SetImage(const ui::ImageModel& image) {
    vector_icon_ = nullptr;
    image_model_ = image;
    UpdateImage();
  }
  const gfx::ImageSkia& image() const { return image_; }
  void SetColors(SkColor background, SkColor hover, SkColor icon) {
    background_ = background;
    hover_ = hover;
    icon_color_ = icon;
    UpdateImage();
  }

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(kTileMinWidth, kTileHeight);
  }
  void OnThemeChanged() override {
    views::Button::OnThemeChanged();
    UpdateImage();
  }
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    SchedulePaint();
  }
  void OnPaintBackground(gfx::Canvas* canvas) override {
    const bool hot = GetEnabled() && (GetState() == STATE_HOVERED ||
                                      GetState() == STATE_PRESSED);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(hot ? hover_ : background_);
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kTileRadius, flags);
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (image_.isNull()) {
      return;
    }
    const int x = (width() - image_.width()) / 2;
    const int y = (height() - image_.height()) / 2;
    canvas->DrawImageInt(image_, x, y, GetEnabled() ? 0xff : 0x60);
  }

 private:
  void UpdateImage() {
    if (vector_icon_) {
      image_ = gfx::CreateVectorIcon(*vector_icon_, kIconSize, icon_color_);
    } else if (!image_model_.IsEmpty() && GetColorProvider()) {
      image_ = image_model_.Rasterize(GetColorProvider());
    }
    SchedulePaint();
  }

  raw_ptr<const gfx::VectorIcon> vector_icon_ = nullptr;
  ui::ImageModel image_model_;
  gfx::ImageSkia image_;
  SkColor background_ = SK_ColorTRANSPARENT;
  SkColor hover_ = SK_ColorTRANSPARENT;
  SkColor icon_color_ = SK_ColorBLACK;
};

BEGIN_METADATA(SiteActionsView, Tile)
END_METADATA

// An extension tile's right-click menu: the toolbar button's (Pin, site
// access, Manage, Remove). Upstream's ExtensionContextMenuController can't be
// used: it takes the source for a MenuButton and locks its
// MenuButtonController, and a tile is a plain button (a crash on right click
// in 20261219.0031).
class SiteActionsView::ExtensionTileMenu : public views::ContextMenuController {
 public:
  explicit ExtensionTileMenu(ToolbarActionViewModel* action)
      : action_(action) {}
  ExtensionTileMenu(const ExtensionTileMenu&) = delete;
  ExtensionTileMenu& operator=(const ExtensionTileMenu&) = delete;
  ~ExtensionTileMenu() override = default;

 private:
  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override {
    ui::MenuModel* model = action_->GetContextMenu(
        extensions::ExtensionContextMenuModel::ContextMenuSource::
            kToolbarAction);
    if (!model) {
      return;
    }
    // A views menu, as upstream's (not the native one a MenuModel alone
    // would run on Mac). The runner goes first: its menu uses the adapter.
    runner_.reset();
    adapter_ = std::make_unique<views::MenuModelAdapter>(model);
    runner_ = std::make_unique<views::MenuRunner>(
        adapter_->CreateMenu(),
        views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
    runner_->RunMenuAt(source->GetWidget(), nullptr,
                       gfx::Rect(point, gfx::Size()),
                       views::MenuAnchorPosition::kTopLeft, source_type);
  }

  raw_ptr<ToolbarActionViewModel> action_;
  std::unique_ptr<views::MenuModelAdapter> adapter_;
  std::unique_ptr<views::MenuRunner> runner_;
};

// Tiles in rows of kColumns, each a quarter of the width.
class SiteActionsView::TileGrid : public views::View {
  METADATA_HEADER(TileGrid, views::View)

 public:
  TileGrid() = default;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int width =
        available_size.width().is_bounded()
            ? available_size.width().value()
            : kColumns * kTileMinWidth + (kColumns - 1) * kTileGap;
    const int count = static_cast<int>(children().size());
    const int rows = (count + kColumns - 1) / kColumns;
    return gfx::Size(width,
                     rows > 0 ? rows * kTileHeight + (rows - 1) * kTileGap : 0);
  }
  void Layout(PassKey) override {
    const int tile_width =
        std::max(0, (width() - (kColumns - 1) * kTileGap) / kColumns);
    int index = 0;
    for (views::View* child : children()) {
      const int column = index % kColumns;
      const int row = index / kColumns;
      gfx::Rect bounds(column * (tile_width + kTileGap),
                       row * (kTileHeight + kTileGap), tile_width, kTileHeight);
      child->SetBoundsRect(GetMirroredRect(bounds));
      ++index;
    }
  }
};

BEGIN_METADATA(SiteActionsView, TileGrid)
END_METADATA

DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView, kPinTileElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView,
                                      kScreenshotTileElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView, kShareTileElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView, kCopyLinkTileElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView, kReaderTileElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView,
                                      kTranslateTileElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView, kShieldTileElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView, kDarkModeTileElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView,
                                      kExtensionsGridElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView, kDownloadsTileElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(SiteActionsView,
                                      kExtensionsMenuTileElementId);

SiteActionsView::SiteActionsView(BrowserWindowInterface* browser,
                                 SidebarHeader* header,
                                 content::WebContents* contents,
                                 bool quick_actions)
    : browser_(browser), header_(header) {
  if (contents) {
    contents_ = contents->GetWeakPtr();
  }
  SetLayoutManager(
      std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical,
          gfx::Insets::TLBR(0, kSectionInset, kSectionGap, kSectionInset),
          kSectionGap))
      ->set_cross_axis_alignment(
          views::BoxLayout::CrossAxisAlignment::kStretch);
  if (quick_actions) {
    AddQuickActions();
  }
  if (header_->ShowsToolbarActionsInSiteInfo()) {
    AddToolbarActions();
  }
}

SiteActionsView::~SiteActionsView() = default;

std::vector<views::Button*> SiteActionsView::GetToolbarActionTilesForTesting() {
  std::vector<views::Button*> tiles;
  if (toolbar_grid_) {
    for (views::View* child : toolbar_grid_->children()) {
      tiles.push_back(views::Button::AsButton(child));
    }
  }
  return tiles;
}

// static
gfx::ImageSkia SiteActionsView::GetTileImageForTesting(views::Button* tile) {
  return views::AsViewClass<Tile>(tile)->image();
}

void SiteActionsView::AddQuickActions() {
  quick_grid_ = AddChildView(std::make_unique<TileGrid>());

  bool pinned = false;
  const bool can_pin = CanTogglePinTab(browser_, &pinned);
  Tile* pin = AddAddressActionTile(
      kPinTileElementId, AddressAction::kPinTab,
      l10n_util::GetStringUTF16(pinned ? IDS_COMPASS_COMMAND_BAR_UNPIN_TAB
                                       : IDS_COMPASS_COMMAND_BAR_PIN_TAB),
      base::BindRepeating(&SiteActionsView::OnPinPressed,
                          base::Unretained(this)));
  pin->SetVectorIcon(pinned ? kKeepOffIcon : kKeepIcon);
  pin->SetEnabled(can_pin);

  Tile* screenshot = AddAddressActionTile(
      kScreenshotTileElementId, AddressAction::kScreenshot,
      l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_SCREENSHOT),
      base::BindRepeating(&SiteActionsView::OnScreenshotPressed,
                          base::Unretained(this)));
  screenshot->SetVectorIcon(kScreenshotRegionIcon);
  screenshot->SetEnabled(CanTakeScreenshot(contents_.get()));

  share_popup_ = std::make_unique<SharePopup>(browser_, contents_.get());
  share_tile_ = AddAddressActionTile(
      kShareTileElementId, AddressAction::kShare,
      l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_SHARE),
      base::BindRepeating(&SiteActionsView::OnSharePressed,
                          base::Unretained(this)));
  share_tile_->SetVectorIcon(ShareIcon());
  share_tile_->SetEnabled(share_popup_->CanShare());

  Tile* copy_link = AddAddressActionTile(
      kCopyLinkTileElementId, AddressAction::kCopyLink,
      l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_COPY_LINK),
      base::BindRepeating(&SiteActionsView::OnCopyLinkPressed,
                          base::Unretained(this)));
  copy_link->SetVectorIcon(vector_icons::kLinkIcon);
  copy_link->SetEnabled(chrome::IsCommandEnabled(browser_, IDC_COPY_URL));

  // Reader, on an article (docs/design/reader-mode.md).
  ReaderMode* reader = ReaderMode::From(browser_);
  if (reader && reader->IsAvailable()) {
    Tile* tile = AddAddressActionTile(
        kReaderTileElementId, AddressAction::kReader,
        l10n_util::GetStringUTF16(reader->IsShowing()
                                      ? IDS_COMPASS_SIDEBAR_HEADER_HIDE_READER
                                      : IDS_COMPASS_SIDEBAR_HEADER_SHOW_READER),
        base::BindRepeating(&SiteActionsView::OnReaderPressed,
                            base::Unretained(this)));
    tile->SetVectorIcon(kMenuBookIcon);
  }

  // Translate, on a page in another language (or translated).
  Tile* translate = AddAddressActionTile(
      kTranslateTileElementId, AddressAction::kTranslate,
      l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_TRANSLATE),
      base::BindRepeating(&SiteActionsView::OnTranslatePressed,
                          base::Unretained(this)));
  translate->SetVectorIcon(kTranslateOldIcon);
  translate->SetEnabled(header_ && header_->CanTranslate());

  // Compass Shield, the ad blocker's panel, on a web page while it's on.
  Tile* shield = AddAddressActionTile(
      kShieldTileElementId, AddressAction::kShield,
      l10n_util::GetStringUTF16(IDS_COMPASS_SHIELD_TITLE),
      base::BindRepeating(&SiteActionsView::OnShieldPressed,
                          base::Unretained(this)));
  shield->SetVectorIcon(vector_icons::kShieldIcon);
  shield->SetEnabled(header_ && header_->CanUseShield());

  // Dark mode for the site, on a web page (docs/design/dark-mode.md).
  content::WebContents* contents = contents_.get();
  const bool dark = contents && dark_mode::IsEnabledFor(contents);
  Tile* dark_mode = AddTile(
      quick_grid_, kDarkModeTileElementId,
      l10n_util::GetStringUTF16(dark ? IDS_COMPASS_COMMAND_BAR_LEAVE_DARK_MODE
                                     : IDS_COMPASS_COMMAND_BAR_DARK_MODE),
      base::BindRepeating(&SiteActionsView::OnDarkModePressed,
                          base::Unretained(this)));
  dark_mode->SetVectorIcon(GetDarkModeTileIcon(dark));
  dark_mode->SetEnabled(contents &&
                        dark_mode::CanEnable(contents->GetLastCommittedURL()));
}

SiteActionsView::Tile* SiteActionsView::AddAddressActionTile(
    ui::ElementIdentifier id,
    AddressAction action,
    const std::u16string& name,
    base::RepeatingClosure pressed) {
  Tile* tile = AddTile(quick_grid_, id, name, std::move(pressed));
  address_action_menus_.push_back(std::make_unique<AddressActionMenu>(
      browser_->GetProfile()->GetPrefs(), action));
  tile->set_context_menu_controller(address_action_menus_.back().get());
  return tile;
}

void SiteActionsView::AddToolbarActions() {
  extensions_title_ = AddChildView(std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_EXTENSIONS)));
  extensions_title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  extensions_title_->SetTextStyle(views::style::STYLE_BODY_3_MEDIUM);
  toolbar_grid_ = AddChildView(std::make_unique<TileGrid>());
  toolbar_grid_->SetProperty(views::kElementIdentifierKey,
                             kExtensionsGridElementId);

  // Downloads, always: with no recent downloads it opens the Downloads and
  // Screenshots tabs on the folders (downloads-bubble.md). The button's
  // own image while it shows (its progress), else the icon.
  PinnedToolbarActionsContainer* pinned = header_->GetPinnedToolbarActions();
  PinnedActionToolbarButton* download_button =
      pinned ? pinned->GetButtonFor(kActionShowDownloads) : nullptr;
  Tile* downloads =
      AddTile(toolbar_grid_, kDownloadsTileElementId,
              l10n_util::GetStringUTF16(IDS_COMPASS_COMMAND_BAR_DOWNLOADS),
              base::BindRepeating(&SiteActionsView::OnDownloadsPressed,
                                  base::Unretained(this)));
  // A right click pins it to the row under the address, beside the pinned
  // extensions, or unpins it.
  downloads_row_menu_ =
      std::make_unique<DownloadsRowMenu>(browser_->GetProfile()->GetPrefs());
  downloads->set_context_menu_controller(downloads_row_menu_.get());
  if (download_button && download_button->GetVisible()) {
    downloads->SetImage(ui::ImageModel::FromImageSkia(
        download_button->GetImage(views::Button::STATE_NORMAL)));
  } else {
    downloads->SetVectorIcon(kDownloadIcon);
  }

  // The other pinned actions that show (none for a new profile).
  if (pinned) {
    for (views::View* child : pinned->children()) {
      auto* button = views::AsViewClass<PinnedActionToolbarButton>(child);
      if (!button || !button->GetVisible() ||
          button->GetActionId() == kActionShowDownloads) {
        continue;
      }
      const actions::ActionId action_id = button->GetActionId();
      Tile* tile = AddTile(
          toolbar_grid_, ui::ElementIdentifier(), button->GetTooltipText(),
          base::BindRepeating(&SiteActionsView::OnPinnedActionPressed,
                              base::Unretained(this), action_id));
      tile->SetImage(ui::ImageModel::FromImageSkia(
          button->GetImage(views::Button::STATE_NORMAL)));
    }
  }

  // Every extension with an action: the pinned ones first, in their order,
  // then the rest, as the extensions menu lists them.
  ExtensionsToolbarDesktop* extensions = header_->GetExtensionsToolbar();
  ExtensionsToolbarViewModel* model =
      extensions ? extensions->GetToolbarViewModel() : nullptr;
  if (model) {
    // Pinned ones first, also when they have their row under the pill.
    std::vector<std::string> ids;
    std::vector<std::string> pinned_ids;
    for (const auto& id : model->GetPinnedActionIds()) {
      pinned_ids.push_back(id);
      ids.push_back(id);
    }
    for (const auto& id : model->GetAllActionIds()) {
      if (!std::ranges::contains(pinned_ids, id)) {
        ids.push_back(id);
      }
    }
    for (const std::string& id : ids) {
      ToolbarActionViewModel* action = model->GetActionModelForId(id);
      if (!action) {
        continue;
      }
      Tile* tile =
          AddTile(toolbar_grid_, ui::ElementIdentifier(),
                  action->GetTooltip(contents_.get()),
                  base::BindRepeating(&SiteActionsView::OnExtensionPressed,
                                      base::Unretained(this), id));
      tile->GetViewAccessibility().SetName(
          action->GetAccessibleName(contents_.get()));
      // An icon loads in the background once it's first drawn: draw it again
      // then, or the tile would stay blank.
      base::RepeatingClosure update_icon = base::BindRepeating(
          [](Tile* tile, ToolbarActionViewModel* action,
             base::WeakPtr<content::WebContents> contents) {
            tile->SetImage(action->GetIcon(
                contents.get(),
                gfx::Size(kExtensionIconSize, kExtensionIconSize)));
          },
          base::Unretained(tile), base::Unretained(action), contents_);
      icon_subscriptions_.push_back(
          action->RegisterIconUpdateObserver(update_icon));
      update_icon.Run();
      // A right click: the extension's menu, as on its toolbar button.
      extension_menus_.push_back(std::make_unique<ExtensionTileMenu>(action));
      tile->set_context_menu_controller(extension_menus_.back().get());
    }
  }

  // The extensions menu: each extension's site access, pinning, Manage.
  if (extensions && extensions->GetExtensionsButton()) {
    Tile* menu = AddTile(
        toolbar_grid_, kExtensionsMenuTileElementId,
        ExtensionsToolbarViewModel::GetToolbarButtonTooltipText(
            ExtensionsToolbarViewModel::ExtensionsToolbarButtonState::kDefault),
        base::BindRepeating(&SiteActionsView::OnExtensionsMenuPressed,
                            base::Unretained(this)));
    menu->SetVectorIcon(ExtensionsToolbarViewModel::GetToolbarButtonIcon(
        ExtensionsToolbarViewModel::ExtensionsToolbarButtonState::kDefault));
  }

  if (toolbar_grid_->children().empty()) {
    views::Label* title = std::exchange(extensions_title_, nullptr).get();
    TileGrid* grid = std::exchange(toolbar_grid_, nullptr).get();
    RemoveChildViewT(title);
    RemoveChildViewT(grid);
  }
}

SiteActionsView::Tile* SiteActionsView::AddTile(
    TileGrid* grid,
    ui::ElementIdentifier id,
    const std::u16string& name,
    base::RepeatingClosure pressed) {
  auto tile = std::make_unique<Tile>(base::BindRepeating(
      [](base::RepeatingClosure pressed, const ui::Event&) { pressed.Run(); },
      std::move(pressed)));
  tile->SetName(name);
  if (id) {
    tile->SetProperty(views::kElementIdentifierKey, id);
  }
  return grid->AddChildView(std::move(tile));
}

void SiteActionsView::OnThemeChanged() {
  views::View::OnThemeChanged();
  const BubbleLook look =
      ComputeBubbleLook(GetColorProvider(), GetBubbleTint(browser_));
  // The cards' translucent white over the popup, and a touch of the text
  // color over that while hovered.
  const SkColor card =
      color_utils::GetResultingPaintColor(look.card, look.background);
  const SkColor hover = color_utils::AlphaBlend(look.text, card, 0.08f);
  for (TileGrid* grid : {quick_grid_.get(), toolbar_grid_.get()}) {
    if (!grid) {
      continue;
    }
    for (views::View* child : grid->children()) {
      static_cast<Tile*>(child)->SetColors(card, hover, look.text);
    }
  }
  if (extensions_title_) {
    extensions_title_->SetEnabledColor(look.text_dim);
  }
}

void SiteActionsView::OnPinPressed() {
  BrowserWindowInterface* browser = browser_;
  CloseBubble();
  TogglePinTab(browser);
}

void SiteActionsView::OnScreenshotPressed() {
  content::WebContents* contents = contents_.get();
  CloseBubble();
  TakeScreenshot(contents);
}

void SiteActionsView::OnSharePressed() {
  // On macOS the popup closes as the system's picker opens, beside site
  // info; elsewhere the menu opens on the tile and the popup closes after
  // a choice.
#if BUILDFLAG(IS_MAC)
  views::View* anchor = header_->GetSiteInfoAnchorView();
#else
  views::View* anchor = share_tile_;
#endif
  share_popup_->Show(anchor, base::BindOnce(&SiteActionsView::CloseBubble,
                                            weak_factory_.GetWeakPtr()));
}

void SiteActionsView::OnCopyLinkPressed() {
  BrowserWindowInterface* browser = browser_;
  CloseBubble();
  chrome::ExecuteCommand(browser, IDC_COPY_URL);
}

void SiteActionsView::OnReaderPressed() {
  BrowserWindowInterface* browser = browser_;
  CloseBubble();
  if (ReaderMode* reader = ReaderMode::From(browser)) {
    reader->Toggle();
  }
}

void SiteActionsView::OnTranslatePressed() {
  SidebarHeader* header = header_;
  CloseBubble();
  if (header) {
    header->PressTranslate(header->GetSiteInfoAnchorView());
  }
}

void SiteActionsView::OnDarkModePressed() {
  content::WebContents* contents = contents_.get();
  CloseBubble();
  if (contents) {
    SetDarkModeForSite(contents, !dark_mode::IsEnabledFor(contents));
  }
}

void SiteActionsView::OnShieldPressed() {
  SidebarHeader* header = header_;
  CloseBubble();
  if (header) {
    header->ToggleShieldPanel(header->GetSiteInfoAnchorView());
  }
}

void SiteActionsView::OnExtensionPressed(const std::string& action_id) {
  ExtensionsToolbarDesktop* extensions = header_->GetExtensionsToolbar();
  if (!extensions) {
    return;
  }
  // Its popup, if it has one, points at site info (AdjustBubbleForSidebar()).
  extensions->GetToolbarViewModel()->ExecuteUserAction(
      action_id, ToolbarActionViewModel::InvocationSource::kMenuEntry);
  CloseBubble();
}

void SiteActionsView::OnDownloadsPressed() {
  // The downloads bubble, pointing at site info: its button isn't drawn, or
  // isn't there (then ShowWithoutRecentDownloads() falls back to it).
  DownloadToolbarUIController* controller =
      DownloadToolbarUIController::From(browser_);
  CloseBubble();
  if (controller) {
    controller->InvokeUI();
  }
}

void SiteActionsView::OnPinnedActionPressed(int action_id) {
  PinnedToolbarActionsContainer* pinned = header_->GetPinnedToolbarActions();
  actions::ActionItem* item =
      pinned ? pinned->GetActionItemFor(action_id) : nullptr;
  if (!item) {
    return;
  }
  // The downloads bubble points at site info, as an extension's popup.
  item->InvokeAction();
  CloseBubble();
}

void SiteActionsView::OnExtensionsMenuPressed() {
  ExtensionsToolbarDesktop* extensions = header_->GetExtensionsToolbar();
  if (!extensions || !extensions->GetExtensionsButton()) {
    return;
  }
  extensions->GetExtensionsButton()->ToggleExtensionsMenu();
  CloseBubble();
}

void SiteActionsView::CloseBubble() {
  if (views::Widget* widget = GetWidget()) {
    widget->CloseWithReason(views::Widget::ClosedReason::kUnspecified);
  }
}

BEGIN_METADATA(SiteActionsView)
END_METADATA

void AddSiteActions(views::View* page, content::WebContents* contents) {
  tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  BrowserWindowInterface* browser =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  SidebarHeader* header = browser ? SidebarHeader::From(browser) : nullptr;
  // In the sidebar's site info, or Compass's toolbar's (without the
  // Extensions grid: the toolbar has them).
  if (!header ||
      !(header->HoldsToolbarControls() || header->StylesToolbar()) ||
      !tab->IsActivated()) {
    return;
  }
  page->AddChildView(std::make_unique<SiteActionsView>(
      browser, header, contents, /*quick_actions=*/true));
}

SiteActionsBubble::SiteActionsBubble() = default;
SiteActionsBubble::~SiteActionsBubble() {
  // The widget before its delegate.
  widget.reset();
}

std::unique_ptr<SiteActionsBubble> ShowSiteActionsBubble(
    BrowserWindowInterface* browser,
    SidebarHeader* header,
    views::View* anchor,
    content::WebContents* contents,
    base::OnceClosure closed) {
  // Page info's width.
  constexpr int kBubbleWidth = 320;
  auto bubble = std::make_unique<SiteActionsBubble>();
  bubble->delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, GetArrowTowardPage(anchor, views::BubbleBorder::TOP_LEFT));
  views::BubbleDialogDelegate* delegate = bubble->delegate.get();
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->SetShowCloseButton(false);
  delegate->set_fixed_width(kBubbleWidth);
  // The section's own insets at its sides and bottom.
  delegate->set_margins(gfx::Insets::TLBR(kSectionInset, 0, 0, 0));
  delegate->SetAccessibleTitle(
      l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_TOOLBAR_BUTTON));
  delegate->SetHighlightedElement(SidebarHeader::kSiteInfoButtonElementId);
  if (const ui::ColorProvider* provider = anchor->GetColorProvider()) {
    delegate->SetBackgroundColor(ui::ColorVariant(
        ComputeBubbleLook(provider, GetBubbleTint(browser)).background));
  }
  delegate->SetContentsView(std::make_unique<SiteActionsView>(
      browser, header, contents, /*quick_actions=*/false));
  bubble->widget = views::BubbleDialogDelegate::CreateBubble(
      delegate, base::BindOnce(
                    [](base::OnceClosure closed, views::Widget::ClosedReason) {
                      std::move(closed).Run();
                    },
                    std::move(closed)));
  bubble->widget->Show();
  return bubble;
}

}  // namespace compass
