// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// ReportsBridge.java's natives (docs/design/analytics.md, "Android"): the
// desktop's ReportsService, crash prompt and feedback form
// (browser/ui/reports/, browser/ui/webui/feedback/), which aren't built on
// Android, over the shared //compass/components/compass_reports. The UI is
// the shell's (FeedbackSheet, the onboarding's step, Settings).

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/android/callback_android.h"
#include "base/android/jni_android.h"
#include "base/android/scoped_java_ref.h"
#include "base/barrier_callback.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/strings/string_util.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/translate/chrome_translate_client.h"
#include "components/prefs/pref_service.h"
#include "components/translate/content/browser/content_translate_driver.h"
#include "components/translate/core/browser/language_state.h"
#include "components/version_info/version_info.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "compass/browser/adblock/adblock_prefs.h"
#include "compass/browser/android/spaces_android.h"
#include "compass/browser/boosts/boost_store.h"
#include "compass/browser/claude/ai_provider.h"
#include "compass/browser/claude/claude_credentials.h"
#include "compass/browser/claude/claude_prefs.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sync/compass_sync_service.h"
#include "compass/browser/sync/compass_sync_service_factory.h"
#include "compass/browser/updates/update_hooks.h"
#include "compass/components/compass_reports/analytics.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "compass/components/compass_reports/local_crashes.h"
#include "compass/components/compass_reports/report_format.h"
#include "compass/components/compass_reports/report_uploader.h"
#include "content/public/browser/gpu_data_manager.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "extensions/browser/extension_registry.h"
#include "gpu/config/gpu_info.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "skia/ext/image_operations.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/codec/jpeg_codec.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"

// Must come after the includes it uses.
#include "compass/android/jni_headers/ReportsBridge_jni.h"

using base::android::JavaRef;
using base::android::ScopedJavaGlobalRef;

