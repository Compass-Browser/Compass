// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/easels/easel_capture.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "build/build_config.h"
#include "chrome/browser/picture_in_picture/picture_in_picture_window_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/easels/easel_store.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "compass/browser/ui/easels/easel_capture_core.h"
#include "compass/browser/ui/easels/easel_refresh.h"
#include "compass/browser/downloads_folder/folder_files.h"
#include "compass/browser/ui/easels/page_screenshot.h"
#include "compass/browser/window_sync/window_features.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/input/web_mouse_event.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/events/keycodes/dom/dom_code.h"
#include "ui/events/keycodes/dom/dom_key.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/codec/jpeg_codec.h"
#include "ui/gfx/codec/png_codec.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
#include "chrome/browser/ui/views/overlay/back_to_tab_button.h"
#include "chrome/browser/ui/views/overlay/playback_image_button.h"
#include "chrome/browser/ui/views/overlay/simple_overlay_window_image_button.h"
#include "chrome/browser/ui/views/overlay/video_overlay_window_views.h"
#include "compass/browser/ui/views/picture_in_picture/pip_windows.h"
#include "components/global_media_controls/public/views/media_progress_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/view.h"
#endif

namespace compass::easels {
namespace {

using ObjectResult = base::expected<sync_pb::CompassEaselObject, std::string>;

// Close enough to |expected| for a JPEG.
bool IsColor(SkColor actual, SkColor expected) {
  auto close = [](int a, int b) { return std::abs(a - b) < 24; };
  return close(SkColorGetR(actual), SkColorGetR(expected)) &&
         close(SkColorGetG(actual), SkColorGetG(expected)) &&
         close(SkColorGetB(actual), SkColorGetB(expected));
}

class EaselCaptureBrowserTest : public InProcessBrowserTest {
 protected:
#if !BUILDFLAG(IS_MAC)
  // The captures are read off their pixels, which tests with Aura don't draw
  // unless asked.
  EaselCaptureBrowserTest() { EnablePixelOutput(); }
#endif

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    // /color is red the first time and blue after: Refresh sees the change.
    embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
        [](std::atomic<int>* loads,
           const net::test_server::HttpRequest& request)
            -> std::unique_ptr<net::test_server::HttpResponse> {
          if (request.relative_url != "/color") {
            return nullptr;
          }
          const bool first = loads->fetch_add(1) == 0;
          auto response =
              std::make_unique<net::test_server::BasicHttpResponse>();
          response->set_content_type("text/html");
          response->set_content(base::StrCat(
              {"<!doctype html><title>Color</title><body style='margin:0;"
               "height:3000px;background:",
               first ? "rgb(255,0,0)" : "rgb(0,0,255)", "'></body>"}));
          return response;
        },
        &loads_));
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), embedded_test_server()->GetURL("/color")));
    base::RunLoop loop;
    store()->WhenLoaded(loop.QuitClosure());
    loop.Run();
  }

  content::WebContents* tab() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  EaselStore* store() { return EaselStore::Get(browser()->GetProfile()); }

  PageView Probe() {
    base::test::TestFuture<base::Value> future;
    RunPageScript(tab(), "__compassEasel.probe()", future.GetCallback());
    std::optional<PageView> view = PageViewFromValue(future.Take());
    EXPECT_TRUE(view.has_value());
    return view.value_or(PageView());
  }

  SkBitmap ImageOf(const sync_pb::CompassEaselObject& object) {
    const sync_pb::CompassEaselAsset* asset =
        store()->FindAsset(object.capture().image_asset());
    if (!asset) {
      return SkBitmap();
    }
    const auto bytes = base::as_byte_span(asset->data());
    return asset->mime_type() == "image/png" ? gfx::PNGCodec::Decode(bytes)
                                             : gfx::JPEGCodec::Decode(bytes);
  }

  float Scale() {
    return tab()->GetRenderWidgetHostView()->GetDeviceScaleFactor();
  }

  std::atomic<int> loads_{0};
};

IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, AddsARegionToABoard) {
  auto easel = store()->CreateEasel("Colors");
  ASSERT_TRUE(easel.has_value());
  CaptureRequest request;
  request.easel_uuid = easel->uuid();
  request.region = gfx::RectF(10, 20, 120, 60);
  request.view = Probe();
  base::test::TestFuture<ObjectResult> future;
  AddCaptureToEasel(tab(), request, future.GetCallback());
  const ObjectResult saved = future.Take();
  ASSERT_TRUE(saved.has_value()) << saved.error();

  // At its CSS size, at the edge of the empty board.
  EXPECT_EQ(40, saved->x());
  EXPECT_EQ(40, saved->y());
  EXPECT_EQ(120, saved->width());
  EXPECT_EQ(60, saved->height());
  const sync_pb::CompassEaselCapture& capture = saved->capture();
  EXPECT_EQ(embedded_test_server()->GetURL("/color").spec(), capture.url());
  EXPECT_EQ("Color", capture.title());
  EXPECT_EQ(10, capture.region_x());
  EXPECT_EQ(20, capture.region_y());
  EXPECT_GT(capture.viewport_width(), 0);
  EXPECT_GT(capture.capture_time(), 0);
  EXPECT_EQ(easel->uuid(), GetLastUsedEasel(browser()->GetProfile()));

  // The region in device pixels, of the page's color.
  const SkBitmap image = ImageOf(*saved);
  ASSERT_FALSE(image.drawsNothing());
  EXPECT_NEAR(120 * Scale(), image.width(), 1);
  EXPECT_NEAR(60 * Scale(), image.height(), 1);
  EXPECT_TRUE(IsColor(image.getColor(image.width() / 2, image.height() / 2),
                      SK_ColorRED));

  // The next one goes right of it.
  base::test::TestFuture<ObjectResult> second;
  AddCaptureToEasel(tab(), request, second.GetCallback());
  const ObjectResult next = second.Take();
  ASSERT_TRUE(next.has_value()) << next.error();
  EXPECT_EQ(40 + 120 + 40, next->x());
  EXPECT_EQ(40, next->y());
  EXPECT_GT(next->z(), saved->z());
}

IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, NewBoardOnlyOnceTheImageIsIn) {
  const size_t before = store()->Easels().size();
  CaptureRequest request;
  request.region = gfx::RectF(0, 0, 50, 50);
  request.view = Probe();
  base::test::TestFuture<ObjectResult> future;
  AddCaptureToEasel(tab(), request, future.GetCallback());
  const ObjectResult saved = future.Take();
  ASSERT_TRUE(saved.has_value()) << saved.error();
  ASSERT_EQ(before + 1, store()->Easels().size());
  const sync_pb::CompassEasel* easel = store()->FindEasel(saved->easel_uuid());
  ASSERT_TRUE(easel);
  EXPECT_EQ("Untitled Easel", easel->title());

  // Outside the page: no board, no object.
  request.region = gfx::RectF(-500, -500, 10, 10);
  base::test::TestFuture<ObjectResult> outside;
  AddCaptureToEasel(tab(), request, outside.GetCallback());
  EXPECT_FALSE(outside.Take().has_value());
  EXPECT_EQ(before + 1, store()->Easels().size());
}

IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, RefreshTakesItAgain) {
  auto easel = store()->CreateEasel("Colors");
  ASSERT_TRUE(easel.has_value());
  // Scrolled down, so Refresh has to scroll too.
  ASSERT_TRUE(content::ExecJs(tab(), "window.scrollTo(0, 500)"));
  CaptureRequest request;
  request.easel_uuid = easel->uuid();
  request.region = gfx::RectF(20, 20, 80, 40);
  request.view = Probe();
  EXPECT_EQ(500, request.view.scroll_y);
  base::test::TestFuture<ObjectResult> future;
  AddCaptureToEasel(tab(), request, future.GetCallback());
  const ObjectResult saved = future.Take();
  ASSERT_TRUE(saved.has_value()) << saved.error();
  EXPECT_EQ(500, saved->capture().scroll_y());

  // Made here: on its own too.
  base::test::TestFuture<std::string, std::string> refreshed;
  RefreshCapture(browser()->GetProfile(), saved->uuid(), /*automatic=*/true,
                 std::string(), refreshed.GetCallback());
  EXPECT_EQ(std::make_tuple("", ""), refreshed.Take());

  const sync_pb::CompassEaselObject* object = store()->FindObject(saved->uuid());
  ASSERT_TRUE(object);
  EXPECT_NE(saved->capture().image_asset(), object->capture().image_asset());
  EXPECT_GE(object->capture().capture_time(), saved->capture().capture_time());
  // Where it was, the same size, now blue.
  EXPECT_EQ(saved->x(), object->x());
  const SkBitmap image = ImageOf(*object);
  ASSERT_FALSE(image.drawsNothing());
  EXPECT_TRUE(IsColor(image.getColor(image.width() / 2, image.height() / 2),
                      SK_ColorBLUE));
}

IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, RefreshOfNothingSaysSo) {
  base::test::TestFuture<std::string, std::string> refreshed;
  RefreshCapture(browser()->GetProfile(), "no-such-object",
                 /*automatic=*/false, std::string(), refreshed.GetCallback());
  EXPECT_FALSE(refreshed.Get<0>().empty());
}

// A capture from elsewhere (a shared board's other members, sync) never opens
// its page on its own; asked for, the user agrees to that page first.
IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, RefreshOfOthersCapturesAsks) {
  auto easel = store()->CreateEasel("Shared");
  ASSERT_TRUE(easel.has_value());
  const std::string url = embedded_test_server()->GetURL("/color").spec();
  sync_pb::CompassEaselObject theirs;
  theirs.set_uuid("11111111-1111-4111-8111-111111111111");
  theirs.set_easel_uuid(easel->uuid());
  theirs.set_width(80);
  theirs.set_height(40);
  theirs.set_update_time(1);
  theirs.mutable_capture()->set_url(url);
  theirs.mutable_capture()->set_region_width(80);
  theirs.mutable_capture()->set_region_height(40);
  auto apply = [&] {
    theirs.set_update_time(theirs.update_time() + 1);
    EaselStore::Entities changed;
    changed.objects.push_back(theirs);
    store()->ApplyRemote(std::move(changed), {});
  };
  auto refresh = [&](bool automatic, const std::string& confirmed_url) {
    base::test::TestFuture<std::string, std::string> future;
    RefreshCapture(browser()->GetProfile(), theirs.uuid(), automatic,
                   confirmed_url, future.GetCallback());
    return future.Take();
  };
  apply();
  const int loads = loads_;

  // Neither on its own, nor before the user agreed, nor to another page.
  EXPECT_FALSE(std::get<0>(refresh(true, "")).empty());
  EXPECT_FALSE(std::get<0>(refresh(true, url)).empty());
  EXPECT_EQ(std::make_tuple("", url), refresh(false, ""));
  EXPECT_EQ(std::make_tuple("", url), refresh(false, "https://other.example/"));
  EXPECT_EQ(loads, loads_);

  // A file never, even agreed to.
  theirs.mutable_capture()->set_url("file:///etc/hosts");
  apply();
  const auto [error, confirm_url] = refresh(false, "file:///etc/hosts");
  EXPECT_FALSE(error.empty());
  EXPECT_EQ("", confirm_url);

  theirs.mutable_capture()->set_url(url);
  apply();
  EXPECT_EQ(std::make_tuple("", ""), refresh(false, url));
  EXPECT_EQ(loads + 1, loads_);
  // From then on as one made here.
  EXPECT_TRUE(store()->IsCaptureMadeHere(theirs.uuid()));
}

IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, OverlayDragAndPick) {
  auto easel = store()->CreateEasel("Picked");
  ASSERT_TRUE(easel.has_value());
  SetLastUsedEasel(browser()->GetProfile(), easel->uuid());
  ASSERT_TRUE(CanCaptureToEasel(tab()));
  StartCaptureToEasel(tab());
  // The overlay's host is in the page, its insides in a closed shadow root.
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(tab(), "!!document.querySelector('[popover]')")
        .ExtractBool();
  }));

  using blink::WebInputEvent;
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseDown,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(30, 40));
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseMove,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(90, 70));
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseMove,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(130, 90));
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseUp,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(130, 90));
  // The picker focuses its first board, the last used: Enter picks it.
  content::SimulateKeyPress(tab(), ui::DomKey::ENTER, ui::DomCode::ENTER,
                            ui::VKEY_RETURN, false, false, false, false);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return store()->ObjectsOf(easel->uuid()).size() == 1; }));
  const sync_pb::CompassEaselObject& object =
      *store()->ObjectsOf(easel->uuid())[0];
  EXPECT_EQ(100, object.width());
  EXPECT_EQ(50, object.height());
  EXPECT_EQ(30, object.capture().region_x());
  EXPECT_EQ(40, object.capture().region_y());
  // The overlay is gone; the confirmation is up for a moment.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(tab(),
                           "document.querySelectorAll('[popover]').length")
               .ExtractInt() <= 1;
  }));
}

IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, EscapeCancels) {
  const size_t before = store()->Easels().size();
  StartCaptureToEasel(tab());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(tab(), "!!document.querySelector('[popover]')")
        .ExtractBool();
  }));
  content::SimulateKeyPress(tab(), ui::DomKey::ESCAPE, ui::DomCode::ESCAPE,
                            ui::VKEY_ESCAPE, false, false, false, false);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !content::EvalJs(tab(), "!!document.querySelector('[popover]')")
                .ExtractBool();
  }));
  EXPECT_EQ(before, store()->Easels().size());
}

// Capture Screenshot (docs/design/screenshots.md): a region dragged over is
// copied to the clipboard (Copy, the picker's first action).
IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, ScreenshotCopiesARegion) {
  ui::Clipboard::GetForCurrentThread()->Clear(ui::ClipboardBuffer::kCopyPaste);
  ASSERT_TRUE(CanCaptureScreenshot(tab()));
  StartCaptureScreenshot(tab());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(tab(), "!!document.querySelector('[popover]')")
        .ExtractBool();
  }));

  using blink::WebInputEvent;
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseDown,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(30, 40));
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseMove,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(130, 90));
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseUp,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(130, 90));
  content::SimulateKeyPress(tab(), ui::DomKey::ENTER, ui::DomCode::ENTER,
                            ui::VKEY_RETURN, false, false, false, false);

  SkBitmap copied;
  ASSERT_TRUE(base::test::RunUntil([&] {
    base::test::TestFuture<const std::vector<uint8_t>&> png;
    ui::Clipboard::GetForCurrentThread()->ReadPng(
        ui::ClipboardBuffer::kCopyPaste, std::nullopt, png.GetCallback());
    copied = gfx::PNGCodec::Decode(png.Get());
    return !copied.drawsNothing();
  }));
  EXPECT_EQ(copied.width(), std::round(100 * Scale()));
  EXPECT_EQ(copied.height(), std::round(50 * Scale()));
  EXPECT_TRUE(IsColor(copied.getColor(10, 10), SK_ColorRED));
}

// Picture in Picture shows the dragged region in a picture-in-picture
// window, through a capture of the tab the page can't reach, and closing
// the window ends the capture.
IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, ScreenshotRegionInPip) {
  // The page's own media session, as YouTube's: its buttons and a live
  // timeline would show in any of the tab's windows.
  ASSERT_TRUE(content::ExecJs(tab(), R"(
    for (const action of ['play', 'pause', 'nexttrack', 'previoustrack',
                          'seekforward', 'seekbackward']) {
      navigator.mediaSession.setActionHandler(action, () => {});
    }
    navigator.mediaSession.playbackState = 'playing';
  )"));
  StartCaptureScreenshot(tab());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(tab(), "!!document.querySelector('[popover]')")
        .ExtractBool();
  }));

  using blink::WebInputEvent;
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseDown,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(30, 40));
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseMove,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(230, 140));
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseUp,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(230, 140));
  // The keys go to the page only once the drag has: with pixels drawn, the
  // mouse waits for a frame.
  content::RenderWidgetHost* const widget =
      tab()->GetPrimaryMainFrame()->GetRenderWidgetHost();
  content::RunUntilInputProcessed(widget);
  // Copy is focused; Picture in Picture is two below it.
  for (int i = 0; i < 2; ++i) {
    content::SimulateKeyPress(tab(), ui::DomKey::TAB, ui::DomCode::TAB,
                              ui::VKEY_TAB, false, false, false, false);
    content::RunUntilInputProcessed(widget);
  }
  content::SimulateKeyPress(tab(), ui::DomKey::ENTER, ui::DomCode::ENTER,
                            ui::VKEY_RETURN, false, false, false, false);

  PictureInPictureWindowManager* pip =
      PictureInPictureWindowManager::GetInstance();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return pip->GetWebContents() == tab(); }));
  EXPECT_TRUE(tab()->IsBeingCaptured());
  // The page sees the shadow host, not the video.
  EXPECT_EQ(content::EvalJs(tab(), "document.pictureInPictureElement.tagName"),
            "DIV");
  EXPECT_EQ(content::EvalJs(
                tab(), "document.pictureInPictureElement.shadowRoot === null"),
            true);

#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
  // Only the top buttons: nothing to play, pause or seek.
  PipWindows& pip_windows = PipWindows::Get();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !pip_windows.windows_for_testing().empty(); }));
  auto* window = static_cast<VideoOverlayWindowViews*>(
      pip_windows.windows_for_testing()[0].get());
  window->ForceControlsVisibleForTesting(true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !window->IsLayoutPendingForTesting(); }));
  EXPECT_TRUE(window->back_to_tab_button_for_testing()->GetVisible());
  EXPECT_FALSE(window->play_pause_controls_view_for_testing()->GetVisible());
  EXPECT_FALSE(window->progress_view_for_testing()->GetVisible());
  EXPECT_FALSE(window->live_status_for_testing()->GetVisible());
  EXPECT_FALSE(window->next_track_controls_view_for_testing()->GetVisible());
