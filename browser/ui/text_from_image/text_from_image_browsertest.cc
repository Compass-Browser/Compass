// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <string>

#include <algorithm>
#include "base/files/file_path.h"
#include "base/path_service.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/test/test_future.h"
#include "build/build_config.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/toasts/api/toast_id.h"
#include "chrome/browser/ui/toasts/toast_controller.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/ui/text_from_image/text_from_image_menu.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/hit_test_region_observer.h"
#include "third_party/blink/public/common/input/web_mouse_event.h"
#include "third_party/blink/public/mojom/context_menu/context_menu.mojom.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "url/gurl.h"

namespace compass::text_from_image {
namespace {

// text_from_image/test/images.html: an image of two lines of text at the
// top left, and an empty one under it.
class TextFromImageBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    base::FilePath root;
    ASSERT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
    embedded_test_server()->ServeFilesFromDirectory(
        root.AppendASCII("compass").AppendASCII("browser").AppendASCII("ui")
            .AppendASCII("text_from_image").AppendASCII("test"));
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  content::WebContents* contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  void Load() {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), embedded_test_server()->GetURL("/images.html")));
    ASSERT_TRUE(content::EvalJs(contents(), R"(
        Promise.all([...document.images].map(i => i.decode())).then(() => true)
    )").ExtractBool());
  }

  // The image's context menu at |y|. A real right-click first, so the
  // renderer knows the image (ContextMenuImageNode()); then the menu with the
  // params the browser would get, since headless macOS shows no menu
  // (RenderViewContextMenuMacCocoa::Show()).
  std::unique_ptr<TestRenderViewContextMenu> MenuAt(int y) {
    content::WaitForHitTestData(contents()->GetPrimaryMainFrame());
    const gfx::Point point(300, y);
    content::SimulateMouseEvent(contents(),
                                blink::WebInputEvent::Type::kMouseMove,
                                blink::WebMouseEvent::Button::kNoButton, point);
    content::SimulateMouseClickAt(contents(), 0,
                                  blink::WebMouseEvent::Button::kRight, point);
    EXPECT_TRUE(base::test::RunUntil([&] {
      return content::EvalJs(contents(), "window.menus").ExtractInt() > 0;
    }));
    content::ContextMenuParams params;
    params.media_type = blink::mojom::ContextMenuDataMediaType::kImage;
    params.has_image_contents = true;
    params.page_url = contents()->GetLastCommittedURL();
    params.frame_url = params.page_url;
    params.x = point.x();
    params.y = point.y();
    auto menu = std::make_unique<TestRenderViewContextMenu>(
        *contents()->GetPrimaryMainFrame(), params);
    menu->Init();
    return menu;
  }

  void CopyTextAt(int y) {
    std::unique_ptr<TestRenderViewContextMenu> menu = MenuAt(y);
    ASSERT_TRUE(menu->IsItemPresent(kCopyTextFromImageContextCommand));
    menu->ExecuteCommand(kCopyTextFromImageContextCommand, 0);
  }

  ToastController* toasts() {
    return ToastController::From(browser());
  }

  bool ToastShows(ToastId id) {
    return base::test::RunUntil([&] {
      return toasts()->GetCurrentToastId() == id;
    });
  }

  std::u16string ClipboardText() {
    base::test::TestFuture<std::u16string> text;
    ui::Clipboard::GetForCurrentThread()->ReadText(
        ui::ClipboardBuffer::kCopyPaste, /*data_dst=*/std::nullopt,
        text.GetCallback());
    return text.Get();
  }
};

#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)

IN_PROC_BROWSER_TEST_F(TextFromImageBrowserTest, CopiesTheText) {
  ASSERT_NO_FATAL_FAILURE(Load());
  ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
      .WriteText(u"before");
  ASSERT_NO_FATAL_FAILURE(CopyTextAt(100));
  ASSERT_TRUE(ToastShows(ToastId::kCompassTextFromImageCopied));
  EXPECT_EQ(ClipboardText(), u"Compass reads\nthis image");
}

IN_PROC_BROWSER_TEST_F(TextFromImageBrowserTest, SaysWhenThereIsNoText) {
  ASSERT_NO_FATAL_FAILURE(Load());
  ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
      .WriteText(u"before");
  ASSERT_NO_FATAL_FAILURE(CopyTextAt(300));
  ASSERT_TRUE(ToastShows(ToastId::kCompassNoTextInImage));
  EXPECT_EQ(ClipboardText(), u"before");
}

#else

// No system text recognition: no item.
IN_PROC_BROWSER_TEST_F(TextFromImageBrowserTest, NoItem) {
  ASSERT_NO_FATAL_FAILURE(Load());
  EXPECT_FALSE(MenuAt(100)->IsItemPresent(kCopyTextFromImageContextCommand));
}

#endif

}  // namespace
}  // namespace compass::text_from_image