namespace compass {

namespace {

// The feedback form's limits, as the desktop's (feedback_ui.cc) and the
// schema's.
constexpr size_t kMaxText = 5000;
constexpr size_t kMaxContact = 200;
constexpr size_t kMaxNote = 2000;
// The most the crash prompt lists; older ones are only counted.
constexpr size_t kMaxPromptCrashes = 5;
// The screenshot's longest side, so it stays well under the server's 4 MB.
constexpr int kMaxScreenshotSide = 1600;
constexpr int kJpegQuality = 80;

// At most |max| characters (code points), whole ones.
std::string Truncate(const std::string& s, size_t max) {
  std::string out;
  base::TruncateUTF8ToByteSize(s, max * 4, &out);
  size_t chars = 0;
  for (size_t i = 0; i < out.size(); ++i) {
    if ((out[i] & 0xC0) != 0x80 && ++chars > max) {
      out.resize(i);
      break;
    }
  }
  return out;
}

PrefService& LocalState() {
  return *g_browser_process->local_state();
}

// The window in front (ReportsBridge.windowShown()): its profile's path and
// the space it shows. Kept apart from ReportsAndroid, which is only made at
// the first window's start.
struct FrontWindow {
  base::FilePath profile_path;
  base::Uuid space_id;
};

FrontWindow& Front() {
  static base::NoDestructor<FrontWindow> front;
  return *front;
}

// The front window's profile if it's still loaded, else the first loaded
// regular profile.
Profile* FrontProfile(ProfileManager& manager) {
  if (!Front().profile_path.empty()) {
    Profile* profile = manager.GetProfileByPath(Front().profile_path);
    if (profile && !profile->IsOffTheRecord()) {
      return profile;
    }
  }
  for (Profile* profile : manager.GetLoadedProfiles()) {
    if (!profile->IsOffTheRecord()) {
      return profile;
    }
  }
  return nullptr;
}

int CountLiveFolders(const SidebarNode& node) {
  int live = node.is_live_folder() ? 1 : 0;
  for (const auto& child : node.children()) {
    live += CountLiveFolders(*child);
  }
  return live;
}

// ping.states Android has, as the desktop's ReportsService::AddMoreStates():
// the front window's profile for the AI prefs and its space for theme and
// auto-archive (both per space); rules and live folders over every loaded
// profile. Android has no MCP clients, god mode, toolbar switch, sidebar
// side or translucency (a window's own on the desktop): those stay unset.
void AddMoreStates(ProfileManager& manager, reports::FeatureStates& states) {
  int rules = 0;
  int live = 0;
  for (Profile* profile : manager.GetLoadedProfiles()) {
    if (profile->IsOffTheRecord()) {
      continue;
    }
    SpacesAndroid* model = SpacesAndroid::GetIfExists(profile);
    if (!model || !model->loaded()) {
      continue;
    }
    rules += static_cast<int>(model->space_list().link_rules().size());
    for (const auto& space : model->space_list().spaces()) {
      live += CountLiveFolders(*space->pinned_root());
      live += CountLiveFolders(*space->today_root());
    }
  }
  states.link_routing_rules = rules;
  states.live_folders = live;

  Profile* front = FrontProfile(manager);
  if (!front) {
    return;
  }
  // Android has no Claude Code backend: an API provider, or none.
  const PrefService& prefs = *front->GetPrefs();
  if (!claude::ClaudeCredentials::IsSetUp(prefs)) {
    states.ai_provider = "none";
  } else {
    switch (claude::prefs::CurrentProvider(prefs)) {
      case claude::AIProvider::kAnthropic:
        states.ai_provider = "anthropic";
        break;
      case claude::AIProvider::kOpenAI:
        states.ai_provider = "openai";
        break;
      case claude::AIProvider::kGemini:
        states.ai_provider = "gemini";
        break;
      case claude::AIProvider::kCompatible:
        states.ai_provider = "compatible";
        break;
    }
  }
  states.ai_memory = prefs.GetBoolean(claude::prefs::kMemoryEnabled);
  SpacesAndroid* model = SpacesAndroid::GetIfExists(front);
  if (!model || !model->loaded() || model->space_list().spaces().empty()) {
    return;
  }
  // The front window's space, or the one a window last switched to.
  const SpaceModel& space = model->SpaceOrActive(Front().space_id);
  switch (space.appearance()) {
    case SpaceAppearance::kAuto:
      states.theme = "system";
      break;
    case SpaceAppearance::kLight:
      states.theme = "light";
      break;
    case SpaceAppearance::kDark:
      states.theme = "dark";
      break;
  }
  states.auto_archive_hours = static_cast<int>(space.archive_after().InHours());
}

reports::ClientInfo MakeAndroidClientInfo(std::string_view compass_version,
                                          std::string_view app_version,
                                          std::string_view chromium_version,
                                          std::string_view locale) {
  // Android has no runtime update channel: a release says the channel it
  // was built for (compass_android_channel, `compass play prepare
  // --channel`), stable when that wasn't set. A build without a Compass
  // version (a development build) says Chromium's version and "dev".
  // A string, not a constant: compared at run time, so neither branch is
  // unreachable code in either kind of build.
  static const base::NoDestructor<std::string> built(COMPASS_ANDROID_CHANNEL);
  const std::string_view channel =
      built->empty() ? std::string_view("stable") : std::string_view(*built);
  if (!compass_version.empty()) {
    return reports::MakeClientInfo(compass_version, channel, locale);
  }
  if (!app_version.empty()) {
    return reports::MakeClientInfo(app_version, channel, locale);
  }
  return reports::MakeClientInfo(chromium_version, "dev", locale);
}

// The browser process's side of reports on Android: the client fields, the
// daily ping's schedule and the uploader. Made at the first window
// (ReportsBridge.start()); UI thread only.
class ReportsAndroid {
 public:
  static ReportsAndroid& Get() {
    static base::NoDestructor<ReportsAndroid> reports(AppVersion());
    return *reports;
  }

  // The app's Compass version from its versionCode (WhatsNewModel), for
  // builds whose GN args carry none; set before the first Get().
  static std::string& AppVersion() {
    static base::NoDestructor<std::string> version;
    return *version;
  }

