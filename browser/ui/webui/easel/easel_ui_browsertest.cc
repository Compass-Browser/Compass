// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <cmath>
#include <string>

#include "base/base64.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/easels/easel_store.h"
#include "compass/components/sync/protocol/compass_spaces_specifics.pb.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/input/web_mouse_event.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/test/test_clipboard.h"
#include "ui/gfx/geometry/point.h"
#include "url/gurl.h"

namespace compass::easel {
namespace {

class EaselUIBrowserTest : public InProcessBrowserTest {
 protected:
  easels::EaselStore* store() {
    easels::EaselStore* store =
        easels::EaselStore::Get(browser()->GetProfile());
    if (store && !store->loaded()) {
      base::RunLoop loop;
      store->WhenLoaded(loop.QuitClosure());
      loop.Run();
    }
    return store;
  }

  content::WebContents* contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  // Resolves with |expression|'s value once it's truthy.
  content::EvalJsResult WaitFor(const std::string& expression) {
    return content::EvalJs(contents(), R"(
      new Promise(resolve => {
        const check = () => {
          const value = ()" + expression + R"();
          if (value) {
            resolve(value);
          } else {
            setTimeout(check, 20);
          }
        };
        check();
      }))");
  }
};

// A board with a text object opens in its editor, which shows the text and
// names the tab after the board.
IN_PROC_BROWSER_TEST_F(EaselUIBrowserTest, ShowsABoard) {
  ASSERT_TRUE(store());
  base::expected<sync_pb::CompassEasel, std::string> easel =
      store()->CreateEasel("Trip ideas");
  ASSERT_TRUE(easel.has_value()) << easel.error();
  sync_pb::CompassEaselObject object;
  object.set_easel_uuid(easel->uuid());
  object.set_x(40);
  object.set_y(60);
  object.set_width(240);
  object.set_height(40);
  object.mutable_text()->set_text("Hello easel");
  base::expected<sync_pb::CompassEaselObject, std::string> saved =
      store()->SaveObject(object);
  ASSERT_TRUE(saved.has_value()) << saved.error();

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("chrome://easel/" + easel->uuid())));
  EXPECT_EQ("Hello easel",
            WaitFor("document.querySelector('[data-uuid=\"" + saved->uuid() +
                    "\"]')?.textContent"));
  EXPECT_EQ("Trip ideas", WaitFor("document.title"));
  // The header is over the board, not under it (issue #44): a click on the
  // title reaches it.
  EXPECT_EQ(true, content::EvalJs(contents(), R"(
    (() => {
      const title = document.querySelector('.title');
      const r = title.getBoundingClientRect();
      return document.elementFromPoint(r.left + r.width / 2,
                                       r.top + r.height / 2) === title;
    })())"));

  // An edit from elsewhere (another window, sync) shows at once.
  object = *saved;
  object.mutable_text()->set_text("Changed elsewhere");
  ASSERT_TRUE(store()->SaveObject(object).has_value());
  EXPECT_EQ("Changed elsewhere",
            WaitFor("(() => { const t = document.querySelector("
                    "'[data-uuid=\"" + saved->uuid() + "\"]')?.textContent; "
                    "return t === 'Changed elsewhere' && t; })()"));
}

// Ctrl + a mouse wheel's notch zooms a step, not 2.7 times (issue #20); a
// trackpad's pinch, small deltas, zooms by as much as it moves.
IN_PROC_BROWSER_TEST_F(EaselUIBrowserTest, WheelZoomsInSteps) {
  ASSERT_TRUE(store());
  base::expected<sync_pb::CompassEasel, std::string> easel =
      store()->CreateEasel("Zoom");
  ASSERT_TRUE(easel.has_value()) << easel.error();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("chrome://easel/" + easel->uuid())));
  ASSERT_EQ(true, WaitFor("!!document.querySelector('.world')"));

  // The zoom after a Ctrl + wheel event of $1 pixels, over the last one's.
  constexpr char kWheel[] = R"(
    (() => {
      const world = document.querySelector('.world');
      const zoom = () =>
          Number(/scale\(([^)]+)\)/.exec(world.style.transform)[1]);
      const before = zoom();
      const r = world.parentElement.getBoundingClientRect();
      world.parentElement.dispatchEvent(new WheelEvent('wheel', {
        deltaY: $1, ctrlKey: true, bubbles: true, cancelable: true,
        clientX: r.left + r.width / 2, clientY: r.top + r.height / 2}));
      return zoom() / before;
    })())";
  // Wait for the first fit, which sets the view.
  ASSERT_EQ(true, WaitFor("/scale/.test(document.querySelector('.world')"
                          ".style.transform)"));
  auto wheel = [&](int delta) {
    return content::EvalJs(contents(), content::JsReplace(kWheel, delta))
        .ExtractDouble();
  };
  EXPECT_NEAR(wheel(100), 0.905, 0.01);
  EXPECT_NEAR(wheel(-100), 1.105, 0.01);
  EXPECT_NEAR(wheel(-4), 1.041, 0.005);
}

