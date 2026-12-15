// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/site_actions/address_actions.h"

#include <string>
#include <utility>

#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/grit/generated_resources.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/easels/easel_capture.h"
#include "compass/browser/ui/send_tab/send_to_devices.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/omnibox/browser/vector_icons.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/send_tab_to_self/metrics_util.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/view.h"

#if BUILDFLAG(IS_MAC)
#include "compass/browser/ui/views/site_actions/share_picker_mac.h"
#endif

namespace compass {

namespace {

// The ids kept in prefs::kAddressActions.
const char* ActionId(AddressAction action) {
  switch (action) {
    case AddressAction::kPinTab:
      return "pin_tab";
    case AddressAction::kScreenshot:
      return "screenshot";
    case AddressAction::kShare:
      return "share";
    case AddressAction::kCopyLink:
      return "copy_link";
    case AddressAction::kReader:
      return "reader";
    case AddressAction::kTranslate:
      return "translate";
    case AddressAction::kShield:
      return "shield";
  }
}

// The Share menu's "Send to Your Devices": one per device, from here.
constexpr int kSendToDeviceFirst = 1000;

// The window's sidebar entry for its active tab, as the command bar's Pin
// and Unpin find it (CommandBarPageHandler::GetActiveNode()): a split pane
// moves with its split.
SidebarNode* GetActiveEntry(BrowserWindowInterface* browser,
                            WindowFeatures** features_out) {
  WindowFeatures* features = WindowFeatures::From(browser);
  tabs::TabInterface* tab = browser ? browser->GetActiveTabInterface() : nullptr;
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
#else
// The Share menu's browser commands (macOS has the system's picker, with
// Create QR Code in it).
constexpr int kShareCommands[] = {IDC_QRCODE_GENERATOR, IDC_ROUTE_MEDIA,
                                  IDC_SAVE_PAGE};
#endif

}  // namespace

bool IsInAddress(const PrefService& prefs, AddressAction action) {
  if (action == AddressAction::kReader) {
    return prefs.GetBoolean(prefs::kShowReaderButton);
  }
  const base::ListValue& list = prefs.GetList(prefs::kAddressActions);
  return list.contains(ActionId(action));
}

void SetInAddress(PrefService& prefs, AddressAction action, bool in_address) {
  if (action == AddressAction::kReader) {
    prefs.SetBoolean(prefs::kShowReaderButton, in_address);
    return;
  }
  if (IsInAddress(prefs, action) == in_address) {
    return;
  }
  ScopedListPrefUpdate update(&prefs, prefs::kAddressActions);
  const std::string id = ActionId(action);
  if (in_address) {
    update->Append(id);
  } else {
    update->EraseValue(base::Value(id));
  }
}

int AddressActionMenuLabel(const PrefService& prefs, AddressAction action) {
  return IsInAddress(prefs, action) ? IDS_COMPASS_ADDRESS_ACTION_UNPIN
                                    : IDS_COMPASS_ADDRESS_ACTION_PIN;
}

AddressActionMenu::AddressActionMenu(PrefService* prefs, AddressAction action)
    : prefs_(prefs), action_(action) {}

AddressActionMenu::~AddressActionMenu() = default;

void AddressActionMenu::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  model_ = std::make_unique<ui::SimpleMenuModel>(this);
  model_->AddItemWithStringId(kToggleCommandId,
                              AddressActionMenuLabel(*prefs_, action_));
  runner_ = std::make_unique<views::MenuRunner>(
      model_.get(), views::MenuRunner::CONTEXT_MENU);
  runner_->RunMenuAt(source->GetWidget(), nullptr, gfx::Rect(point, gfx::Size()),
                     views::MenuAnchorPosition::kTopLeft, source_type);
}

void AddressActionMenu::ExecuteCommand(int command_id, int event_flags) {
  if (command_id == kToggleCommandId) {
    SetInAddress(*prefs_, action_, !IsInAddress(*prefs_, action_));
  }
}

DownloadsRowMenu::DownloadsRowMenu(PrefService* prefs) : prefs_(prefs) {}

DownloadsRowMenu::~DownloadsRowMenu() = default;

void DownloadsRowMenu::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  model_ = std::make_unique<ui::SimpleMenuModel>(this);
  model_->AddItemWithStringId(
      kToggleCommandId, prefs_->GetBoolean(prefs::kDownloadsInRow)
                            ? IDS_SIDE_PANEL_TOOLBAR_BUTTON_CXMENU_UNPIN
                            : IDS_SIDE_PANEL_TOOLBAR_BUTTON_CXMENU_PIN);
  runner_ = std::make_unique<views::MenuRunner>(
      model_.get(), views::MenuRunner::CONTEXT_MENU);
  runner_->RunMenuAt(source->GetWidget(), nullptr, gfx::Rect(point, gfx::Size()),
                     views::MenuAnchorPosition::kTopLeft, source_type);
}

void DownloadsRowMenu::ExecuteCommand(int command_id, int event_flags) {
  if (command_id == kToggleCommandId) {
    prefs_->SetBoolean(prefs::kDownloadsInRow,
                       !prefs_->GetBoolean(prefs::kDownloadsInRow));
  }
}

