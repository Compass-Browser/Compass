// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/command_bar/command_bar.h"

#include <algorithm>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "compass/browser/ui/new_tab/new_tab_page.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/ui/app_menu_sync.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "compass/browser/ui/reports/feedback_dialog.h"
#include "compass/browser/ui/reports/reports_service.h"
#include "compass/browser/shortcuts/shortcut_settings.h"
#include "compass/browser/ui/views/tab_switcher/tab_switcher.h"
#include "compass/browser/window_sync/window_features.h"
#include "chrome/browser/platform_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/desktop_browser_window_capabilities.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/bubble/webui_bubble_dialog_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/webui/top_chrome/webui_contents_wrapper.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "compass/browser/ui/webui/command_bar/command_bar_page_handler.h"
#include "compass/browser/ui/easels/easel_capture.h"
#include "compass/browser/ui/views/claude/claude_panel.h"
#include "compass/browser/ui/views/dev_mode/dev_mode_controller.h"
#include "compass/browser/ui/views/frame/window_frame.h"
#include "compass/browser/ui/views/little_window/little_window.h"
#include "compass/browser/ui/views/peek/peek.h"
#include "compass/browser/ui/views/reader/reader_mode.h"
#include "compass/browser/ui/views/sidebar/compass_sidebar_view.h"
#include "compass/browser/ui/webui/command_bar/command_bar_ui.h"
#include "compass/browser/ui/webui/sidebar/sidebar_page_handler.h"
#include "compass/browser/window_sync/empty_tab.h"
#include "compass/browser/window_sync/pin_tab.h"
#include "compass/browser/window_sync/undo_close.h"
#include "compass/common/compass_url.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/base_window.h"
#include "base/memory/raw_ptr.h"
#include "ui/color/color_variant.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/bubble/bubble_anchor.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/webview/web_contents_set_background_color.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/event_monitor.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/frame_view.h"
#include "ui/views/window/non_client_view.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_MAC)
#include "compass/browser/ui/cocoa/shortcuts_mac.h"
#elif BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
#include "compass/browser/shortcuts/shortcuts_table.h"
#endif

namespace compass {

namespace {

// The bar's bubble. While its window isn't the active one (a tab dragged out
// of the sidebar just went into a little window, leaving the window on its
// empty page, which opens the bar), it shows without taking the activation:
// on macOS a key child window brings its window to the front, over the one
// that's active. It takes it once its window is active again
// (CommandBar::OnWidgetActivationChanged()).
class CommandBarBubble : public WebUIBubbleDialogView {
  METADATA_HEADER(CommandBarBubble, WebUIBubbleDialogView)

 public:
  CommandBarBubble(BrowserWindowInterface* browser,
                   base::WeakPtr<WebUIContentsWrapper> contents,
                   const gfx::Rect& anchor,
                   views::BubbleBorder::Arrow arrow)
      : WebUIBubbleDialogView(views::BubbleAnchor(),
                              std::move(contents),
                              anchor,
                              arrow),
        browser_(browser) {}

  // WebUIContentsWrapper::Host:
  void ShowUI() override {
    views::Widget* widget = GetWidget();
    ui::BaseWindow* window = browser_->GetWindow();
    if (widget && !widget->IsClosed() && window && !window->IsActive()) {
      widget->ShowInactive();
      return;
    }
    WebUIBubbleDialogView::ShowUI();
  }

