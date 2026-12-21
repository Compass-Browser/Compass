// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/toasts/api/toast_id.h"
#include "chrome/browser/ui/toasts/toast_controller.h"
#include "chrome/common/chrome_render_frame.mojom.h"
#include "compass/browser/ui/text_from_image/text_from_image_menu.h"
#include "compass/browser/ui/text_from_image/text_recognizer.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "skia/ext/image_operations.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_provider.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/menus/simple_menu_model.h"
#include "compass/browser/ui/reports/reports_service.h"
#include "compass/components/compass_reports/analytics_prefs.h"

namespace compass::text_from_image {

namespace {

// A larger image is scaled down to this on its longer side before it's
// read: text that small in it couldn't be read anyway, and recognition
// takes longer the larger the image.
constexpr int kMaxSide = 4096;

SkBitmap ScaleDown(const SkBitmap& bitmap) {
  const int side = std::max(bitmap.width(), bitmap.height());
  if (side <= kMaxSide) {
    return bitmap;
  }
  const double scale = static_cast<double>(kMaxSide) / side;
  return skia::ImageOperations::Resize(
      bitmap, skia::ImageOperations::RESIZE_GOOD,
      std::max(1, static_cast<int>(bitmap.width() * scale)),
      std::max(1, static_cast<int>(bitmap.height() * scale)));
}

// In the tab's window, if the tab is still the one shown.
void ShowToast(content::GlobalRenderFrameHostId frame_id, ToastId id) {
  content::RenderFrameHost* frame = content::RenderFrameHost::FromID(frame_id);
  content::WebContents* contents =
      frame ? content::WebContents::FromRenderFrameHost(frame) : nullptr;
  tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  if (!tab || !tab->IsActivated()) {
    return;
  }
  BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
  ToastController* controller = window ? ToastController::From(window) : nullptr;
  if (controller) {
    controller->MaybeShowToast(ToastParams(id));
  }
}

void OnRecognized(content::GlobalRenderFrameHostId frame_id,
                  std::optional<std::string> text) {
  if (!text) {
    ShowToast(frame_id, ToastId::kCompassTextFromImageFailed);
    return;
  }
  if (text->empty()) {
    ShowToast(frame_id, ToastId::kCompassNoTextInImage);
    return;
  }
  {
    ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
    writer.WriteText(base::UTF8ToUTF16(*text));
  }
  CountFeatureUse(reports::kUseTextFromImage);
  ShowToast(frame_id, ToastId::kCompassTextFromImageCopied);
}

// The renderer's pixels of the image the menu was opened on (as decoded,
// whatever its origin), as upstream's search by image takes them.
void OnBitmap(
    mojo::AssociatedRemote<chrome::mojom::ChromeRenderFrame> /*keep_alive*/,
    content::GlobalRenderFrameHostId frame_id,
    const SkBitmap& bitmap) {
  if (bitmap.drawsNothing()) {
    ShowToast(frame_id, ToastId::kCompassNoTextInImage);
    return;
  }
  RecognizeText(ScaleDown(bitmap), base::BindOnce(&OnRecognized, frame_id));
}

void CopyTextFromImage(content::RenderFrameHost* frame) {
  mojo::AssociatedRemote<chrome::mojom::ChromeRenderFrame> renderer;
  frame->GetRemoteAssociatedInterfaces()->GetInterface(&renderer);
  // The remote rides in the callback, so it lives until the answer.
  chrome::mojom::ChromeRenderFrame* proxy = renderer.get();
  proxy->RequestBitmapForContextNode(base::BindOnce(
      &OnBitmap, std::move(renderer), frame->GetGlobalId()));
}

}  // namespace

void AppendImageContextMenuItems(bool has_image_contents,
                                 ui::SimpleMenuModel* model) {
  if (!has_image_contents || !CanRecognizeText()) {
    return;
  }
  model->AddItem(
      kCopyTextFromImageContextCommand,
      l10n_util::GetStringUTF16(IDS_COMPASS_CONTEXT_MENU_COPY_TEXT_FROM_IMAGE));
}

bool IsImageContextMenuCommand(int id) {
  return id == kCopyTextFromImageContextCommand;
}

bool ExecuteImageContextMenuCommand(content::RenderFrameHost* frame, int id) {
  if (id != kCopyTextFromImageContextCommand) {
    return false;
  }
  if (frame) {
    CopyTextFromImage(frame);
  }
  return true;
}

}  // namespace compass::text_from_image
