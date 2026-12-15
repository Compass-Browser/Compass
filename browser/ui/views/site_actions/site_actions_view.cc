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
#include "compass/browser/ui/views/reader/reader_mode.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "components/prefs/pref_service.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/easels/easel_capture.h"
#include "compass/browser/ui/send_tab/send_to_devices.h"
#include "compass/browser/ui/views/bubble_look.h"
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
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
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
constexpr int kTileRadius = 10;
constexpr int kIconSize = 20;
// Extension icons come with their badge, at the toolbar's size.
constexpr int kExtensionIconSize = 28;
constexpr int kSectionInset = 12;
constexpr int kSectionGap = 8;

#if !BUILDFLAG(IS_MAC)
// The Share menu's browser commands (macOS has the system's picker, with
// Create QR Code in it).
constexpr int kShareCommands[] = {IDC_QRCODE_GENERATOR, IDC_ROUTE_MEDIA,
                                  IDC_SAVE_PAGE};
#endif
// The Share menu's "Send to Your Devices": one per device, from here.
constexpr int kSendToDeviceFirst = 1000;

// Sends |contents|' page to |device| over Compass sync, as the sidebar's
// "Send to Your Devices" does.
void SendToDevice(base::WeakPtr<content::WebContents> contents,
                  const syncer::RemoteDeviceInfo& device) {
  if (!contents) {
    return;
  }
  send_to_devices::Send(
      Profile::FromBrowserContext(contents->GetBrowserContext()),
      contents->GetLastCommittedURL(), contents->GetTitle(), device,
      contents.get(), send_tab_to_self::ShareEntryPoint::kShareMenu);
}

#if BUILDFLAG(IS_MAC)
// The page to share: a web page or a file.
bool CanShare(content::WebContents* contents) {
  const GURL url = contents ? contents->GetLastCommittedURL() : GURL();
  return url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile();
}

// An SF Symbol for |device|.
std::string DeviceSymbol(const syncer::RemoteDeviceInfo& device) {
  switch (device.form_factor) {
    case syncer::DeviceInfo::FormFactor::kPhone:
      return "iphone";
    case syncer::DeviceInfo::FormFactor::kTablet:
      return "ipad";
    default:
      return "laptopcomputer";
  }
}
#endif

const gfx::VectorIcon& ShareIcon() {
#if BUILDFLAG(IS_MAC)
  return omnibox::kIosShareIcon;
#elif BUILDFLAG(IS_WIN)
  return omnibox::kShareWindowsIcon;
#else
  return omnibox::kShareIcon;
#endif
}

// The window's sidebar entry for its active tab, as the command bar's Pin
// and Unpin find it (CommandBarPageHandler::GetActiveNode()): a split pane
// moves with its split.
SidebarNode* GetActiveEntry(BrowserWindowInterface* browser,
                            WindowFeatures** features_out) {
  WindowFeatures* features = WindowFeatures::From(browser);
  tabs::TabInterface* tab = browser->GetActiveTabInterface();
  if (!features || features->swapped_away() || features->is_parking_window() ||
      !features->has_tab_strip_bridge() || !tab) {
    return nullptr;
  }
  SidebarNode* node = features->tab_strip_bridge().GetNode(tab);
  if (!node) {
    return nullptr;
  }
  *features_out = features;
  return node->parent() && node->parent()->type() == SidebarNode::Type::kSplit
             ? node->parent()
             : node;
}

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

void SiteActionsView::AddQuickActions() {
  quick_grid_ = AddChildView(std::make_unique<TileGrid>());

  WindowFeatures* features = nullptr;
  SidebarNode* entry = GetActiveEntry(browser_, &features);
  const bool pinned =
      entry && features->space_model().pinned_root()->Contains(entry);
  const bool favorite =
      entry && features->service().space_list().favorites().Contains(entry);
  Tile* pin = AddTile(
      quick_grid_, kPinTileElementId,
      l10n_util::GetStringUTF16(pinned ? IDS_COMPASS_COMMAND_BAR_UNPIN_TAB
                                       : IDS_COMPASS_COMMAND_BAR_PIN_TAB),
      base::BindRepeating(&SiteActionsView::OnPinPressed,
                          base::Unretained(this)));
  pin->SetVectorIcon(pinned ? kKeepOffIcon : kKeepIcon);
  // Not for a favorite, nor off the record, which has no Pinned.
  pin->SetEnabled(
      entry && !favorite &&
      (pinned || (features->space_model().has_pinned() &&
                  features->space_model().CanMove(
                      entry, features->space_model().pinned_root()))));

  Tile* screenshot =
      AddTile(quick_grid_, kScreenshotTileElementId,
              l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_SCREENSHOT),
              base::BindRepeating(&SiteActionsView::OnScreenshotPressed,
                                  base::Unretained(this)));
  screenshot->SetVectorIcon(kScreenshotRegionIcon);
  screenshot->SetEnabled(easels::CanCaptureScreenshot(contents_.get()));

  share_tile_ =
      AddTile(quick_grid_, kShareTileElementId,
              l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_SHARE),
              base::BindRepeating(&SiteActionsView::OnSharePressed,
                                  base::Unretained(this)));
  share_tile_->SetVectorIcon(ShareIcon());
  if (contents_) {
    send_targets_ = send_to_devices::GetTargets(
        Profile::FromBrowserContext(contents_->GetBrowserContext()),
        contents_->GetLastCommittedURL());
  }
