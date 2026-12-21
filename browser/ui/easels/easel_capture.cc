// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/browser_process.h"
#include "compass/browser/ui/easels/easel_capture.h"

#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_writer.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/extensions/api/tab_capture/tab_capture_registry.h"
#include "chrome/browser/picture_in_picture/picture_in_picture_window_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "compass/browser/easels/easel_store.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "compass/browser/ui/easels/easel_capture_core.h"
#include "compass/browser/ui/easels/easel_context_menu.h"
#include "compass/browser/ui/easels/easel_geometry.h"
#include "compass/browser/ui/easels/easel_titles.h"
#include "compass/browser/ui/easels/page_screenshot.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/desktop_media_id.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/menus/simple_menu_model.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
#include "compass/browser/ui/views/picture_in_picture/pip_tint.h"
#endif

namespace compass::easels {

namespace {

// How often the page is asked whether the user is done.
constexpr base::TimeDelta kPollInterval = base::Milliseconds(120);
// An overlay left up this long is taken down.
constexpr base::TimeDelta kGiveUpAfter = base::Minutes(10);
// Picture in Picture: a region picture-in-picture still closing holds the
// tab's capture for a moment; the next one tries again this often.
constexpr base::TimeDelta kPipRetryInterval = base::Milliseconds(150);
constexpr int kPipAttempts = 8;
// A region picture-in-picture that hasn't opened by then isn't coming.
constexpr base::TimeDelta kPipOpenTimeout = base::Seconds(10);

std::string Quote(std::string_view text) {
  std::string json;
  base::JSONWriter::Write(base::Value(text), &json);
  return json;
}

void ShowToast(content::WebContents* contents, std::string_view text) {
  RunPageScript(contents, base::StrCat({"__compassEasel.toast(", Quote(text),
                                        ")"}),
                base::DoNothing());
}

BrowserWindowInterface* BrowserOf(content::WebContents* contents) {
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  return tab ? tab->GetBrowserWindowInterface() : nullptr;
}

// The capture is on the board (or isn't): say so on the page, and give a
// new board its tab.
void OnAdded(base::WeakPtr<content::WebContents> contents,
             bool new_easel,
             base::expected<sync_pb::CompassEaselObject, std::string> saved) {
  if (!contents) {
    return;
  }
  if (!saved.has_value()) {
    ShowToast(contents.get(), saved.error());
    return;
  }
  Profile* profile =
      Profile::FromBrowserContext(contents->GetBrowserContext());
  EaselStore* store = EaselStore::Get(profile);
  const sync_pb::CompassEasel* easel =
      store ? store->FindEasel(saved->easel_uuid()) : nullptr;
  if (!easel) {
    return;
  }
  if (new_easel) {
    PinEaselTab(BrowserOf(contents.get()), *easel);
  }
  ShowToast(contents.get(),
            l10n_util::GetStringFUTF8(IDS_COMPASS_EASEL_ADDED_TO,
                                      base::UTF8ToUTF16(EaselTitleOf(*easel))));
}

// A tab whose picture-in-picture window shows (or is about to show) a
// region of it, for PipStyle (IsRegionPip()): from the region's start
// until its window closes, or kPipOpenTimeout if it never opens.
class RegionPipMark : public content::WebContentsUserData<RegionPipMark>,
                      public PictureInPictureWindowManager::Observer {
 public:
  static void Mark(content::WebContents* contents) {
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
    static const bool installed = [] {
      SetRegionPipProvider(base::BindRepeating(
          [](content::WebContents* contents) {
            return FromWebContents(contents) != nullptr;
          }));
      return true;
    }();
    (void)installed;
#endif
    // A new one: an earlier region's window is closing.
    contents->RemoveUserData(UserDataKey());
    CreateForWebContents(contents);
  }

  RegionPipMark(const RegionPipMark&) = delete;
  RegionPipMark& operator=(const RegionPipMark&) = delete;
  ~RegionPipMark() override {
    PictureInPictureWindowManager::GetInstance()->RemoveObserver(this);
  }

  // PictureInPictureWindowManager::Observer:
  void OnEnterPictureInPicture() override {
    if (PictureInPictureWindowManager::GetInstance()->GetWebContents() ==
        &GetWebContents()) {
      open_ = true;
      timeout_.Stop();
    }
  }
  void OnExitPictureInPicture() override {
    if (open_) {
      End();
    }
  }

 private:
  friend class content::WebContentsUserData<RegionPipMark>;

  explicit RegionPipMark(content::WebContents* contents)
      : content::WebContentsUserData<RegionPipMark>(*contents) {
    PictureInPictureWindowManager::GetInstance()->AddObserver(this);
    timeout_.Start(FROM_HERE, kPipOpenTimeout,
                   base::BindOnce(&RegionPipMark::End, base::Unretained(this)));
  }

  // Deletes this.
  void End() { GetWebContents().RemoveUserData(UserDataKey()); }

  bool open_ = false;
  base::OneShotTimer timeout_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(RegionPipMark);

// Picture in Picture (docs/design/screenshots.md): registers a capture of
// |contents|' tab for its main frame alone, as tabCapture's
// getMediaStreamId() does for an extension, and has the page script show
// |region| of it in picture-in-picture. The script stopped any earlier one
// first; its capture may still be closing, so a refused registration is
// tried again a few times.
void ShowRegionInPip(base::WeakPtr<content::WebContents> weak,
                     gfx::RectF region,
                     int attempts_left) {
  content::WebContents* contents = weak.get();
  if (!contents) {
    return;
  }
  content::RenderFrameHost* frame = contents->GetPrimaryMainFrame();
  extensions::TabCaptureRegistry* registry =
      extensions::TabCaptureRegistry::Get(contents->GetBrowserContext());
  if (!registry || !frame || !frame->IsRenderFrameLive()) {
    ShowToast(contents,
              l10n_util::GetStringUTF8(IDS_COMPASS_SCREENSHOT_PIP_FAILED));
    return;
  }
  const int process_id = frame->GetProcess()->GetDeprecatedID();
  const content::DesktopMediaID source(
      content::DesktopMediaID::TYPE_WEB_CONTENTS,
      content::DesktopMediaID::kNullId,
      content::WebContentsMediaCaptureId(process_id, frame->GetRoutingID()));
  // Anonymous: no extension's, and not listed to extensions.
  const std::string stream_id = registry->AddRequest(
      contents, /*extension_id=*/std::string(), /*is_anonymous=*/true,
      frame->GetLastCommittedOrigin().GetURL(), source, process_id,
      frame->GetRoutingID());
  if (stream_id.empty()) {
    if (attempts_left > 1) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(&ShowRegionInPip, weak, region, attempts_left - 1),
          kPipRetryInterval);
      return;
    }
    // Something else (an extension) is capturing the tab.
    ShowToast(contents,
              l10n_util::GetStringUTF8(IDS_COMPASS_SCREENSHOT_PIP_BUSY));
    return;
  }
  RegionPipMark::Mark(contents);
  std::string region_json;
  base::JSONWriter::Write(base::DictValue()
                              .Set("x", region.x())
                              .Set("y", region.y())
                              .Set("width", region.width())
                              .Set("height", region.height()),
                          &region_json);
  RunPageScript(
      contents,
      base::StrCat({"__compassEasel.pip(", Quote(stream_id), ", ", region_json,
                    ", ",
                    Quote(l10n_util::GetStringUTF8(
                        IDS_COMPASS_SCREENSHOT_PIP_FAILED)),
                    ")"}),
      base::DoNothing(), /*define=*/false);
}

}  // namespace