  explicit ReportsAndroid(const std::string& app_version)
      : client_(MakeAndroidClientInfo(
            updates::CompassVersion(), app_version,
            version_info::GetVersionNumber(),
            g_browser_process->GetApplicationLocale())),
        uploader_(std::make_unique<reports::ReportUploader>(
            g_browser_process->shared_url_loader_factory(),
            reports::ReportsServer())),
        analytics_(std::make_unique<reports::AnalyticsService>(
            LocalState(), g_browser_process->shared_url_loader_factory(),
            client_,
            base::BindRepeating(&ReportsAndroid::CurrentStates,
                                base::Unretained(this)))) {}

  void Start(bool default_browser) {
    default_browser_ = default_browser;
    if (started_) {
      return;
    }
    started_ = true;
    analytics_->Start();
  }

  const reports::ClientInfo& client() const { return client_; }
  reports::ReportUploader& uploader() { return *uploader_; }
  base::DictValue NextPing() { return analytics_->NextPing(); }

  std::vector<reports::LocalCrash>& crashes() { return crashes_; }
  std::vector<uint8_t>& screenshot() { return screenshot_; }

 private:
  reports::FeatureStates CurrentStates() {
    reports::FeatureStates states;
    if (ProfileManager* manager = g_browser_process->profile_manager()) {
      states.profiles = static_cast<int>(
          manager->GetProfileAttributesStorage().GetNumberOfProfiles());
      int spaces = 0;
      int boosts = 0;
      bool sync = false;
      for (Profile* profile : manager->GetLoadedProfiles()) {
        if (profile->IsOffTheRecord()) {
          continue;
        }
        if (SpacesAndroid* model = SpacesAndroid::GetIfExists(profile)) {
          spaces += static_cast<int>(model->space_list().spaces().size());
        }
        if (boosts::BoostStore* store = boosts::BoostStore::Get(profile)) {
          boosts += static_cast<int>(std::ranges::count_if(
              store->boosts(),
              [](const boosts::Boost& b) { return b.enabled; }));
        }
        if (sync::CompassSyncService* service =
                sync::CompassSyncServiceFactory::GetForProfileIfExists(
                    profile)) {
          sync |= service->GetStatus().state != sync::SyncState::kOff;
        }
      }
      states.spaces = spaces;
      states.boosts = boosts;
      states.sync_enabled = sync;
      AddMoreStates(*manager, states);
    }
    states.adblock_enabled = LocalState().GetBoolean(adblock::prefs::kEnabled);
    states.default_browser = default_browser_;
    return states;
  }

