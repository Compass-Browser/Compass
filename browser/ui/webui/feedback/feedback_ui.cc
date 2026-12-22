// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/feedback/feedback_ui.h"

#include <utility>

#include "base/base64.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/ui/reports/crash_prompt.h"
#include "compass/browser/ui/reports/feedback_dialog.h"
#include "compass/browser/ui/reports/reports_service.h"
#include "compass/browser/ui/webui/localized_strings/localized_strings.h"
#include "compass/components/compass_reports/report_format.h"
#include "compass/components/compass_reports/report_uploader.h"
#include "compass/grit/compass_sidebar_resources.h"
#include "compass/grit/compass_sidebar_resources_map.h"
#include "content/public/browser/gpu_data_manager.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "extensions/browser/extension_registry.h"
#include "gpu/config/gpu_info.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/display/screen.h"
#include "ui/webui/webui_util.h"

namespace compass {
namespace {

constexpr size_t kMaxText = 5000;
constexpr size_t kMaxContact = 200;
constexpr size_t kMaxNote = 2000;
// The server's limit (compass-reports' reports.ts).
constexpr size_t kMaxPicture = 4 * 1024 * 1024;

// At most |max| characters (code points), whole ones.
std::string Truncate(const std::string& s, size_t max) {
  std::string out;
  base::TruncateUTF8ToByteSize(s, max * 4, &out);
  // Count code points, not bytes.
  size_t chars = 0;
  for (size_t i = 0; i < out.size(); ++i) {
    if ((out[i] & 0xC0) != 0x80 && ++chars > max) {
      out.resize(i);
      break;
    }
  }
  return out;
}

}  // namespace

GURL FeedbackUrl() {
  return GURL(
      base::StrCat({content::kChromeUIScheme, "://", kFeedbackHost, "/"}));
}

GURL FeedbackCrashesUrl() {
  return GURL(base::StrCat(
      {content::kChromeUIScheme, "://", kFeedbackHost, "/?crashes"}));
}

FeedbackUIConfig::FeedbackUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kFeedbackHost) {}

FeedbackUI::FeedbackUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui) {
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      Profile::FromWebUI(web_ui), kFeedbackHost);
  webui::SetupWebUIDataSource(source, kCompassSidebarResources,
                              IDR_COMPASS_SIDEBAR_FEEDBACK_HTML);
  AddSidebarPakLocalizedStrings(source);
  // The screenshot's preview is a data: URL.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ImgSrc, "img-src 'self' data:;");
}

FeedbackUI::~FeedbackUI() = default;

void FeedbackUI::BindInterface(
    mojo::PendingReceiver<feedback::mojom::PageHandler> receiver) {
  receiver_.reset();
  receiver_.Bind(std::move(receiver));
}

void FeedbackUI::GetState(GetStateCallback callback) {
  auto state = feedback::mojom::State::New();
  state->crashes_mode =
      web_ui()->GetWebContents()->GetLastCommittedURL().query() == "crashes";
  const std::vector<uint8_t>& screenshot = FeedbackScreenshot();
  if (!state->crashes_mode && !screenshot.empty()) {
    state->screenshot =
        "data:image/jpeg;base64," + base::Base64Encode(screenshot);
  }
  if (state->crashes_mode) {
    for (const LocalCrash& c : PromptCrashes()) {
      state->crashes.push_back(feedback::mojom::Crash::New(
          c.id, c.time.InMillisecondsFSinceUnixEpoch(), c.process, c.size));
    }
  }
  std::move(callback).Run(std::move(state));
}

std::optional<base::DictValue> FeedbackUI::BuildReport(
    const feedback::mojom::Draft& draft) {
  std::string text(base::TrimWhitespaceASCII(draft.text, base::TRIM_ALL));
  if (text.empty()) {
    return std::nullopt;
  }
  std::optional<base::DictValue> system;
  if (draft.system) {
    const gpu::GPUInfo info =
        content::GpuDataManager::GetInstance()->GetGPUInfo();
    display::Screen* screen = display::Screen::Get();
    system = reports::BuildSystemInfo(
        info.gl_renderer, screen ? screen->GetNumDisplays() : 0,
        static_cast<int>(
            extensions::ExtensionRegistry::Get(Profile::FromWebUI(web_ui()))
                ->enabled_extensions()
                .size()));
  }
  return reports::BuildFeedback(
      ReportsService::Get().client(), draft.kind, Truncate(text, kMaxText),
      Truncate(draft.contact, kMaxContact), std::move(system));
}

void FeedbackUI::PreviewFeedback(feedback::mojom::DraftPtr draft,
                                 PreviewFeedbackCallback callback) {
  std::optional<base::DictValue> report = BuildReport(*draft);
  std::move(callback).Run(report ? reports::ToPrettyJson(*report) : "");
}

void FeedbackUI::SendFeedback(feedback::mojom::DraftPtr draft,
                              const std::vector<uint8_t>& picture,
                              SendFeedbackCallback callback) {
  std::optional<base::DictValue> report = BuildReport(*draft);
  if (!report || picture.size() > kMaxPicture) {
    std::move(callback).Run(false);
    return;
  }
  std::vector<uint8_t> screenshot = picture;
  if (screenshot.empty() && draft->screenshot) {
    screenshot = FeedbackScreenshot();
  }
  ReportsService::Get().uploader().SendReport(
      "feedback", std::move(*report), "screenshot", "image/jpeg",
      std::move(screenshot), std::move(callback));
}

void FeedbackUI::PreviewCrash(const std::string& id,
                              const std::string& note,
                              PreviewCrashCallback callback) {
  for (const LocalCrash& c : PromptCrashes()) {
    if (c.id == id) {
      std::move(callback).Run(reports::ToPrettyJson(
          reports::BuildCrash(ReportsService::Get().client(), c.process,
                              Truncate(note, kMaxNote))));
      return;
    }
  }
  std::move(callback).Run("");
}

void FeedbackUI::SendCrashes(const std::vector<std::string>& ids,
                             const std::string& note,
                             SendCrashesCallback callback) {
  ::compass::SendCrashes(ids, Truncate(note, kMaxNote), std::move(callback));
}

void FeedbackUI::Close() {
  web_ui()->GetWebContents()->ClosePage();
}

WEB_UI_CONTROLLER_TYPE_IMPL(FeedbackUI)

}  // namespace compass
