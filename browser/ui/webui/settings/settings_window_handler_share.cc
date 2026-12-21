// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// You's card, shared as a picture (docs/design/settings-window.md, "You").

#include <optional>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "compass/browser/ui/webui/settings/settings_window_handler.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkCanvas.h"
#include "third_party/skia/include/core/SkImage.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size_conversions.h"

#if BUILDFLAG(IS_MAC)
#include "compass/browser/ui/views/site_actions/share_picker_mac.h"
#endif

namespace compass {

namespace {

gfx::RectF ToRectF(const sidebar::mojom::ViewportRect& rect) {
  return gfx::RectF(rect.x, rect.y, rect.width, rect.height);
}

// |bitmap| with its corners cut to |radius| pixels, transparent outside.
SkBitmap RoundCorners(const SkBitmap& bitmap, float radius) {
  SkBitmap rounded;
  if (!rounded.tryAllocN32Pixels(bitmap.width(), bitmap.height())) {
    return bitmap;
  }
  rounded.eraseColor(SK_ColorTRANSPARENT);
  SkCanvas canvas(rounded);
  canvas.clipRRect(
      SkRRect::MakeRectXY(SkRect::MakeIWH(bitmap.width(), bitmap.height()),
                          radius, radius),
      /*do_anti_alias=*/true);
  canvas.drawImage(bitmap.asImage(), 0, 0);
  return rounded;
}

base::RepeatingCallback<void(const SkBitmap&)>& CardPictureCallback() {
  static base::NoDestructor<base::RepeatingCallback<void(const SkBitmap&)>>
      callback;
  return *callback;
}

void CopyImage(const SkBitmap& bitmap) {
  ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste).WriteImage(bitmap);
}

#if BUILDFLAG(IS_MAC)
// Writes |png| as |name| in a folder of the temporary directory, replacing
// the last card shared; the path, or an empty one.
base::FilePath WriteCardFile(std::vector<uint8_t> png,
                             base::FilePath::StringType name) {
  base::FilePath temp;
  if (!base::GetTempDir(&temp)) {
    return {};
  }
  base::FilePath folder = temp.Append("Compass Card");
  base::FilePath file = folder.Append(name);
  if (!base::CreateDirectory(folder) || !base::WriteFile(file, png)) {
    return {};
  }
  return file;
}
#endif

}  // namespace

// static
void SettingsWindowHandler::SetCardPictureCallbackForTesting(
    base::RepeatingCallback<void(const SkBitmap&)> callback) {
  CardPictureCallback() = std::move(callback);
}

void SettingsWindowHandler::ShareCard(sidebar::mojom::ViewportRectPtr card,
                                      double corner_radius,
                                      sidebar::mojom::ViewportRectPtr anchor,
                                      ShareCardCallback callback) {
  content::RenderWidgetHostView* view =
      web_contents_ ? web_contents_->GetRenderWidgetHostView() : nullptr;
  if (!view || !view->IsSurfaceAvailableForCopy()) {
    std::move(callback).Run(false);
    return;
  }
  // The window's page isn't zoomed: CSS pixels are its view's DIPs.
  gfx::Rect source = gfx::ToEnclosedRect(ToRectF(*card));
  source.Intersect(gfx::Rect(view->GetViewBounds().size()));
  if (source.IsEmpty()) {
    std::move(callback).Run(false);
    return;
  }
  const float scale = view->GetDeviceScaleFactor();
  gfx::Rect anchor_in_screen = gfx::ToEnclosingRect(ToRectF(*anchor));
  anchor_in_screen.Offset(view->GetViewBounds().OffsetFromOrigin());
  view->CopyFromSurface(
      source, gfx::ScaleToCeiledSize(source.size(), scale), base::Seconds(5),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(&SettingsWindowHandler::OnCardCaptured,
                         weak_factory_.GetWeakPtr(), anchor_in_screen,
                         static_cast<float>(corner_radius * scale),
                         std::move(callback))));
}

void SettingsWindowHandler::OnCardCaptured(
    gfx::Rect anchor_in_screen,
    float corner_radius,
    ShareCardCallback callback,
    const content::CopyFromSurfaceResult& result) {
  if (!result.has_value() || result->bitmap.drawsNothing()) {
    std::move(callback).Run(false);
    return;
  }
  SkBitmap card = RoundCorners(result->bitmap, corner_radius);
  if (CardPictureCallback()) {
    CardPictureCallback().Run(card);
    std::move(callback).Run(false);
    return;
  }
#if BUILDFLAG(IS_MAC)
  std::optional<std::vector<uint8_t>> png =
      gfx::PNGCodec::EncodeBGRASkBitmap(card, /*discard_transparency=*/false);
  if (!png) {
    std::move(callback).Run(false);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          &WriteCardFile, std::move(*png),
          l10n_util::GetStringUTF8(IDS_COMPASS_SETTINGS_WINDOW_CARD_FILE_NAME) +
              ".png"),
      base::BindOnce(&SettingsWindowHandler::OnCardFileWritten,
                     weak_factory_.GetWeakPtr(), anchor_in_screen,
                     std::move(card), std::move(callback)));
#else
  // No share picker here: the picture is copied.
  CopyImage(card);
  std::move(callback).Run(true);
#endif
}

#if BUILDFLAG(IS_MAC)
void SettingsWindowHandler::OnCardFileWritten(gfx::Rect anchor_in_screen,
                                              SkBitmap card,
                                              ShareCardCallback callback,
                                              base::FilePath file) {
  if (file.empty() || !web_contents_) {
    // Copied instead.
    CopyImage(card);
    std::move(callback).Run(true);
    return;
  }
  std::vector<SharePickerItem> items;
  items.emplace_back(
      l10n_util::GetStringUTF16(IDS_COMPASS_SETTINGS_WINDOW_COPY_IMAGE),
      "doc.on.doc", base::BindRepeating(&CopyImage, std::move(card)));
  ShowSharePickerForFile(web_contents_->GetNativeView(), anchor_in_screen, file,
                         std::move(items));
  std::move(callback).Run(false);
}
#endif

}  // namespace compass
