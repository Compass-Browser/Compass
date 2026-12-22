// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/reports/feedback_window.h"

#include <utility>

#include "base/task/sequenced_task_runner.h"
#include "build/build_config.h"
#include "chrome/browser/file_select_helper.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "content/public/browser/file_select_listener.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/mojom/page/draggable_region.mojom.h"
#include "ui/base/base_window.h"
#include "ui/base/hit_test.h"
#include "ui/base/page_transition_types.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/draggable_region.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/window/client_view.h"

namespace compass {
namespace {

constexpr int kWidth = 560;
constexpr int kHeight = 640;

// The page's margins drag the window.
class FeedbackClientView : public views::ClientView {
 public:
  FeedbackClientView(views::Widget* widget,
                     views::View* contents,
                     base::WeakPtr<FeedbackWindow> window)
      : views::ClientView(widget, contents), window_(std::move(window)) {}

  int NonClientHitTest(const gfx::Point& point) override {
    if (window_ && window_->IsDraggableAt(point)) {
      return HTCAPTION;
    }
    return views::ClientView::NonClientHitTest(point);
  }

 private:
  base::WeakPtr<FeedbackWindow> window_;
};

class FeedbackWidgetDelegate : public views::WidgetDelegate {
 public:
  FeedbackWidgetDelegate(base::WeakPtr<FeedbackWindow> window,
                         const std::u16string& title)
      : window_(std::move(window)) {
    SetTitle(title);
    SetCanResize(false);
    SetCanMinimize(true);
    SetShowCloseButton(true);
    // The page has its own heading; on macOS the title only names the
    // window (the window list, Mission Control).
#if BUILDFLAG(IS_MAC)
    SetShowTitle(false);
#endif
  }

  // On Windows and Linux, events in the page's margins stay with the widget,
  // so they drag.
  bool ShouldDescendIntoChildForEventHandling(
      gfx::NativeView child,
      const gfx::Point& location) override {
    return !window_ || !window_->IsDraggableAtWidgetPoint(location);
  }

  views::ClientView* CreateClientView(views::Widget* widget) override {
    return new FeedbackClientView(widget, TransferOwnershipOfContentsView(),
                                  window_);
  }

 private:
  base::WeakPtr<FeedbackWindow> window_;
};

}  // namespace

// static
FeedbackWindow* FeedbackWindow::Open(Profile* profile,
                                     const GURL& url,
                                     const std::u16string& title) {
  // Deletes itself when it closes.
  auto* window = new FeedbackWindow(profile, title);
  window->Show(url);
  return window;
}

FeedbackWindow::FeedbackWindow(Profile* profile, const std::u16string& title)
    : profile_(profile), title_(title) {
  profile_observation_.Observe(profile);
}

FeedbackWindow::~FeedbackWindow() {
  if (contents_) {
    contents_->SetDelegate(nullptr);
  }
}

void FeedbackWindow::Show(const GURL& url) {
  contents_ = content::WebContents::Create(
      content::WebContents::CreateParams(profile_));
  contents_->SetDelegate(this);
  // The page's margins (app-region: drag) move the window.
  contents_->SetSupportsDraggableRegions(true);

  auto web_view = std::make_unique<views::WebView>(profile_);
  web_view_ = web_view.get();
  auto contents_view = std::make_unique<views::View>();
  contents_view->SetLayoutManager(std::make_unique<views::FillLayout>());
  contents_view->AddChildView(std::move(web_view));

  widget_delegate_ =
      std::make_unique<FeedbackWidgetDelegate>(GetWeakPtr(), title_);
  widget_delegate_->SetContentsView(std::move(contents_view));
  widget_delegate_->SetInitiallyFocusedView(web_view_);

  // Centered on the last active window's display, toward its top.
  display::Screen* screen = display::Screen::Get();
  BrowserWindowInterface* browser =
      GetLastActiveBrowserWindowInterfaceWithAnyProfile();
  display::Display display = browser
                                 ? screen->GetDisplayNearestWindow(
                                       browser->GetWindow()->GetNativeWindow())
                                 : screen->GetPrimaryDisplay();
  const gfx::Rect area = display.work_area();
  const int height = std::min(kHeight, area.height());
  const gfx::Rect bounds(area.x() + (area.width() - kWidth) / 2,
                         area.y() + std::max(0, (area.height() - height) / 4),
                         kWidth, height);

  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW);
  params.delegate = widget_delegate_.get();
  params.name = "CompassFeedbackWindow";
  params.bounds = bounds;
  widget_ = std::make_unique<views::Widget>();
#if BUILDFLAG(IS_MAC)
  params.native_widget = CreateFeedbackNativeWidget(widget_.get());
#endif
  widget_->Init(std::move(params));
  widget_observation_.Observe(widget_.get());