 private:
  const raw_ptr<BrowserWindowInterface> browser_;
};

BEGIN_METADATA(CommandBarBubble)
END_METADATA

using command_bar::mojom::Mode;

// The bar's tallest: the field (59) over the results at their max-height
// (480, with their 8 + 8 padding and the 1 divider above them), in
// resources/sidebar/command_bar/app.css. It hangs so that at this height it
// would be centered vertically, as it grows downward from its top.
constexpr int kMaxHeight = 59 + 1 + 8 + 480 + 8;
// The same when compact (prefs::kCommandBarCompact): a 44 field, and 4 + 4
// padding around the results.
constexpr int kCompactMaxHeight = 44 + 1 + 4 + 480 + 4;
// But never closer than this to the top of the area it's centered on.
constexpr int kMinTopOffset = 48;

// The text the bar starts from in current-entry mode: the active tab's URL,
// unless it's a new tab page.
std::u16string GetCurrentUrlText(BrowserWindowInterface* browser) {
  tabs::TabInterface* tab = browser->GetActiveTabInterface();
  if (!tab) {
    return std::u16string();
  }
  const GURL url = ToChromeURL(tab->GetContents()->GetVisibleURL());
  if (IsEmptyTabURL(url)) {
    return std::u16string();
  }
  return base::UTF8ToUTF16(ToCompassURL(url).spec());
}

}  // namespace

DEFINE_USER_DATA(CommandBar);

CommandBar::CommandBar(BrowserWindowInterface* browser)
    : browser_(browser),
      space_shortcuts_(std::make_unique<SpaceShortcuts>(
          browser,
          base::BindRepeating(&CommandBar::CloseForSpaceSwitch,
                              base::Unretained(this)))),
      scoped_data_holder_(browser->GetUnownedUserDataHost(), *this) {}

CommandBar::~CommandBar() {
  StopWatching();
  Close();
}

// static
CommandBar* CommandBar::From(BrowserWindowInterface* browser) {
  return Get(browser->GetUnownedUserDataHost());
}

void CommandBar::Show(Mode mode, bool at_address_field) {
  // Elsewhere than it is: it opens again there.
  if (bubble_ && at_address_field != at_address_field_) {
    Close();
  }
  at_address_field_ = at_address_field;
  mode_ = mode;
  text_ = mode == Mode::kCurrentEntry ? GetCurrentUrlText(browser_)
                                      : std::u16string();
  if (bubble_) {
    // Start over in the new mode.
    if (CommandBarPageHandler* handler = GetPageHandler()) {
      handler->Open(mode_, text_, IsCompact(),
                    GetAddressFieldBounds().width());
    }
    return;
  }
  CountFeatureUse(reports::kFeatureCommandBarOpens);

  if (!BrowserView::GetBrowserViewForBrowser(browser_)) {
    return;
  }
  // Centered, or with its top left on the address field's, covering it.
  const gfx::Rect field = GetAddressFieldBounds();
  const gfx::Rect anchor =
      field.IsEmpty() ? gfx::Rect(GetAnchorPoint(), gfx::Size())
                      : gfx::Rect(field.origin(), gfx::Size(field.width(), 0));

  WebUIContentsWrapper* contents = GetOrCreateContents();
  auto bubble = std::make_unique<CommandBarBubble>(
      browser_, contents->GetWeakPtr(), anchor,
      field.IsEmpty() ? views::BubbleBorder::TOP_CENTER
                      : views::BubbleBorder::TOP_LEFT);
  bubble->set_parent_window(platform_util::GetViewForWindow(
      browser_->GetWindow()->GetNativeWindow()));
  const bool translucent = IsBubbleBackdropSupported();
  if (translucent) {
    // What's behind the window shows through the frame and the page
    // (GetOrCreateContents()), blurred, as through a translucent sidebar.
    bubble->SetBackgroundColor(ui::ColorVariant(SK_ColorTRANSPARENT));
  }
  bubble_ = bubble->GetWeakPtr();
  // Hidden until the page has shown the new state (ShowUI()).
  views::Widget* widget =
      views::BubbleDialogDelegateView::CreateBubble(std::move(bubble));
  if (translucent && widget->non_client_view() &&
      widget->non_client_view()->frame_view()) {
    // Under the page, inside the bubble's shadow.
    AddBubbleBackdrop(
        widget,
        widget->non_client_view()->frame_view()->GetBoundsForClientView(),
        bubble_->GetCornerRadius());
  }
  StopWatching();
  bubble_observation_.Observe(widget);
  space_shortcuts_->Register(widget->GetFocusManager());

  if (CommandBarPageHandler* handler = GetPageHandler()) {
    handler->Open(mode_, text_, IsCompact(),
                    GetAddressFieldBounds().width());
  }
  // Otherwise the page is still loading; OnPageHandlerCreated() opens it.
}

gfx::Point CommandBar::GetAnchorPoint() const {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  if (!browser_view) {
    return gfx::Point();
  }
  // Centered on the page, or on the whole window, sidebar included, as the
  // user chose (prefs::kCommandBarCentering).
  const bool on_window =
      browser_->GetProfile()->GetPrefs()->GetInteger(
          prefs::kCommandBarCentering) ==
      static_cast<int>(prefs::CommandBarCentering::kWindow);
  const gfx::Rect content =
      on_window ? browser_view->GetBoundsInScreen()
                : browser_view->contents_container()->GetBoundsInScreen();
  return gfx::Point(
      content.CenterPoint().x(),
      content.y() +
          std::max(kMinTopOffset,
                   (content.height() -
                    (IsCompact() ? kCompactMaxHeight : kMaxHeight)) /
                       2));
}

gfx::Rect CommandBar::GetAddressFieldBounds() const {
  if (!at_address_field_) {
    return gfx::Rect();
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  LocationBarView* location_bar =
      browser_view ? browser_view->GetLocationBarView() : nullptr;
  return location_bar && location_bar->IsDrawn()
             ? location_bar->GetBoundsInScreen()
             : gfx::Rect();
}

bool CommandBar::IsCompact() const {
  return browser_->GetProfile()->GetPrefs()->GetBoolean(
      prefs::kCommandBarCompact);
}

void CommandBar::Close() {
  StopWatching();
  space_shortcuts_->Unregister();
  if (bubble_ && bubble_->GetWidget()) {
    bubble_->GetWidget()->CloseNow();
  }
  bubble_ = nullptr;
}

void CommandBar::OnWidgetVisibilityChanged(views::Widget* widget,
                                           bool visible) {
  if (!bubble_observation_.IsObservingSource(widget) || !visible) {
    return;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  if (!browser_view || !browser_view->GetWidget()) {
    return;
  }
  if (!press_monitor_) {
    press_monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, browser_view->GetWidget()->GetNativeWindow(),
        {ui::EventType::kMousePressed});
  }
  if (!window_observation_.IsObserving()) {
    window_observation_.Observe(browser_view->GetWidget());
  }
  ActivateIfWindowActive();
}

void CommandBar::OnWidgetActivationChanged(views::Widget* widget,
                                           bool active) {
  // The window came forward with the bubble showing but not active (it
  // showed while the window was still coming forward): give it the typing,
  // so Esc and a click away close it as usual.
  if (active && window_observation_.IsObservingSource(widget)) {
    ActivateIfWindowActive();
  }
}

void CommandBar::OnWidgetDestroying(views::Widget* widget) {
  StopWatching();
  // Its focus manager goes with it.
  space_shortcuts_->Unregister();
}

void CommandBar::CloseForSpaceSwitch() {
  // The bubble's focus manager is running the shortcut: the widget hides now
  // and goes after it returns.
  StopWatching();
  space_shortcuts_->Unregister();
  if (bubble_ && bubble_->GetWidget()) {
    bubble_->GetWidget()->Close();
  }
  bubble_ = nullptr;
}

void CommandBar::OnEvent(const ui::Event& event) {
  if (press_monitor_) {
    OnWindowPress(press_monitor_->GetLastMouseLocation());
  }
}

void CommandBar::OnWindowPress(const gfx::Point& screen_point) {
  if (!IsShowing()) {
    return;
  }
  if (bubble_->GetWidget()->GetWindowBoundsInScreen().Contains(
          screen_point)) {
    return;
  }
  // Closing destroys the monitor that's calling: after it returns.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<CommandBar> bar,
             base::WeakPtr<WebUIBubbleDialogView> bubble) {
            // Unless it closed meanwhile, or another bubble opened.
            if (bar && bubble && bar->bubble_.get() == bubble.get()) {
              bar->Close();
            }
          },
          weak_factory_.GetWeakPtr(), bubble_));
}

