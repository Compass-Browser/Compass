// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/reports/feedback_dialog.h"

#include <optional>
#include <string>

#include "base/functional/bind.h"
#include "base/memory/ref_counted.h"
#include "base/no_destructor.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/profiles/profile.h"
#include "components/viz/common/frame_sinks/copy_output_request.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "compass/browser/ui/app_menu_feedback.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "compass/browser/ui/reports/feedback_window.h"
#include "compass/browser/ui/webui/feedback/feedback_ui.h"
#include "compass/strings/grit/compass_strings.h"
#include "content/public/browser/web_contents.h"
#include "skia/ext/image_operations.h"
#include "ui/base/base_window.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/codec/jpeg_codec.h"
#include "ui/views/widget/widget.h"

namespace compass {
namespace {

// The screenshot's longest side, so it stays well under the server's 4 MB.
constexpr int kMaxScreenshotSide = 1600;
constexpr int kJpegQuality = 80;

// The form is opening (the window's picture being taken) or open.
bool g_open = false;

std::vector<uint8_t>& Screenshot() {
  static base::NoDestructor<std::vector<uint8_t>> screenshot;
  return *screenshot;
}

base::WeakPtr<FeedbackWindow>& OpenWindow() {
  static base::NoDestructor<base::WeakPtr<FeedbackWindow>> window;
  return *window;
}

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
  FeedbackWindow* window = FeedbackWindow::Open(
      browser->GetProfile(),
      mode == FeedbackDialogMode::kCrashes ? FeedbackCrashesUrl()
                                           : FeedbackUrl(),
      l10n_util::GetStringUTF16(mode == FeedbackDialogMode::kCrashes
                                    ? IDS_COMPASS_FEEDBACK_CRASH_TITLE
                                    : IDS_COMPASS_FEEDBACK_TITLE));
  OpenWindow() = window->GetWeakPtr();
  window->SetOnClosed(base::BindOnce([] {
    g_open = false;
    Screenshot().clear();
  }));
}

}  // namespace

void ShowFeedbackDialog(BrowserWindowInterface* browser,
                        FeedbackDialogMode mode,
                        gfx::NativeWindow pictured) {
  if (g_open) {
    // One at a time: the open one comes to the front.
    if (FeedbackWindow* window = OpenWindow().get()) {
      window->Activate();
    }
    return;
  }
  if (!browser) {
    return;
  }
  g_open = true;
  Screenshot().clear();
  if (mode != FeedbackDialogMode::kFeedback) {
    Open(browser->GetWeakPtr(), mode);
    return;
  }
  // The whole window, as the user sees it (its sidebar and frame too, or
  // the settings window), from its own compositor: no screen recording
  // permission, and the same on every platform.
  views::Widget* widget = views::Widget::GetWidgetForNativeWindow(
      pictured ? pictured : browser->GetWindow()->GetNativeWindow());
  ui::Layer* layer = widget && widget->IsVisible() ? widget->GetLayer()
                                                   : nullptr;
  if (!layer) {
    Open(browser->GetWeakPtr(), mode);
    return;
  }
  // Opens the dialog once: with the picture, or without it after 3 seconds
  // (a window that doesn't draw).
  auto done = base::MakeRefCounted<base::RefCountedData<bool>>(false);
  auto open = base::BindRepeating(
      [](scoped_refptr<base::RefCountedData<bool>> done,
         base::WeakPtr<BrowserWindowInterface> browser,
         FeedbackDialogMode mode, const SkBitmap& bitmap) {
        if (done->data) {
          return;
        }
        done->data = true;
        if (!bitmap.drawsNothing()) {
          Screenshot() = EncodeScreenshot(bitmap);
        }
        Open(browser, mode);
      },
      done, browser->GetWeakPtr(), mode);
  auto request = std::make_unique<viz::CopyOutputRequest>(
      viz::CopyOutputRequest::ResultFormat::RGBA,
      viz::CopyOutputRequest::ResultDestination::kSystemMemory,
      base::BindOnce(
          [](base::RepeatingCallback<void(const SkBitmap&)> open,
             std::unique_ptr<viz::CopyOutputResult> result) {
            SkBitmap bitmap;
            if (!result->IsEmpty()) {
              auto access = result->ScopedAccessSkBitmap();
              bitmap = access.GetOutScopedBitmap();
            }
            open.Run(bitmap);
          },
          open));
  request->set_result_task_runner(
      base::SequencedTaskRunner::GetCurrentDefault());
  layer->RequestCopyOfOutput(std::move(request));
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, base::BindOnce(open, SkBitmap()), base::Seconds(3));
}

void ShowFeedbackDialogInNewestWindow(gfx::NativeWindow pictured) {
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
    ShowFeedbackDialog(target, FeedbackDialogMode::kFeedback, pictured);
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

int GetNewBlankWindowMenuStringId() {
  return IDS_COMPASS_NEW_BLANK_WINDOW;
}

const std::vector<uint8_t>& FeedbackScreenshot() {
  return Screenshot();
}

content::WebContents* GetFeedbackDialogContentsForTesting() {
  FeedbackWindow* window = OpenWindow().get();
  return window ? window->web_contents() : nullptr;
}

}  // namespace compass