// An image turns: Rotate Right in its menu a quarter turn, and the rotate
// handle by as far as it's dragged around the image's center (issue #20).
// The turn is saved on the object.
IN_PROC_BROWSER_TEST_F(EaselUIBrowserTest, RotatesImages) {
  ASSERT_TRUE(store());
  base::expected<sync_pb::CompassEasel, std::string> easel =
      store()->CreateEasel("Turns");
  ASSERT_TRUE(easel.has_value()) << easel.error();
  std::string png;
  ASSERT_TRUE(base::Base64Decode(
      "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGA"
      "hKmMIQAAAABJRU5ErkJggg==",
      &png));
  base::expected<std::string, std::string> sha256 =
      store()->AddAsset(png, "image/png");
  ASSERT_TRUE(sha256.has_value()) << sha256.error();
  sync_pb::CompassEaselObject object;
  object.set_easel_uuid(easel->uuid());
  object.set_x(40);
  object.set_y(60);
  object.set_width(200);
  object.set_height(100);
  object.mutable_image()->set_asset(*sha256);
  object.mutable_image()->set_pixel_width(1);
  object.mutable_image()->set_pixel_height(1);
  base::expected<sync_pb::CompassEaselObject, std::string> saved =
      store()->SaveObject(object);
  ASSERT_TRUE(saved.has_value()) << saved.error();
  const std::string uuid = saved->uuid();
  auto rotation = [&] { return store()->FindObject(uuid)->rotation(); };

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("chrome://easel/" + easel->uuid())));
  const std::string element =
      "document.querySelector('[data-uuid=\"" + uuid + "\"]')";
  ASSERT_EQ(true, WaitFor("!!" + element + "?.querySelector('img')"));

  // The menu, opened on the image, and its Rotate Right.
  const std::string rotate_right = R"(
    (() => {
      const image = )" + element + R"(;
      const r = image.getBoundingClientRect();
      image.dispatchEvent(new MouseEvent('contextmenu', {
        bubbles: true, cancelable: true,
        clientX: r.left + r.width / 2, clientY: r.top + r.height / 2}));
      const item = [...document.querySelectorAll('.menu-item')].find(
          b => b.textContent === 'Rotate Right');
      if (!item) {
        return false;
      }
      item.click();
      return true;
    })())";
  ASSERT_EQ(true, content::EvalJs(contents(), rotate_right));
  ASSERT_TRUE(base::test::RunUntil([&] { return rotation() == 90; }));
  EXPECT_EQ(true,
            WaitFor(element + ".style.transform.includes('rotate(90deg)')"));

  // The handle dragged 30° further around the center: 120°, not snapped.
  constexpr char kDrag[] = R"(
    (() => {
      const handle = document.querySelector('.rotate-handle');
      const box = document.querySelector('.selection-box');
      if (!handle || !box) {
        return 'no handle';
      }
      const h = handle.getBoundingClientRect();
      const b = box.getBoundingClientRect();
      const center = {x: b.left + b.width / 2, y: b.top + b.height / 2};
      const from = {x: h.left + h.width / 2, y: h.top + h.height / 2};
      const angle = Math.atan2(from.y - center.y, from.x - center.x) +
          30 * Math.PI / 180;
      const radius = Math.hypot(from.x - center.x, from.y - center.y);
      const to = {x: center.x + radius * Math.cos(angle),
                  y: center.y + radius * Math.sin(angle)};
      const viewport = document.querySelector('.world').parentElement;
      const event = (type, target, p) => target.dispatchEvent(
          new PointerEvent(type, {
            bubbles: true, cancelable: true, pointerId: 1,
            pointerType: 'mouse', isPrimary: true, button: 0,
            buttons: type === 'pointerup' ? 0 : 1,
            clientX: p.x, clientY: p.y}));
      event('pointerdown', handle, from);
      event('pointermove', viewport, to);
      event('pointerup', viewport, to);
      return 'ok';
    })())";
  ASSERT_EQ("ok", content::EvalJs(contents(), kDrag));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return std::abs(rotation() - 120) < 0.5; }))
      << rotation();
}