  const reports::ClientInfo client_;
  std::unique_ptr<reports::ReportUploader> uploader_;
  std::unique_ptr<reports::AnalyticsService> analytics_;
  bool started_ = false;
  // From Java (RoleManager) at the first window; unknown until then.
  std::optional<bool> default_browser_;
  // The crashes the prompt shows, newest first.
  std::vector<reports::LocalCrash> crashes_;
  // The feedback form's picture of the page, taken as it opened.
  std::vector<uint8_t> screenshot_;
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

// Counts a page becoming translated, for the ping: Android's translations
// go through upstream's message UI, not the desktop's pill
// (TranslationTabState), so this follows the tab's translate driver.
class TranslationCounter
    : public content::WebContentsUserData<TranslationCounter>,
      public content::WebContentsObserver,
      public ::translate::ContentTranslateDriver::TranslationObserver {
 public:
  ~TranslationCounter() override = default;

  // content::WebContentsObserver:
  void WebContentsDestroyed() override {
    if (observing_driver_) {
      if (ChromeTranslateClient* client =
              ChromeTranslateClient::FromWebContents(web_contents())) {
        client->translate_driver()->RemoveTranslationObserver(this);
      }
      observing_driver_ = false;
    }
  }

  // ContentTranslateDriver::TranslationObserver:
  void OnIsPageTranslatedChanged(content::WebContents* source) override {
    ChromeTranslateClient* client =
        ChromeTranslateClient::FromWebContents(&GetWebContents());
    if (client && client->GetLanguageState().IsPageTranslated()) {
      reports::CountFeature(LocalState(), reports::kFeatureTranslations);
    }
  }

 private:
  friend class content::WebContentsUserData<TranslationCounter>;

  explicit TranslationCounter(content::WebContents* web_contents)
      : content::WebContentsUserData<TranslationCounter>(*web_contents),
        content::WebContentsObserver(web_contents) {
    if (ChromeTranslateClient* client =
            ChromeTranslateClient::FromWebContents(web_contents)) {
      client->translate_driver()->AddTranslationObserver(this);
      observing_driver_ = true;
    }
  }

  bool observing_driver_ = false;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(TranslationCounter);

std::string CrashesJson(const std::vector<reports::LocalCrash>& crashes) {
  base::ListValue list;
  for (const reports::LocalCrash& c : crashes) {
    list.Append(base::DictValue()
                    .Set("id", c.id)
                    .Set("timeMs", c.time.InMillisecondsFSinceUnixEpoch())
                    .Set("process", c.process)
                    .Set("size", static_cast<double>(c.size)));
  }
  return reports::ToPrettyJson(base::DictValue().Set("crashes", std::move(list)));
}

std::optional<base::DictValue> BuildAndroidFeedback(
    const reports::ClientInfo& client,
    const std::string& kind,
    const std::string& text,
    const std::string& contact,
    std::optional<base::DictValue> system) {
  std::string trimmed(base::TrimWhitespaceASCII(text, base::TRIM_ALL));
  if (trimmed.empty() || (kind != "bug" && kind != "idea")) {
    return std::nullopt;
  }
  std::string email(base::TrimWhitespaceASCII(contact, base::TRIM_ALL));
  return reports::BuildFeedback(client, kind, Truncate(trimmed, kMaxText),
                                Truncate(email, kMaxContact),
                                std::move(system));
}

std::optional<std::vector<uint8_t>> ReadDump(const base::FilePath& path) {
  return base::ReadFileToBytes(path);
}

std::optional<base::DictValue> FeedbackReport(Profile* profile,
                                              const std::string& kind,
                                              const std::string& text,
                                              const std::string& contact,
                                              bool system,
                                              int displays) {
  std::optional<base::DictValue> info;
  if (system) {
    const gpu::GPUInfo gpu =
        content::GpuDataManager::GetInstance()->GetGPUInfo();
    int extensions = 0;
    if (profile) {
      if (extensions::ExtensionRegistry* registry =
              extensions::ExtensionRegistry::Get(profile)) {
        extensions = static_cast<int>(registry->enabled_extensions().size());
      }
    }
    info = reports::BuildSystemInfo(gpu.gl_renderer, displays, extensions);
  }
  return BuildAndroidFeedback(ReportsAndroid::Get().client(), kind, text,
                              contact, std::move(info));
}

}  // namespace

// Analytics -----------------------------------------------------------------

static void JNI_ReportsBridge_Start(JNIEnv* env,
                                    const std::string& app_version,
                                    bool default_browser) {
  if (ReportsAndroid::AppVersion().empty()) {
    ReportsAndroid::AppVersion() = app_version;
  }
  ReportsAndroid::Get().Start(default_browser);
}

static bool JNI_ReportsBridge_IsAnalyticsEnabled(JNIEnv* env) {
  return LocalState().GetBoolean(reports::prefs::kAnalyticsEnabled);
}

static void JNI_ReportsBridge_SetAnalyticsEnabled(JNIEnv* env, bool enabled) {
  LocalState().SetBoolean(reports::prefs::kAnalyticsEnabled, enabled);
}

static bool JNI_ReportsBridge_WasAsked(JNIEnv* env) {
  return LocalState().GetBoolean(reports::prefs::kAnalyticsAsked);
}

static void JNI_ReportsBridge_SetAsked(JNIEnv* env) {
  LocalState().SetBoolean(reports::prefs::kAnalyticsAsked, true);
}

static std::string JNI_ReportsBridge_NextPing(JNIEnv* env) {
  return reports::ToPrettyJson(ReportsAndroid::Get().NextPing());
}

static std::string JNI_ReportsBridge_LastPing(JNIEnv* env) {
  return LocalState().GetString(reports::prefs::kAnalyticsLastPing);
}

static void JNI_ReportsBridge_CountFeature(JNIEnv* env,
                                           const std::string& feature) {
  if (reports::IsDayCount(feature)) {
    reports::CountFeature(LocalState(), feature);
  }
}

static void JNI_ReportsBridge_WatchTranslations(JNIEnv* env,
                                                content::WebContents* contents) {
  if (contents) {
    TranslationCounter::CreateForWebContents(contents);
  }
}

static void JNI_ReportsBridge_WindowShown(JNIEnv* env,
                                         Profile* profile,
                                         const std::string& space_id) {
  if (!profile || profile->IsOffTheRecord()) {
    return;
  }
  Front().profile_path = profile->GetPath();
  Front().space_id = base::Uuid::ParseLowercase(space_id);
}

// Settings usage --------------------------------------------------------------

static void JNI_ReportsBridge_CountSettingsOpen(JNIEnv* env) {
  reports::CountSettingsOpen(LocalState());
}

static void JNI_ReportsBridge_CountSettingsPane(JNIEnv* env,
                                                const std::string& pane) {
  reports::CountSettingsPane(LocalState(), pane);
}

static void JNI_ReportsBridge_CountSettingsChange(JNIEnv* env,
                                                  const std::string& pane) {
  reports::CountSettingsChange(LocalState(), pane);
}

// Feedback ------------------------------------------------------------------

static void JNI_ReportsBridge_CaptureScreenshot(
    JNIEnv* env,
    content::WebContents* contents,
    const JavaRef<jobject>& j_callback) {
  ScopedJavaGlobalRef<jobject> callback(j_callback);
  std::vector<uint8_t>& screenshot = ReportsAndroid::Get().screenshot();
  screenshot.clear();
  content::RenderWidgetHostView* view =
      contents ? contents->GetRenderWidgetHostView() : nullptr;
  if (!view || !view->IsSurfaceAvailableForCopy()) {
    base::android::RunByteArrayCallbackAndroid(callback, {});
    return;
  }
  view->CopyFromSurface(
      gfx::Rect(), gfx::Size(), base::Seconds(3),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(
              [](ScopedJavaGlobalRef<jobject> callback,
                 const content::CopyFromSurfaceResult& result) {
                std::vector<uint8_t>& screenshot =
                    ReportsAndroid::Get().screenshot();
                if (result.has_value() && !result->bitmap.drawsNothing()) {
                  screenshot = EncodeScreenshot(result->bitmap);
                }
                base::android::RunByteArrayCallbackAndroid(callback,
                                                           screenshot);
              },
              callback)));
}

static void JNI_ReportsBridge_ClearScreenshot(JNIEnv* env) {
  ReportsAndroid::Get().screenshot().clear();
}

static std::string JNI_ReportsBridge_PreviewFeedback(
    JNIEnv* env,
    Profile* profile,
    const std::string& kind,
    const std::string& text,
    const std::string& contact,
    bool system,
    int displays) {
  std::optional<base::DictValue> report =
      FeedbackReport(profile, kind, text, contact, system, displays);
  return report ? reports::ToPrettyJson(*report) : std::string();
}

static void JNI_ReportsBridge_SendFeedback(JNIEnv* env,
                                           Profile* profile,
                                           const std::string& kind,
                                           const std::string& text,
                                           const std::string& contact,
                                           bool system,
                                           int displays,
                                           bool screenshot,
                                           const std::vector<uint8_t>& own,
                                           const JavaRef<jobject>& j_callback) {
  ScopedJavaGlobalRef<jobject> callback(j_callback);
  std::optional<base::DictValue> report =
      FeedbackReport(profile, kind, text, contact, system, displays);
  if (!report) {
    base::android::RunBooleanCallbackAndroid(callback, false);
    return;
  }
  ReportsAndroid& reports = ReportsAndroid::Get();
  // The user's images, joined (with the page's, if ticked), or the page's.
  std::vector<uint8_t> picture = own;
  if (picture.empty() && screenshot) {
    picture = reports.screenshot();
  }
  reports.uploader().SendReport(
      "feedback", std::move(*report), "screenshot", "image/jpeg",
      std::move(picture),
      base::BindOnce(
          [](ScopedJavaGlobalRef<jobject> callback, bool ok) {
            base::android::RunBooleanCallbackAndroid(callback, ok);
          },
          callback));
}

// Crashes -------------------------------------------------------------------

// At the first window: crashes since the last look, counted for the ping;
// the callback gets those to ask about ({"crashes": [{id, timeMs, process,
// size}]}, newest first, at most five; empty when none). The first look
// ever only records the time.
static void JNI_ReportsBridge_CheckCrashes(JNIEnv* env,
                                           const JavaRef<jobject>& j_callback) {
  ScopedJavaGlobalRef<jobject> callback(j_callback);
  PrefService& local_state = LocalState();
  const base::Time since =
      local_state.GetTime(reports::prefs::kCrashReportsCheckedTime);
  local_state.SetTime(reports::prefs::kCrashReportsCheckedTime,
                      base::Time::Now());
  if (since.is_null()) {
    base::android::RunStringCallbackAndroid(callback, CrashesJson({}));
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce(&reports::FindCrashes, since, kMaxPromptCrashes),
      base::BindOnce(
          [](ScopedJavaGlobalRef<jobject> callback,
             std::vector<reports::LocalCrash> crashes) {
            for (size_t i = 0; i < crashes.size(); ++i) {
              reports::CountCrash(LocalState());
            }
            std::erase_if(crashes, [](const reports::LocalCrash& c) {
              return c.size <= 0 || c.size > reports::kMaxDumpBytes ||
                     c.process.empty();
            });
            if (crashes.size() > kMaxPromptCrashes) {
              crashes.resize(kMaxPromptCrashes);
            }
            ReportsAndroid::Get().crashes() = crashes;
            base::android::RunStringCallbackAndroid(callback,
                                                    CrashesJson(crashes));
          },
          callback));
}

static std::string JNI_ReportsBridge_PreviewCrash(JNIEnv* env,
                                                  const std::string& id,
                                                  const std::string& note) {
  ReportsAndroid& reports = ReportsAndroid::Get();
  for (const reports::LocalCrash& c : reports.crashes()) {
    if (c.id == id) {
      return reports::ToPrettyJson(reports::BuildCrash(
          reports.client(), c.process, Truncate(note, kMaxNote)));
    }
  }
  return std::string();
}

static void JNI_ReportsBridge_SendCrashes(JNIEnv* env,
                                          const std::vector<std::string>& ids,
                                          const std::string& note,
                                          const JavaRef<jobject>& j_callback) {
  ScopedJavaGlobalRef<jobject> callback(j_callback);
  std::vector<reports::LocalCrash> chosen;
  for (const reports::LocalCrash& c : ReportsAndroid::Get().crashes()) {
    if (std::ranges::contains(ids, c.id)) {
      chosen.push_back(c);
    }
  }
  if (chosen.empty()) {
    base::android::RunBooleanCallbackAndroid(callback, false);
    return;
  }
  auto all_sent = base::BarrierCallback<bool>(
      chosen.size(),
      base::BindOnce(
          [](ScopedJavaGlobalRef<jobject> callback, std::vector<bool> results) {
            base::android::RunBooleanCallbackAndroid(
                callback, std::ranges::all_of(results, std::identity()));
          },
          callback));
  const std::string short_note = Truncate(note, kMaxNote);
  for (const reports::LocalCrash& c : chosen) {
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(&ReadDump, c.dump),
        base::BindOnce(
            [](reports::LocalCrash crash, std::string note,
               base::OnceCallback<void(bool)> sent,
               std::optional<std::vector<uint8_t>> bytes) {
              if (!bytes || bytes->empty() ||
                  static_cast<int64_t>(bytes->size()) >
                      reports::kMaxDumpBytes) {
                std::move(sent).Run(false);
                return;
              }
              ReportsAndroid& reports = ReportsAndroid::Get();
              reports.uploader().SendReport(
                  "crash",
                  reports::BuildCrash(reports.client(), crash.process, note),
                  "dump", "application/x-minidump", std::move(*bytes),
                  std::move(sent));
            },
            c, short_note, all_sent));
  }
}

}  // namespace compass

DEFINE_JNI(ReportsBridge)