void CommandBar::ActivateIfWindowActive() {
  if (!IsShowing() || !window_observation_.IsObserving()) {
    return;
  }
  views::Widget* bubble_widget = bubble_->GetWidget();
  if (window_observation_.GetSource()->IsActive() &&
      !bubble_widget->IsActive() && !bubble_widget->IsClosed()) {
    bubble_widget->Activate();
    // Typing goes to the page, as when it shows active (ShowUI()).
    if (content::WebContents* contents =
            bubble_->web_view()->GetWebContents()) {
      contents->Focus();
    }
  }
}

void CommandBar::StopWatching() {
  press_monitor_.reset();
  bubble_observation_.Reset();
  window_observation_.Reset();
}

bool CommandBar::IsShowing() const {
  return bubble_ && bubble_->GetWidget() && bubble_->GetWidget()->IsVisible();
}

void CommandBar::Preload() {
  GetOrCreateContents();
}

void CommandBar::OnPageHandlerCreated(CommandBarPageHandler* handler) {
  if (bubble_) {
    handler->Open(mode_, text_, IsCompact(),
                    GetAddressFieldBounds().width());
  }
}

content::WebContents* CommandBar::web_contents_for_testing() {
  return contents_ ? contents_->web_contents() : nullptr;
}

WebUIContentsWrapper* CommandBar::GetOrCreateContents() {
  if (!contents_) {
    contents_ = std::make_unique<WebUIContentsWrapperT<CommandBarUI>>(
        GURL(kCompassCommandBarURL), browser_->GetProfile(),
        IDS_TASK_MANAGER_TOOL_PREFIX);
    // The page asks for its window when it connects, which is later.
    webui::SetBrowserWindowInterface(contents_->web_contents(), browser_);
    if (IsBubbleBackdropSupported()) {
      // The bubble's backdrop shows through the page's tinted background
      // (command_bar.html).
      views::WebContentsSetBackgroundColor::CreateForWebContentsWithColor(
          contents_->web_contents(), SK_ColorTRANSPARENT);
    }
  }
  return contents_.get();
}

