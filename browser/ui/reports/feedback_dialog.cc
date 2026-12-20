// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/reports/feedback_dialog.h"

#include <optional>
#include <string>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/dialogs/browser_dialogs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "compass/browser/ui/app_menu_feedback.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "compass/browser/ui/webui/feedback/feedback_ui.h"
#include "compass/strings/grit/compass_strings.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "skia/ext/image_operations.h"
#include "ui/base/base_window.h"
#include "ui/base/mojom/ui_base_types.mojom-shared.h"
#include "ui/gfx/codec/jpeg_codec.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/controls/webview/web_dialog_view.h"
#include "ui/views/widget/widget.h"
#include "ui/web_dialogs/web_dialog_delegate.h"

namespace compass {
namespace {

constexpr gfx::Size kDialogSize(560, 640);
// The screenshot's longest side, so it stays well under the server's 4 MB.
constexpr int kMaxScreenshotSide = 1600;
constexpr int kJpegQuality = 80;

bool g_open = false;

std::vector<uint8_t>& Screenshot() {
  static base::NoDestructor<std::vector<uint8_t>> screenshot;
  return *screenshot;
}

base::WeakPtr<content::WebContents>& DialogContents() {
  static base::NoDestructor<base::WeakPtr<content::WebContents>> contents;
  return *contents;
}

class FeedbackDialog : public ui::WebDialogDelegate {
 public:
  explicit FeedbackDialog(FeedbackDialogMode mode) {
    set_dialog_content_url(mode == FeedbackDialogMode::kCrashes
                               ? FeedbackCrashesUrl()
                               : FeedbackUrl());
    set_dialog_modal_type(ui::mojom::ModalType::kWindow);
    set_dialog_size(kDialogSize);
    set_show_dialog_title(false);
    set_can_resize(false);
    set_can_close(true);
    RegisterOnDialogClosedCallback(base::BindOnce([](const std::string&) {
      g_open = false;
      Screenshot().clear();
    }));
  }
};

std::vector<uint8_t> EncodeScreenshot(const SkBitmap& bitmap) {
  SkBitmap scaled = bitmap;
  const int side = std::max(bitmap.width(), bitmap.height());
  if (side > kMaxScreenshotSide) {
    const double f = static_cast<double>(kMaxScreenshotSide) / side;
    scaled = skia::ImageOperations::Resize(
        bitmap, skia::ImageOperations::RESIZE_GOOD,
        std::max(1, static_cast<int>(bitmap.width() * f)),
        std::max(1, static_cast<int>(bitmap.height() * f)));
  }
  return gfx::JPEGCodec::Encode(scaled, kJpegQuality)
      .value_or(std::vector<uint8_t>());
}

void Open(base::WeakPtr<BrowserWindowInterface> browser,
          FeedbackDialogMode mode) {
  if (!browser) {
    g_open = false;
    return;
  }
  views::Widget* parent = views::Widget::GetWidgetForNativeWindow(
      browser->GetWindow()->GetNativeWindow());
  if (!parent) {
    g_open = false;
    return;
  }
  gfx::NativeWindow dialog = chrome::ShowWebDialog(
      parent->GetNativeView(), browser->GetProfile(), new FeedbackDialog(mode));
  views::Widget* widget = views::Widget::GetWidgetForNativeWindow(dialog);
  if (widget && widget->widget_delegate()) {
    auto* view = static_cast<views::WebDialogView*>(
        widget->widget_delegate()->AsDialogDelegate());
    if (content::WebContents* contents = view->web_contents()) {
      DialogContents() = contents->GetWeakPtr();
    }
  }
}

}  // namespace

void ShowFeedbackDialog(BrowserWindowInterface* browser,
                        FeedbackDialogMode mode) {
  if (g_open || !browser) {
    return;
  }
  g_open = true;
  Screenshot().clear();
  content::WebContents* tab =
      mode == FeedbackDialogMode::kFeedback
          ? browser->GetTabStripModel()->GetActiveWebContents()
          : nullptr;
  content::RenderWidgetHostView* view =
      tab ? tab->GetRenderWidgetHostView() : nullptr;
  if (!view || !view->IsSurfaceAvailableForCopy()) {
    Open(browser->GetWeakPtr(), mode);
    return;
  }
  view->CopyFromSurface(
      gfx::Rect(), gfx::Size(), base::Seconds(3),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(
              [](base::WeakPtr<BrowserWindowInterface> browser,
                 FeedbackDialogMode mode,
                 const content::CopyFromSurfaceResult& result) {
                if (result.has_value() && !result->bitmap.drawsNothing()) {
                  Screenshot() = EncodeScreenshot(result->bitmap);
                }
                Open(browser, mode);
              },
              browser->GetWeakPtr(), mode)));
}

void ShowFeedbackDialogInNewestWindow() {
  // The newest normal window: its active tab is the one the form offers.
  BrowserWindowInterface* target = nullptr;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&target](BrowserWindowInterface* browser) {
        if (browser->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
          target = browser;
          return false;
        }
        return true;
      });
  if (target) {
    ShowFeedbackDialog(target, FeedbackDialogMode::kFeedback);
  }
}

bool HandleSendFeedbackCommand(BrowserWindowInterface* browser, int id) {
  if (id != kSendFeedbackCommand) {
    return false;
  }
  if (browser && browser->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
    ShowFeedbackDialog(browser, FeedbackDialogMode::kFeedback);
  } else {
    ShowFeedbackDialogInNewestWindow();
  }
  return true;
}

int GetSendFeedbackMenuStringId() {
  return IDS_COMPASS_MENU_SEND_FEEDBACK;
}

const std::vector<uint8_t>& FeedbackScreenshot() {
  return Screenshot();
}

content::WebContents* GetFeedbackDialogContentsForTesting() {
  return DialogContents().get();
}

}  // namespace compass