bool CanTogglePinTab(BrowserWindowInterface* browser, bool* pinned) {
  WindowFeatures* features = nullptr;
  SidebarNode* entry = GetActiveEntry(browser, &features);
  if (!entry) {
    *pinned = false;
    return false;
  }
  SpaceModel& space = features->space_model();
  *pinned = space.pinned_root()->Contains(entry);
  // Not for a favorite, nor off the record, which has no Pinned.
  if (features->service().space_list().favorites().Contains(entry)) {
    return false;
  }
  return *pinned || (space.has_pinned() &&
                     space.CanMove(entry, space.pinned_root()));
}

void TogglePinTab(BrowserWindowInterface* browser) {
  WindowFeatures* features = nullptr;
  SidebarNode* entry = GetActiveEntry(browser, &features);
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
}

bool CanTakeScreenshot(content::WebContents* contents) {
  return contents && easels::CanCaptureScreenshot(contents);
}

void TakeScreenshot(content::WebContents* contents) {
  if (CanTakeScreenshot(contents)) {
    // The overlay takes the page's keys (Esc cancels).
    easels::StartCaptureScreenshot(contents);
    contents->Focus();
  }
}

const gfx::VectorIcon& ShareIcon() {
#if BUILDFLAG(IS_MAC)
  return omnibox::kIosShareIcon;
#elif BUILDFLAG(IS_WIN)
  return omnibox::kShareWindowsIcon;
#else
  return omnibox::kShareIcon;
#endif
}

SharePopup::SharePopup(BrowserWindowInterface* browser,
                       content::WebContents* contents)
    : browser_(browser),
      contents_(contents ? contents->GetWeakPtr() : nullptr) {
  if (contents) {
    targets_ = send_to_devices::GetTargets(
        Profile::FromBrowserContext(contents->GetBrowserContext()),
        contents->GetLastCommittedURL());
  }
}

SharePopup::~SharePopup() = default;

bool SharePopup::CanShare() const {
#if BUILDFLAG(IS_MAC)
  // The page to share: a web page or a file.
  const GURL url = contents_ ? contents_->GetLastCommittedURL() : GURL();
  return url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile();
#else
  if (!contents_) {
    return false;
  }
  if (!targets_.empty()) {
    return true;
  }
  for (int id : kShareCommands) {
    if (IsCommandIdEnabled(id)) {
      return true;
    }
  }
  return false;
#endif
}

void SharePopup::Show(views::View* anchor, base::OnceClosure done) {
  done_ = std::move(done);
#if BUILDFLAG(IS_MAC)
  // The system's picker (AirDrop, Messages, Mail, ...), after Compass's own:
  // the user's devices over Compass sync, and a QR code.
  if (!CanShare()) {
    return;
  }
  content::WebContents* contents = contents_.get();
  std::vector<SharePickerItem> items;
  for (const syncer::RemoteDeviceInfo& device : targets_) {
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
  const GURL url = contents->GetLastCommittedURL();
  if (done_) {
    std::move(done_).Run();
  }
  ShowSharePicker(anchor, url, std::move(items));
#else
  model_ = std::make_unique<ui::SimpleMenuModel>(this);
  devices_model_ = std::make_unique<ui::SimpleMenuModel>(this);
  for (size_t i = 0; i < targets_.size(); ++i) {
    devices_model_->AddItem(kSendToDeviceFirst + static_cast<int>(i),
                            base::UTF8ToUTF16(targets_[i].device_name));
  }
  if (!targets_.empty()) {
    model_->AddSubMenuWithStringId(kSendToDeviceFirst - 1,
                                   IDS_COMPASS_SIDEBAR_MENU_SEND_TO_DEVICES,
                                   devices_model_.get());
  }
  model_->AddItemWithStringId(IDC_QRCODE_GENERATOR,
                              IDS_COMPASS_SITE_ACTIONS_QR_CODE);
  model_->AddItemWithStringId(IDC_ROUTE_MEDIA,
                              IDS_MEDIA_ROUTER_MENU_ITEM_TITLE);
  model_->AddSeparator(ui::NORMAL_SEPARATOR);
  model_->AddItemWithStringId(IDC_SAVE_PAGE, IDS_SAVE_PAGE);
  runner_ = std::make_unique<views::MenuRunner>(
      model_.get(), views::MenuRunner::HAS_MNEMONICS);
  runner_->RunMenuAt(anchor->GetWidget(), nullptr,
                     anchor->GetBoundsInScreen(),
                     views::MenuAnchorPosition::kTopLeft,
                     ui::mojom::MenuSourceType::kNone);
#endif
}

bool SharePopup::IsCommandIdEnabled(int command_id) const {
  // "Send to Your Devices" and its devices.
  if (command_id >= kSendToDeviceFirst - 1) {
    return true;
  }
  return chrome::IsCommandEnabled(browser_, command_id);
}

void SharePopup::ExecuteCommand(int command_id, int event_flags) {
  BrowserWindowInterface* browser = browser_;
  base::WeakPtr<content::WebContents> contents = contents_;
  std::optional<syncer::RemoteDeviceInfo> device;
  if (command_id >= kSendToDeviceFirst &&
      static_cast<size_t>(command_id - kSendToDeviceFirst) < targets_.size()) {
    device = targets_[command_id - kSendToDeviceFirst];
  }
  // May delete this.
  if (done_) {
    std::move(done_).Run();
  }
  if (device) {
    SendToDevice(contents, *device);
  } else if (command_id < kSendToDeviceFirst) {
    chrome::ExecuteCommand(browser, command_id);
  }
}

}  // namespace compass
