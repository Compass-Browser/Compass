// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_FEEDBACK_FEEDBACK_UI_H_
#define COMPASS_BROWSER_UI_WEBUI_FEEDBACK_FEEDBACK_UI_H_

#include <vector>

#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "compass/browser/ui/webui/feedback/feedback.mojom.h"
#include "content/public/browser/webui_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"
#include "url/gurl.h"

namespace content {
class WebUI;
}

namespace compass {

inline constexpr char kFeedbackHost[] = "compass-feedback";

// compass://compass-feedback/: the form; ?crashes: the crash
// prompt.
GURL FeedbackUrl();
GURL FeedbackCrashesUrl();

class FeedbackUI;

class FeedbackUIConfig : public content::DefaultWebUIConfig<FeedbackUI> {
 public:
  FeedbackUIConfig();
};

// The feedback form and crash prompt (docs/design/analytics.md), opened in
// a dialog by ShowFeedbackDialog(). The page is in the sidebar's pak.
class FeedbackUI : public ui::MojoWebUIController,
                   public feedback::mojom::PageHandler {
 public:
  explicit FeedbackUI(content::WebUI* web_ui);
  FeedbackUI(const FeedbackUI&) = delete;
  FeedbackUI& operator=(const FeedbackUI&) = delete;
  ~FeedbackUI() override;

  void BindInterface(
      mojo::PendingReceiver<feedback::mojom::PageHandler> receiver);

  // feedback::mojom::PageHandler:
  void GetState(GetStateCallback callback) override;
  void PreviewFeedback(feedback::mojom::DraftPtr draft,
                       PreviewFeedbackCallback callback) override;
  void SendFeedback(feedback::mojom::DraftPtr draft,
                    const std::vector<uint8_t>& picture,
                    SendFeedbackCallback callback) override;
  void PreviewCrash(const std::string& id,
                    const std::string& note,
                    PreviewCrashCallback callback) override;
  void SendCrashes(const std::vector<std::string>& ids,
                   const std::string& note,
                   SendCrashesCallback callback) override;
  void Close() override;

 private:
  // The report |draft| makes (without the screenshot), or nullopt if it
  // can't be sent (no text).
  std::optional<base::DictValue> BuildReport(
      const feedback::mojom::Draft& draft);

  mojo::Receiver<feedback::mojom::PageHandler> receiver_{this};
  base::WeakPtrFactory<FeedbackUI> weak_factory_{this};

  WEB_UI_CONTROLLER_TYPE_DECL();
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_WEBUI_FEEDBACK_FEEDBACK_UI_H_