// A capture (Capture to Easel's picture of a page) turns as an image does,
// and Copy Image puts its picture on the clipboard (issue #31).
IN_PROC_BROWSER_TEST_F(EaselUIBrowserTest, CapturesTurnAndCopy) {
  // Not the user's clipboard.
  ui::TestClipboard::CreateForCurrentThread();
  ASSERT_TRUE(store());
  base::expected<sync_pb::CompassEasel, std::string> easel =
      store()->CreateEasel("Captures");
  ASSERT_TRUE(easel.has_value()) << easel.error();
  std::string png;
  ASSERT_TRUE(base::Base64Decode(
      "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGA"
      "hKmMIQAAAABJRU5ErkJggg==",
      &png));
  base::expected<std::string, std::string> sha256 =
      store()->AddAsset(png, "image/png");
  ASSERT_TRUE(sha256.has_value()) << sha256.error();
  sync_pb::CompassEaselObject object;
  object.set_easel_uuid(easel->uuid());
  object.set_x(40);
  object.set_y(60);
  object.set_width(200);
  object.set_height(100);
  object.mutable_capture()->set_url("https://example.com/");
  object.mutable_capture()->set_title("Example");
  object.mutable_capture()->set_image_asset(*sha256);
  base::expected<sync_pb::CompassEaselObject, std::string> saved =
      store()->SaveObject(object);
  ASSERT_TRUE(saved.has_value()) << saved.error();
  const std::string uuid = saved->uuid();

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("chrome://easel/" + easel->uuid())));
  const std::string element =
      "document.querySelector('[data-uuid=\"" + uuid + "\"]')";
  ASSERT_EQ(true, WaitFor("!!" + element + "?.querySelector('img')"));

  // Opens the menu on the capture and gives the center of its item |label|,
  // or null.
  auto menu_item = [&](const std::string& label) {
    constexpr char kOpen[] = R"(
      (() => {
        const capture = document.querySelector('[data-uuid="' + $1 + '"]');
        const r = capture.getBoundingClientRect();
        capture.dispatchEvent(new MouseEvent('contextmenu', {
          bubbles: true, cancelable: true,
          clientX: r.left + r.width / 2, clientY: r.top + r.height / 2}));
        const item = [...document.querySelectorAll('.menu-item')].find(
            b => b.textContent === $2);
        if (!item) {
          return null;
        }
        const box = item.getBoundingClientRect();
        return [Math.round(box.left + box.width / 2),
                Math.round(box.top + box.height / 2)];
      })())";
    return content::EvalJs(contents(), content::JsReplace(kOpen, uuid, label));
  };
  auto click = [&](const content::EvalJsResult& at) {
    const base::ListValue& point = at.ExtractList();
    content::SimulateMouseClickAt(
        contents(), 0, blink::WebMouseEvent::Button::kLeft,
        gfx::Point(point[0].GetInt(), point[1].GetInt()));
  };

  content::EvalJsResult rotate = menu_item("Rotate Right");
  ASSERT_TRUE(rotate.is_list());
  click(rotate);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return store()->FindObject(uuid)->rotation() == 90; }));

  content::EvalJsResult copy = menu_item("Copy Image");
  ASSERT_TRUE(copy.is_list());
  click(copy);
  ui::Clipboard* clipboard = ui::Clipboard::GetForCurrentThread();
  ASSERT_TRUE(base::test::RunUntil([&] {
    bool png = false;
    clipboard->ReadPng(ui::ClipboardBuffer::kCopyPaste, std::nullopt,
                       base::BindLambdaForTesting(
                           [&](const std::vector<uint8_t>& data) {
                             png = !data.empty();
                           }));
    return png;
  }));
  ui::Clipboard::DestroyClipboardForCurrentThread();
}