  web_view_->SetWebContents(contents_.get());
  contents_->GetController().LoadURL(url, content::Referrer(),
                                     ui::PAGE_TRANSITION_AUTO_TOPLEVEL,
                                     std::string());
  widget_->Show();
  web_view_->RequestFocus();
}

void FeedbackWindow::Activate() {
  if (widget_ && !widget_->IsClosed()) {
    widget_->Activate();
  }
}

void FeedbackWindow::Close() {
  if (widget_ && !widget_->IsClosed()) {
    widget_->Close();
  }
}

bool FeedbackWindow::IsDraggableAtWidgetPoint(const gfx::Point& point) const {
  if (!web_view_) {
    return false;
  }
  gfx::Point in_web_view = point;
  views::View::ConvertPointFromWidget(web_view_, &in_web_view);
  return IsDraggableAt(in_web_view);
}

bool FeedbackWindow::IsDraggableAt(const gfx::Point& point) const {
  return draggable_region_ && web_view_ &&
         draggable_region_->contains(point.x(), point.y());
}

content::WebContents* FeedbackWindow::OpenURLFromTab(
    content::WebContents* source,
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>
        navigation_handle_callback) {
  // Links out of the form open in a browser window.
  NavigateParams navigate(profile_.get(), params.url,
                          ui::PAGE_TRANSITION_LINK);
  navigate.disposition = WindowOpenDisposition::kNewForegroundTab;
  navigate.window_action = NavigateParams::WindowAction::kShowWindow;
  Navigate(&navigate);
  return nullptr;
}

bool FeedbackWindow::HandleKeyboardEvent(
    content::WebContents* source,
    const input::NativeWebKeyboardEvent& event) {
  return widget_ && unhandled_keyboard_event_handler_.HandleKeyboardEvent(
                        event, widget_->GetFocusManager());
}

void FeedbackWindow::CloseContents(content::WebContents* source) {
  Close();
}

void FeedbackWindow::RunFileChooser(
    content::RenderFrameHost* render_frame_host,
    scoped_refptr<content::FileSelectListener> listener,
    const blink::mojom::FileChooserParams& params) {
  // "Add images…".
  FileSelectHelper::RunFileChooser(render_frame_host, std::move(listener),
                                   params);
}

void FeedbackWindow::DraggableRegionsChanged(
    const std::vector<blink::mojom::DraggableRegionPtr>& regions,
    content::WebContents* contents) {
  draggable_region_ = gfx::DraggableRegionsToSkRegion(regions);
}

void FeedbackWindow::OnWidgetDestroying(views::Widget* widget) {
  widget_observation_.Reset();
  if (on_closed_) {
    std::move(on_closed_).Run();
  }
  if (web_view_) {
    web_view_->SetWebContents(nullptr);
    web_view_ = nullptr;
  }
  // The widget is still being torn down: go once it's done.
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE, this);
}

void FeedbackWindow::OnProfileWillBeDestroyed(Profile* profile) {
  profile_observation_.Reset();
  if (web_view_) {
    web_view_->SetWebContents(nullptr);
    web_view_ = nullptr;
  }
  contents_.reset();
  Close();
}

}  // namespace compass