#if BUILDFLAG(IS_MAC)
  share_tile_->SetEnabled(CanShare(contents_.get()));
#else
  share_tile_->SetEnabled(!send_targets_.empty() ||
                          std::ranges::any_of(kShareCommands, [this](int id) {
                            return IsCommandIdEnabled(id);
                          }));
#endif

  Tile* copy_link =
      AddTile(quick_grid_, kCopyLinkTileElementId,
              l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_COPY_LINK),
              base::BindRepeating(&SiteActionsView::OnCopyLinkPressed,
                                  base::Unretained(this)));
  copy_link->SetVectorIcon(vector_icons::kLinkIcon);
  copy_link->SetEnabled(chrome::IsCommandEnabled(browser_, IDC_COPY_URL));

  // Reader, on an article, when the address has no button for it
  // (prefs::kShowReaderButton; docs/design/reader-mode.md).
  ReaderMode* reader = ReaderMode::From(browser_);
  if (reader && reader->IsAvailable() &&
      !browser_->GetProfile()->GetPrefs()->GetBoolean(
          prefs::kShowReaderButton)) {
    Tile* tile = AddTile(
        quick_grid_, kReaderTileElementId,
        l10n_util::GetStringUTF16(reader->IsShowing()
                                      ? IDS_COMPASS_SIDEBAR_HEADER_HIDE_READER
                                      : IDS_COMPASS_SIDEBAR_HEADER_SHOW_READER),
        base::BindRepeating(&SiteActionsView::OnReaderPressed,
                            base::Unretained(this)));
    tile->SetVectorIcon(kMenuBookIcon);
  }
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
  if (download_button && download_button->GetVisible()) {
    downloads->SetImage(ui::ImageModel::FromImageSkia(
        download_button->GetImage(views::Button::STATE_NORMAL)));
  } else {
    downloads->SetVectorIcon(kDownloadIcon);
  }

  // The other pinned actions that show (Compass pins none by default).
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
    std::vector<std::string> ids;
    // Pinned ones first, unless they have their row under the pill.
    const bool pinned_in_row = header_->ShowsPinnedExtensionsRow();
    std::vector<std::string> pinned_ids;
    for (const auto& id : model->GetPinnedActionIds()) {
      pinned_ids.push_back(id);
      if (!pinned_in_row) {
        ids.push_back(id);
      }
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
      tile->SetImage(action->GetIcon(
          contents_.get(), gfx::Size(kExtensionIconSize, kExtensionIconSize)));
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

bool SiteActionsView::IsCommandIdEnabled(int command_id) const {
  // "Send to Your Devices" and its devices.
  if (command_id >= kSendToDeviceFirst - 1) {
    return true;
  }
  return chrome::IsCommandEnabled(browser_, command_id);
}

void SiteActionsView::ExecuteCommand(int command_id, int event_flags) {
  BrowserWindowInterface* browser = browser_;
  base::WeakPtr<content::WebContents> contents = contents_;
  std::optional<syncer::RemoteDeviceInfo> device;
  if (command_id >= kSendToDeviceFirst &&
      static_cast<size_t>(command_id - kSendToDeviceFirst) <
          send_targets_.size()) {
    device = send_targets_[command_id - kSendToDeviceFirst];
  }
  CloseBubble();
  if (device) {
    SendToDevice(contents, *device);
  } else if (command_id < kSendToDeviceFirst) {
    chrome::ExecuteCommand(browser, command_id);
  }
}

void SiteActionsView::OnPinPressed() {
  WindowFeatures* features = nullptr;
  SidebarNode* entry = GetActiveEntry(browser_, &features);
  if (!entry) {
    return;
  }
  SpaceModel& space = features->space_model();
  if (space.pinned_root()->Contains(entry)) {
    if (space.CanMove(entry, space.today_root())) {
      space.Move(entry, space.today_root(), 0);
    }
  } else if (space.CanMove(entry, space.pinned_root())) {
    space.Move(entry, space.pinned_root(),
               space.pinned_root()->children().size());
  }
  CloseBubble();
}

void SiteActionsView::OnScreenshotPressed() {
  content::WebContents* contents = contents_.get();
  CloseBubble();
  if (contents && easels::CanCaptureScreenshot(contents)) {
    // The overlay takes the page's keys (Esc cancels).
    easels::StartCaptureScreenshot(contents);
    contents->Focus();
  }
}

void SiteActionsView::OnSharePressed() {
#if BUILDFLAG(IS_MAC)
  // The system's picker (AirDrop, Messages, Mail, ...), after Compass's own:
  // the user's devices over Compass sync, and a QR code.
  content::WebContents* contents = contents_.get();
  if (!CanShare(contents)) {
    return;
  }
  std::vector<SharePickerItem> items;
  for (const syncer::RemoteDeviceInfo& device : send_targets_) {
    items.emplace_back(
        l10n_util::GetStringFUTF16(IDS_COMPASS_SITE_ACTIONS_SEND_TO_DEVICE,
                                   base::UTF8ToUTF16(device.device_name)),
        DeviceSymbol(device),
        base::BindRepeating(&SendToDevice, contents->GetWeakPtr(), device));
  }
  if (chrome::IsCommandEnabled(browser_, IDC_QRCODE_GENERATOR)) {
    items.emplace_back(
        l10n_util::GetStringUTF16(IDS_COMPASS_SITE_ACTIONS_QR_CODE), "qrcode",
        base::BindRepeating(
            [](base::WeakPtr<content::WebContents> contents) {
              tabs::TabInterface* tab =
                  contents
                      ? tabs::TabInterface::MaybeGetFromContents(contents.get())
                      : nullptr;
              if (tab && tab->IsActivated()) {
                chrome::ExecuteCommand(tab->GetBrowserWindowInterface(),
                                       IDC_QRCODE_GENERATOR);
              }
            },
            contents->GetWeakPtr()));
  }
  // Beside site info, as the popup closes.
  views::View* anchor = header_->GetSiteInfoAnchorView();
  const GURL url = contents->GetLastCommittedURL();
  CloseBubble();
  ShowSharePicker(anchor, url, std::move(items));
#else
  share_menu_model_ = std::make_unique<ui::SimpleMenuModel>(this);
  devices_menu_model_ = std::make_unique<ui::SimpleMenuModel>(this);
  for (size_t i = 0; i < send_targets_.size(); ++i) {
    devices_menu_model_->AddItem(
        kSendToDeviceFirst + static_cast<int>(i),
        base::UTF8ToUTF16(send_targets_[i].device_name));
  }
  if (!send_targets_.empty()) {
    share_menu_model_->AddSubMenuWithStringId(
        kSendToDeviceFirst - 1, IDS_COMPASS_SIDEBAR_MENU_SEND_TO_DEVICES,
        devices_menu_model_.get());
  }
  share_menu_model_->AddItemWithStringId(IDC_QRCODE_GENERATOR,
                                         IDS_COMPASS_SITE_ACTIONS_QR_CODE);
  share_menu_model_->AddItemWithStringId(IDC_ROUTE_MEDIA,
                                         IDS_MEDIA_ROUTER_MENU_ITEM_TITLE);
  share_menu_model_->AddSeparator(ui::NORMAL_SEPARATOR);
  share_menu_model_->AddItemWithStringId(IDC_SAVE_PAGE, IDS_SAVE_PAGE);
  share_menu_runner_ = std::make_unique<views::MenuRunner>(
      share_menu_model_.get(), views::MenuRunner::HAS_MNEMONICS);
  share_menu_runner_->RunMenuAt(
      GetWidget(), nullptr, share_tile_->GetBoundsInScreen(),
      views::MenuAnchorPosition::kTopLeft, ui::mojom::MenuSourceType::kNone);
#endif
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
  if (!header || !header->HoldsToolbarControls() || !tab->IsActivated()) {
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