// The overlay on one page, from start until the user picks or cancels.
class CaptureSession : public content::WebContentsObserver,
                       public content::WebContentsUserData<CaptureSession> {
 public:
  CaptureSession(const CaptureSession&) = delete;
  CaptureSession& operator=(const CaptureSession&) = delete;
  ~CaptureSession() override = default;

  enum class Mode {
    // Capture to Easel: a region to a board.
    kEasel,
    // Capture Screenshot: copy or save a region or the whole page, or show
    // a region in picture-in-picture.
    kScreenshot,
    // Picture-in-picture of a region alone (kRegionPipCommand).
    kPip,
  };

  void Begin(Mode mode) {
    poll_timer_.Stop();
    give_up_.Stop();
    mode_ = mode;
    const bool screenshot = mode != Mode::kEasel;
    screenshot_ = screenshot;
    base::ListValue boards;
    if (!screenshot) {
      Profile* profile =
          Profile::FromBrowserContext(GetWebContents().GetBrowserContext());
      for (const sync_pb::CompassEasel* easel : EaselsForPicker(profile)) {
        boards.Append(base::DictValue()
                          .Set("id", easel->uuid())
                          .Set("title", EaselTitleOf(*easel)));
      }
    }
    std::string json;
    base::JSONWriter::Write(boards, &json);
    std::string options;
    if (screenshot) {
      base::DictValue dict =
          base::DictValue().Set("screenshot", true).Set(
              "pip", l10n_util::GetStringUTF8(
                         IDS_COMPASS_SCREENSHOT_PICTURE_IN_PICTURE));
      if (mode == Mode::kPip) {
        dict.Set("pipOnly", true);
        dict.Set("hint",
                 l10n_util::GetStringUTF8(IDS_COMPASS_SCREENSHOT_PIP_HINT));
      }
      base::JSONWriter::Write(dict, &options);
    }
    // Keys go to the page with the overlay.
    GetWebContents().Focus();
    RunPageScript(
        &GetWebContents(),
        base::StrCat({"__compassEasel.start(", json,
                      screenshot ? ", " + options + ")" : ")"}),
        base::BindOnce(&CaptureSession::OnStarted, weak_factory_.GetWeakPtr()));
  }

  // content::WebContentsObserver:
  void PrimaryPageChanged(content::Page& page) override {
    // The overlay went with the old page.
    End();
  }

 private:
  friend class content::WebContentsUserData<CaptureSession>;

  explicit CaptureSession(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<CaptureSession>(*contents) {}

  void OnStarted(base::Value started) {
    if (!started.is_bool() || !started.GetBool()) {
      ShowToast(&GetWebContents(),
                l10n_util::GetStringUTF8(
                    mode_ == Mode::kPip ? IDS_COMPASS_SCREENSHOT_PIP_UNAVAILABLE
                                        : IDS_COMPASS_EASEL_PAGE_NOT_CAPTURABLE));
      End();
      return;
    }
    poll_timer_.Start(FROM_HERE, kPollInterval,
                      base::BindRepeating(&CaptureSession::Poll,
                                          base::Unretained(this)));
    give_up_.Start(FROM_HERE, kGiveUpAfter,
                   base::BindOnce(&CaptureSession::GiveUp,
                                  base::Unretained(this)));
  }

  void Poll() {
    if (polling_) {
      return;
    }
    polling_ = true;
    RunPageScript(
        &GetWebContents(), "__compassEasel.poll()",
        base::BindOnce(&CaptureSession::OnPolled, weak_factory_.GetWeakPtr()),
        /*define=*/false);
  }

  void OnPolled(base::Value value) {
    polling_ = false;
    const base::DictValue* dict = value.GetIfDict();
    if (!dict) {
      // Still picking.
      return;
    }
    const std::string* state = dict->FindString("state");
    if (!state || *state != "picked") {
      // Cancelled, or the overlay is gone.
      End();
      return;
    }
    if (screenshot_) {
      OnScreenshotPicked(*dict, value);
      return;
    }
    const std::optional<PageView> view = PageViewFromValue(value);
    const std::string* easel = dict->FindString("easel");
    if (!view || !easel) {
      End();
      return;
    }
    CaptureRequest request;
    request.easel_uuid = *easel;
    request.region = ToRectF(dict->FindDouble("x").value_or(0),
                             dict->FindDouble("y").value_or(0),
                             dict->FindDouble("width").value_or(0),
                             dict->FindDouble("height").value_or(0));
    request.view = *view;
    const bool new_easel = request.easel_uuid.empty();
    content::WebContents* contents = &GetWebContents();
    // Done with the overlay; the copy needs only the page.
    End();
    AddCaptureToEasel(contents, std::move(request),
                      base::BindOnce(&OnAdded, contents->GetWeakPtr(),
                                     new_easel));
  }

  // Capture Screenshot: copy or save the region, or the whole page; or
  // show the region in picture-in-picture.
  void OnScreenshotPicked(const base::DictValue& dict,
                          const base::Value& value) {
    const std::string* action_name = dict.FindString("action");
    const std::optional<PageView> view = PageViewFromValue(value);
    if (!action_name || !view) {
      End();
      return;
    }
    if (*action_name == "pip") {
      const gfx::RectF region = ToRectF(dict.FindDouble("x").value_or(0),
                                        dict.FindDouble("y").value_or(0),
                                        dict.FindDouble("width").value_or(0),
                                        dict.FindDouble("height").value_or(0));
      base::WeakPtr<content::WebContents> weak =
          GetWebContents().GetWeakPtr();
      End();
      // The page stops an earlier one first, which frees the tab's capture.
      RunPageScript(weak.get(), "__compassEasel.stopPip()",
                    base::BindOnce(
                        [](base::WeakPtr<content::WebContents> weak,
                           gfx::RectF region, base::Value) {
                          ShowRegionInPip(weak, region, kPipAttempts);
                        },
                        weak, region),
                    /*define=*/false);
      return;
    }
    if (g_browser_process && g_browser_process->local_state()) {
      reports::CountFeature(*g_browser_process->local_state(),
                            reports::kUseScreenshots);
    }
    const ScreenshotAction action = *action_name == "save"
                                        ? ScreenshotAction::kSave
                                        : ScreenshotAction::kCopy;
    content::WebContents* contents = &GetWebContents();
    base::WeakPtr<content::WebContents> weak = contents->GetWeakPtr();
    ScreenshotCallback done = base::BindOnce(
        [](base::WeakPtr<content::WebContents> contents,
           base::expected<std::string, std::string> result) {
          if (contents) {
            ShowToast(contents.get(),
                      result.has_value() ? *result : result.error());
          }
        },
        weak);
    const bool full = dict.FindBool("full").value_or(false);
    const gfx::RectF region = ToRectF(dict.FindDouble("x").value_or(0),
                                      dict.FindDouble("y").value_or(0),
                                      dict.FindDouble("width").value_or(0),
                                      dict.FindDouble("height").value_or(0));
    // Done with the overlay; the copy needs only the page.
    End();
    if (full) {
      CaptureFullPage(contents, action, std::move(done));
      return;
    }
    CopyPageRegion(
        contents, region, *view,
        base::BindOnce(
            [](base::WeakPtr<content::WebContents> contents,
               ScreenshotAction action, ScreenshotCallback done,
               base::expected<SkBitmap, std::string> bitmap) {
              if (!contents) {
                return;
              }
              if (!bitmap.has_value()) {
                std::move(done).Run(base::unexpected(bitmap.error()));
                return;
              }
              FinishScreenshot(contents.get(), action,
                               std::move(bitmap.value()), std::move(done));
            },
            weak, action, std::move(done)));
  }

  void GiveUp() {
    RunPageScript(&GetWebContents(), "__compassEasel.cancel()",
                  base::DoNothing(), /*define=*/false);
    End();
  }

  // Deletes this.
  void End() { GetWebContents().RemoveUserData(UserDataKey()); }

  base::RepeatingTimer poll_timer_;
  base::OneShotTimer give_up_;
  bool polling_ = false;
  bool screenshot_ = false;
  Mode mode_ = Mode::kEasel;
  base::WeakPtrFactory<CaptureSession> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(CaptureSession);

bool CanCaptureToEasel(content::WebContents* contents) {
  if (!contents) {
    return false;
  }
  const GURL& url = contents->GetLastCommittedURL();
  if (!url.SchemeIsHTTPOrHTTPS() && !url.SchemeIsFile()) {
    return false;
  }
  return EaselStore::Get(
             Profile::FromBrowserContext(contents->GetBrowserContext())) !=
         nullptr;
}

void StartCaptureToEasel(content::WebContents* contents) {
  if (!CanCaptureToEasel(contents)) {
    return;
  }
  CaptureSession::CreateForWebContents(contents);
  CaptureSession::FromWebContents(contents)->Begin(
      CaptureSession::Mode::kEasel);
}

bool CanCaptureScreenshot(content::WebContents* contents) {
  if (!contents) {
    return false;
  }
  const GURL& url = contents->GetLastCommittedURL();
  return url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile();
}

void StartCaptureScreenshot(content::WebContents* contents) {
  if (!CanCaptureScreenshot(contents)) {
    return;
  }
  CaptureSession::CreateForWebContents(contents);
  CaptureSession::FromWebContents(contents)->Begin(
      CaptureSession::Mode::kScreenshot);
}

void StartRegionPip(content::WebContents* contents) {
  if (!CanCaptureScreenshot(contents)) {
    return;
  }
  CaptureSession::CreateForWebContents(contents);
  CaptureSession::FromWebContents(contents)->Begin(CaptureSession::Mode::kPip);
}

bool HandleRegionPipCommand(BrowserWindowInterface* browser, int id) {
  if (id != kRegionPipCommand) {
    return false;
  }
  if (tabs::TabInterface* tab = browser->GetActiveTabInterface()) {
    StartRegionPip(tab->GetContents());
  }
  return true;
}

SidebarNode* PinEaselTab(BrowserWindowInterface* browser,
                         const sync_pb::CompassEasel& easel) {
  WindowFeatures* features = browser ? WindowFeatures::From(browser) : nullptr;
  if (!features || features->is_parking_window() ||
      features->swapped_away()) {
    return nullptr;
  }
  SpaceModel& space = features->space_model();
  SidebarNode* parent =
      space.has_pinned() ? space.pinned_root() : space.today_root();
  if (!space.CanContain(parent, SidebarNode::Type::kTab)) {
    return nullptr;
  }
  // At the end of Pinned, as Pin tab puts entries; at the top of Today.
  const size_t index = space.has_pinned() ? parent->children().size() : 0;
  return space.AddTab(parent, index, GURL(EaselUrl(easel.uuid())),
                      EaselTabTitle(easel));
}

void NewEaselInWindow(BrowserWindowInterface* browser) {
  EaselStore* store = EaselStore::Get(browser->GetProfile());
  if (!store) {
    return;
  }
  // Right after startup the store may still be reading its file.
  store->WhenLoaded(base::BindOnce(
      [](base::WeakPtr<BrowserWindowInterface> browser,
         base::WeakPtr<EaselStore> store) {
        if (!browser || !store) {
          return;
        }
        base::expected<sync_pb::CompassEasel, std::string> easel =
            store->CreateEasel(NewEaselTitle());
        if (!easel.has_value()) {
          return;
        }
        SidebarNode* node = PinEaselTab(browser.get(), *easel);
        WindowFeatures* features = WindowFeatures::From(browser.get());
        if (!node || !features || !features->has_tab_strip_bridge()) {
          return;
        }
        if (tabs::TabInterface* tab =
                features->tab_strip_bridge().OpenNode(node)) {
          TabStripModel* strip = browser->GetTabStripModel();
          strip->ActivateTabAt(strip->GetIndexOfTab(tab));
        }
      },
      browser->GetWeakPtr(), store->GetWeakPtr()));
}

void AppendPageContextMenuItems(content::WebContents* contents,
                                ui::SimpleMenuModel* model) {
  const bool easel = CanCaptureToEasel(contents);
  const bool screenshot = CanCaptureScreenshot(contents);
  if (!easel && !screenshot) {
    return;
  }
  model->AddSeparator(ui::NORMAL_SEPARATOR);
  if (screenshot) {
    model->AddItem(
        kCaptureScreenshotContextCommand,
        l10n_util::GetStringUTF16(IDS_COMPASS_CONTEXT_MENU_CAPTURE_SCREENSHOT));
  }
  if (easel) {
    model->AddItem(
        kCaptureToEaselContextCommand,
        l10n_util::GetStringUTF16(IDS_COMPASS_CONTEXT_MENU_CAPTURE_TO_EASEL));
  }
}

bool IsCompassContextMenuCommand(int id) {
  return id == kCaptureToEaselContextCommand ||
         id == kCaptureScreenshotContextCommand;
}

bool ExecuteCompassContextMenuCommand(content::WebContents* contents,
                                      int id) {
  if (id == kCaptureToEaselContextCommand) {
    StartCaptureToEasel(contents);
    return true;
  }
  if (id == kCaptureScreenshotContextCommand) {
    StartCaptureScreenshot(contents);
    return true;
  }
  return false;
}

}  // namespace compass::easels