#endif

  ASSERT_TRUE(pip->ExitPictureInPictureViaWindowUi(
      PictureInPictureWindowManager::UiBehavior::kCloseWindowOnly));
  ASSERT_TRUE(base::test::RunUntil([&] { return !tab()->IsBeingCaptured(); }));
}

// The command (Ctrl+Cmd+P, Ctrl+Shift+Y) puts the overlay up for
// picture-in-picture alone: the drag's end opens the window, no picker.
IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, RegionPipCommand) {
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), kRegionPipCommand));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(tab(), "!!document.querySelector('[popover]')")
        .ExtractBool();
  }));

  using blink::WebInputEvent;
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseDown,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(30, 40));
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseMove,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(230, 140));
  content::SimulateMouseEvent(tab(), WebInputEvent::Type::kMouseUp,
                              blink::WebMouseEvent::Button::kLeft,
                              gfx::Point(230, 140));

  PictureInPictureWindowManager* pip =
      PictureInPictureWindowManager::GetInstance();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return pip->GetWebContents() == tab(); }));
  EXPECT_TRUE(tab()->IsBeingCaptured());
  ASSERT_TRUE(pip->ExitPictureInPictureViaWindowUi(
      PictureInPictureWindowManager::UiBehavior::kCloseWindowOnly));
  ASSERT_TRUE(base::test::RunUntil([&] { return !tab()->IsBeingCaptured(); }));
}

// Full Page saves all of the 3000-pixel page to the screenshot folder, not
// only what the window shows.
IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, ScreenshotSavesTheFullPage) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir downloads;
  ASSERT_TRUE(downloads.CreateUniqueTempDir());
  downloads_folder::SetScreenshotFolderForTesting(downloads.GetPath());

  base::test::TestFuture<base::expected<std::string, std::string>> done;
  CaptureFullPage(tab(), ScreenshotAction::kSave, done.GetCallback());
  ASSERT_TRUE(done.Get().has_value()) << done.Get().error();
  EXPECT_TRUE(done.Get()->starts_with(
      "Saved to " + downloads.GetPath().BaseName().AsUTF8Unsafe() +
      " as Screenshot "));
  downloads_folder::SetScreenshotFolderForTesting(base::FilePath());

  base::FileEnumerator files(downloads.GetPath(), false,
                             base::FileEnumerator::FILES,
                             FILE_PATH_LITERAL("*.png"));
  const base::FilePath path = files.Next();
  ASSERT_FALSE(path.empty());
  std::optional<std::vector<uint8_t>> bytes = base::ReadFileToBytes(path);
  ASSERT_TRUE(bytes);
  const SkBitmap saved = gfx::PNGCodec::Decode(*bytes);
  ASSERT_FALSE(saved.drawsNothing());
  EXPECT_GE(saved.height(), 3000);
  EXPECT_TRUE(IsColor(saved.getColor(5, saved.height() - 5), SK_ColorRED));
}

TEST(ScreenshotFileNameTest, LocalDateAndTime) {
  base::Time::Exploded t = {};
  t.year = 2026;
  t.month = 11;
  t.day_of_month = 23;
  t.hour = 14;
  t.minute = 5;
  t.second = 9;
  base::Time time;
  ASSERT_TRUE(base::Time::FromLocalExploded(t, &time));
  EXPECT_EQ(ScreenshotFileName(time).AsUTF8Unsafe(),
            "Screenshot 2026-11-23 at 14.05.09.png");
}

IN_PROC_BROWSER_TEST_F(EaselCaptureBrowserTest, NewEaselPinsATab) {
  const size_t before = store()->Easels().size();
  NewEaselInWindow(browser());
  ASSERT_EQ(before + 1, store()->Easels().size());
  const std::string uuid = store()->Easels().front()->uuid();
  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  ASSERT_FALSE(space.pinned_root()->children().empty());
  const SidebarNode* node = space.pinned_root()->children().back().get();
  EXPECT_EQ(uuid, EaselUuidFromUrl(node->saved_url().spec()));
  EXPECT_EQ(u"Untitled Easel", node->saved_title());
}

}  // namespace
}  // namespace compass::easels
