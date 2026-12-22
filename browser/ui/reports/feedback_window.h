// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_REPORTS_FEEDBACK_WINDOW_H_
#define COMPASS_BROWSER_UI_REPORTS_FEEDBACK_WINDOW_H_

#include <memory>
#include <optional>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "content/public/browser/web_contents_delegate.h"
#include "third_party/skia/include/core/SkRegion.h"
#include "ui/views/controls/webview/unhandled_keyboard_event_handler.h"
#include "ui/views/widget/widget_observer.h"
#include "url/gurl.h"

class Profile;

namespace views {
class NativeWidget;
class WebView;
class Widget;
class WidgetDelegate;
}  // namespace views

namespace compass {

// compass://compass-feedback in a window of its own (docs/design/
// analytics.md), built as the settings window is: on macOS the page runs
// under a transparent title bar, the traffic lights on its top row, and its
// margins (app-region: drag) move the window; Windows and Linux keep the
// window's frame. Deletes itself when it closes.
class FeedbackWindow : public content::WebContentsDelegate,
                       public views::WidgetObserver,
                       public ProfileObserver {
 public:
  // Opens |url| in |profile|; |title| names it in the window list.
  static FeedbackWindow* Open(Profile* profile,
                              const GURL& url,
                              const std::u16string& title);

  FeedbackWindow(const FeedbackWindow&) = delete;
  FeedbackWindow& operator=(const FeedbackWindow&) = delete;
  // Public for DeleteSoon(); the window deletes itself when it closes.
  ~FeedbackWindow() override;

  content::WebContents* web_contents() { return contents_.get(); }
  views::Widget* widget() { return widget_.get(); }
  void Activate();
  // Runs once the window closed, however it closed.
  void SetOnClosed(base::OnceClosure on_closed) {
    on_closed_ = std::move(on_closed);
  }
  base::WeakPtr<FeedbackWindow> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // Whether the page lets this point (the web view's coordinates, or the
  // widget's) drag the window.
  bool IsDraggableAt(const gfx::Point& point) const;
  bool IsDraggableAtWidgetPoint(const gfx::Point& point) const;

  // content::WebContentsDelegate:
  content::WebContents* OpenURLFromTab(
      content::WebContents* source,
      const content::OpenURLParams& params,
      base::OnceCallback<void(content::NavigationHandle&)>
          navigation_handle_callback) override;
  bool HandleKeyboardEvent(content::WebContents* source,
                           const input::NativeWebKeyboardEvent& event) override;
  void CloseContents(content::WebContents* source) override;
  void RunFileChooser(content::RenderFrameHost* render_frame_host,
                      scoped_refptr<content::FileSelectListener> listener,
                      const blink::mojom::FileChooserParams& params) override;
  void DraggableRegionsChanged(
      const std::vector<blink::mojom::DraggableRegionPtr>& regions,
      content::WebContents* contents) override;

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override;

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

 private:
  FeedbackWindow(Profile* profile, const std::u16string& title);

  void Show(const GURL& url);
  void Close();

  raw_ptr<Profile> profile_;
  std::u16string title_;
  std::unique_ptr<content::WebContents> contents_;
  std::unique_ptr<views::WidgetDelegate> widget_delegate_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::WebView> web_view_ = nullptr;
  std::optional<SkRegion> draggable_region_;
  base::OnceClosure on_closed_;
  views::UnhandledKeyboardEventHandler unhandled_keyboard_event_handler_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  base::WeakPtrFactory<FeedbackWindow> weak_factory_{this};
};

#if BUILDFLAG(IS_MAC)
// feedback_window_mac.mm: the title bar as the settings window's.
views::NativeWidget* CreateFeedbackNativeWidget(views::Widget* widget);
#endif

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_REPORTS_FEEDBACK_WINDOW_H_