CommandBarPageHandler* CommandBar::GetPageHandler() {
  if (!contents_) {
    return nullptr;
  }
  CommandBarUI* ui =
      static_cast<WebUIContentsWrapperT<CommandBarUI>*>(contents_.get())
          ->GetWebUIController();
  return ui ? ui->page_handler() : nullptr;
}

namespace {

// The page of |browser|'s window that has the focus (the active tab's if
// the window has no focused view), if what's focused in it is editable: a
// field, or a document being edited.
content::WebContents* GetEditingContents(BrowserWindowInterface* browser) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  views::FocusManager* focus_manager =
      browser_view ? browser_view->GetFocusManager() : nullptr;
  views::View* focused =
      focus_manager ? focus_manager->GetFocusedView() : nullptr;
  content::WebContents* contents = nullptr;
  if (views::WebView* web_view = views::AsViewClass<views::WebView>(focused)) {
    contents = web_view->web_contents();
  } else if (!focused) {
    contents = browser->GetTabStripModel()->GetActiveWebContents();
  }
  return contents && contents->IsFocusedElementEditable() ? contents : nullptr;
}

}  // namespace

bool IsBrowserCommandEnabled(BrowserWindowInterface* browser, int id) {
  return id == IDC_RESTORE_TAB && CanUndoClose(browser);
}

bool IsBrowserCommandReserved(BrowserWindowInterface* browser, int id) {
  if (!browser->GetProfile()->GetPrefs()->GetBoolean(
          prefs::kBrowserShortcutsFirst)) {
    return false;
  }
  // While the settings page records keys, every key is the page's.
  if (ShortcutSettings::Get().recording()) {
    return false;
  }
  if (id == IDC_BACK || id == IDC_FORWARD || id == kUndoCloseTabCommand ||
      id == kRedoCloseTabCommand) {
    return false;
  }
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
  return std::ranges::any_of(GetCustomizableCommands(),
                             [id](const CustomizableCommand& command) {
                               return command.command == id;
                             });
#else
  return false;
#endif
}

namespace {

// New Incognito Window with one of the profile's incognito windows open:
// unless the user wants separate ones (prefs::IncognitoWindows; #52), that
// window comes forward with a new tab. Another would show the same space,
// the same tabs. False when there's none to bring forward.
bool FocusOpenIncognitoWindow(BrowserWindowInterface* browser) {
  Profile* profile = browser->GetProfile()->GetOriginalProfile();
  if (profile->GetPrefs()->GetInteger(prefs::kIncognitoWindows) !=
          static_cast<int>(prefs::IncognitoWindows::kFocusOpen) ||
      !profile->HasPrimaryOTRProfile()) {
    return false;
  }
  BrowserWindowInterface* open = nullptr;
  ProfileBrowserCollection::GetForProfile(
      profile->GetPrimaryOTRProfile(/*create_if_needed=*/false))
      ->ForEach(
          [&](BrowserWindowInterface* other) {
            WindowFeatures* features = WindowFeatures::From(other);
            if (other->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
                !other->capabilities()->IsAttemptingToCloseBrowser() &&
                features && !features->is_parking_window() &&
                !features->swapped_away()) {
              open = other;
            }
            return !open;
          },
          BrowserCollection::Order::kActivation);
  if (!open) {
    return false;
  }
  open->GetWindow()->Show();
  open->GetWindow()->Activate();
  chrome::ExecuteCommand(open, IDC_NEW_TAB);
  return true;
}

}  // namespace