// The eraser (issue #44) deletes the drawings it's dragged over, in one
// step that undo brings back; text it crosses and lines it misses stay.
IN_PROC_BROWSER_TEST_F(EaselUIBrowserTest, EraserErasesDrawings) {
  ASSERT_TRUE(store());
  base::expected<sync_pb::CompassEasel, std::string> easel =
      store()->CreateEasel("Sketch");
  ASSERT_TRUE(easel.has_value()) << easel.error();
  // A horizontal stroke at |y|, 200 points long.
  auto stroke = [&](double y) {
    sync_pb::CompassEaselObject object;
    object.set_easel_uuid(easel->uuid());
    object.set_x(40);
    object.set_y(y);
    object.set_width(200);
    object.set_height(20);
    object.mutable_shape()->set_kind(4);
    for (double v : {0.0, 10.0, 100.0, 10.0, 200.0, 10.0}) {
      object.mutable_shape()->add_points(v);
    }
    base::expected<sync_pb::CompassEaselObject, std::string> saved =
        store()->SaveObject(object);
    EXPECT_TRUE(saved.has_value()) << saved.error();
    return saved.has_value() ? saved->uuid() : std::string();
  };
  const std::string erased = stroke(60);
  const std::string missed = stroke(400);
  sync_pb::CompassEaselObject text;
  text.set_easel_uuid(easel->uuid());
  text.set_x(40);
  text.set_y(120);
  text.set_width(240);
  text.set_height(40);
  text.mutable_text()->set_text("Stays");
  base::expected<sync_pb::CompassEaselObject, std::string> saved_text =
      store()->SaveObject(text);
  ASSERT_TRUE(saved_text.has_value()) << saved_text.error();
  const std::string text_uuid = saved_text->uuid();

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("chrome://easel/" + easel->uuid())));
  ASSERT_EQ(true, WaitFor("!!document.querySelector('[data-uuid=\"" + text_uuid +
                          "\"]') && /scale/.test(document.querySelector("
                          "'.world').style.transform)"));

  // The eraser, then a drag down through the first stroke and the text.
  constexpr char kErase[] = R"(
    (() => {
      const eraser = [...document.querySelectorAll('.toolbar button')].find(
          b => b.title === 'Eraser (E)');
      if (!eraser) {
        return 'no eraser';
      }
      eraser.click();
      const line = document.querySelector('[data-uuid="' + $1 + '"]');
      const text = document.querySelector('[data-uuid="' + $2 + '"]');
      const l = line.getBoundingClientRect();
      const t = text.getBoundingClientRect();
      const x = l.left + l.width / 2;
      const viewport = document.querySelector('.world').parentElement;
      const event = (type, y) => viewport.dispatchEvent(
          new PointerEvent(type, {
            bubbles: true, cancelable: true, pointerId: 1,
            pointerType: 'mouse', isPrimary: true, button: 0,
            buttons: type === 'pointerup' ? 0 : 1,
            clientX: x, clientY: y}));
      event('pointerdown', l.top - 30);
      event('pointermove', t.top + t.height / 2);
      event('pointermove', t.bottom + 10);
      event('pointerup', t.bottom + 10);
      return 'ok';
    })())";
  ASSERT_EQ("ok", content::EvalJs(contents(),
                                  content::JsReplace(kErase, erased, text_uuid)));
  ASSERT_TRUE(base::test::RunUntil([&] { return !store()->FindObject(erased); }));
  EXPECT_TRUE(store()->FindObject(missed));
  EXPECT_TRUE(store()->FindObject(text_uuid));

  // Undo brings it back.
  ASSERT_TRUE(content::ExecJs(contents(), R"(
    document.dispatchEvent(new KeyboardEvent('keydown', {
      key: 'z', ctrlKey: true, metaKey: true, bubbles: true,
      cancelable: true}));)"));
  ASSERT_TRUE(base::test::RunUntil([&] { return !!store()->FindObject(erased); }));
}