bool HandleBrowserCommand(BrowserWindowInterface* browser, int id) {
  if (id == IDC_NEW_INCOGNITO_WINDOW && FocusOpenIncognitoWindow(browser)) {
    return true;
  }
  // Ctrl+Tab in recently used order (docs/design/sidebar.md, "Recent tabs").
  if (HandleTabSwitcherCommand(browser, id)) {
    return true;
  }
  if (id == kUndoCloseTabCommand || id == kRedoCloseTabCommand) {
    // They come only after the page passed on the keys (shortcuts_mac.h).
    // In text being edited, they're the Edit menu's Undo and Redo.
    if (content::WebContents* editing = GetEditingContents(browser)) {
      if (id == kUndoCloseTabCommand) {
        editing->Undo();
      } else {
        editing->Redo();
      }
    } else if (id == kUndoCloseTabCommand) {
      UndoClose(browser);
    } else {
      RedoClose(browser);
    }
    return true;
  }
  // Cmd+Shift+T and Reopen Closed Tab bring back the last closed entry,
  // loaded or not. Upstream's restore takes what Compass doesn't have (a
  // closed window). Not in a blank window, which has only its own.
  if (id == IDC_RESTORE_TAB && (UndoClose(browser) || IsBlankWindow(browser))) {
    return true;
  }
  if (id == kNewBlankWindowCommand) {
    OpenBlankWindow(browser);
    return true;
  }
  // Cmd+D and the Tab menu's Pin Tab (and its Option alternate) pin the
  // active entry in the sidebar, or unpin it. Upstream's own pinned flag
  // isn't Compass's Pinned: it never runs.
  if (id == IDC_WINDOW_PIN_TAB || id == IDC_PIN_TARGET_TAB) {
    TogglePinActiveEntry(browser);
    return true;
  }
  if (id == kToggleTabMuteCommand) {
    // The active tab (the focused pane of a split), as its speaker in the
    // sidebar would.
    if (content::WebContents* contents =
            browser->GetTabStripModel()->GetActiveWebContents()) {
      SetTabAudioMuted(contents, !contents->IsAudioMuted(),
                       TabMutedReason::kAudioIndicator, std::string());
    }
    return true;
  }
  if (claude::HandleClaudeCommand(browser, id) ||
      HandlePeekCommand(browser, id) || HandleReaderCommand(browser, id) ||
      HandleDevModeCommand(browser, id) ||
      easels::HandleRegionPipCommand(browser, id) ||
      HandleLittleWindowCommand(browser, id) ||
      HandleAppMenuSyncCommand(browser, id) ||
      HandleSendFeedbackCommand(browser, id)) {
    return true;
  }
  // Cmd+W with several entries selected in the sidebar closes them all, as
  // Delete does (issue #53); with one or none, the active tab, as upstream.
  // After Peek's: Cmd+W closes an open Peek first.
  if (id == IDC_CLOSE_TAB && CloseSidebarSelection(browser)) {
    return true;
  }
  if (id != IDC_NEW_TAB && id != IDC_FOCUS_LOCATION) {
    return false;
  }
  // "New Tab opens a tab": the start page, not the bar alone.
  if (id == IDC_NEW_TAB && OpenStartPage(browser)) {
    return true;
  }
  CommandBar* bar = CommandBar::From(browser);
  if (!bar) {
    return false;
  }
  // With the toolbar shown ("Show the toolbar"), Ctrl+L opens the bar over
  // its address field, as a click on the field does; New Tab, centered.
  bar->Show(id == IDC_NEW_TAB ? Mode::kNewEntry : Mode::kCurrentEntry,
            id == IDC_FOCUS_LOCATION &&
                HasToolbarInCard(
                    BrowserView::GetBrowserViewForBrowser(browser)));
  return true;
}

}  // namespace compass