// chrome://easel/ lists the boards.
IN_PROC_BROWSER_TEST_F(EaselUIBrowserTest, ListsBoards) {
  ASSERT_TRUE(store());
  ASSERT_TRUE(store()->CreateEasel("Moodboard").has_value());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("chrome://easel/")));
  EXPECT_EQ(true, WaitFor("[...document.querySelectorAll('.easel-title')]"
                          ".some(e => e.textContent === 'Moodboard')"));
}

// The boards' images come from the store.
IN_PROC_BROWSER_TEST_F(EaselUIBrowserTest, ServesAssets) {
  ASSERT_TRUE(store());
  // A 1x1 PNG. The page shows images with <img> (fetch() can't load
  // chrome:// URLs), so that's what's checked.
  std::string png;
  ASSERT_TRUE(base::Base64Decode(
      "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGA"
      "hKmMIQAAAABJRU5ErkJggg==",
      &png));
  base::expected<std::string, std::string> sha256 =
      store()->AddAsset(png, "image/png");
  ASSERT_TRUE(sha256.has_value()) << sha256.error();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("chrome://easel/")));
  constexpr char kLoad[] = R"js(
    new Promise(resolve => {
      const image = new Image();
      image.onload = () => resolve(image.naturalWidth);
      image.onerror = () => resolve(-1);
      image.src = '/asset/' + $1 + '.png';
    }))js";
  EXPECT_EQ(1, content::EvalJs(contents(), content::JsReplace(kLoad, *sha256)));
  // One it doesn't have fails.
  EXPECT_EQ(-1, content::EvalJs(contents(),
                                content::JsReplace(kLoad, std::string(64, '0'))));
}

// What a shared board's other members put in as an image is served as one or
// not at all: never as a script or a page of chrome://easel.
IN_PROC_BROWSER_TEST_F(EaselUIBrowserTest, ServesNothingButImages) {
  ASSERT_TRUE(store());
  auto add = [&](const std::string& data) {
    sync_pb::CompassEaselAsset asset;
    asset.set_sha256(easels::Sha256Hex(data));
    asset.set_uuid(easels::AssetUuid(asset.sha256()));
    asset.set_mime_type("image/png");
    asset.set_data(data);
    // Used by no board, but new: kept.
    asset.set_create_time(easels::ToSyncTime(base::Time::Now()));
    easels::EaselStore::Entities changed;
    changed.assets.push_back(asset);
    store()->ApplyRemote(std::move(changed), {});
    EXPECT_TRUE(store()->FindAsset(asset.sha256()));
    return asset.sha256();
  };
  const std::string script = add("window.ran = true;");
  // Starts as a JPEG, and is a script too.
  const std::string both = add("\xff\xd8\xff=1;window.ran = true;");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("chrome://easel/")));
  constexpr char kRun[] = R"js(
    new Promise(resolve => {
      window.testPolicy ??= trustedTypes.createPolicy(
          'static-types', {createScriptURL: u => u});
      const script = document.createElement('script');
      script.onload = () => resolve('loaded');
      script.onerror = () => resolve('failed');
      script.src = window.testPolicy.createScriptURL($1);
      document.body.append(script);
    }))js";
  // The page's own scripts do load this way.
  ASSERT_EQ("loaded", content::EvalJs(contents(),
                                      content::JsReplace(kRun, "/app.js")));
  for (const std::string& sha256 : {script, both}) {
    for (const char* suffix : {"", ".js", ".png", ".png?a.js", ".png.js"}) {
      SCOPED_TRACE(sha256 + suffix);
      EXPECT_EQ("failed",
                content::EvalJs(contents(),
                                content::JsReplace(
                                    kRun, "/asset/" + sha256 + suffix)));
      EXPECT_EQ(false, content::EvalJs(contents(), "window.ran === true"));
    }
  }
}

}  // namespace
}  // namespace compass::easel
