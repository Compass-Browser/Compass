// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_WELCOME_WELCOME_UI_H_
#define COMPASS_BROWSER_UI_WEBUI_WELCOME_WELCOME_UI_H_

#include "base/memory/weak_ptr.h"
#include "chrome/browser/shell_integration.h"
#include "compass/browser/ui/webui/welcome/welcome.mojom.h"
#include "content/public/browser/webui_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"
#include "url/gurl.h"

namespace content {
class WebUI;
}

namespace compass {

class SpaceModel;

// compass://welcome. Upstream's own welcome page is gone from Chromium.
inline constexpr char kWelcomeHost[] = "welcome";

GURL WelcomeUrl();
// compass://welcome/?analytics: only the "Help improve Compass" step, the
// once-only question for installs from before it (docs/design/analytics.md).
GURL WelcomeAnalyticsUrl();

class WelcomeUI;

class WelcomeUIConfig : public content::DefaultWebUIConfig<WelcomeUI> {
 public:
  WelcomeUIConfig();
};

// The first-run onboarding (docs/design/onboarding.md), which
// onboarding::MaybeOpenOnboarding() opens in a tab. The page is in the
// sidebar's pak.
class WelcomeUI : public ui::MojoWebUIController,
                  public welcome::mojom::PageHandler {
 public:
  explicit WelcomeUI(content::WebUI* web_ui);
  WelcomeUI(const WelcomeUI&) = delete;
  WelcomeUI& operator=(const WelcomeUI&) = delete;
  ~WelcomeUI() override;

  void BindInterface(
      mojo::PendingReceiver<welcome::mojom::PageHandler> receiver);

  // welcome::mojom::PageHandler:
  void GetState(GetStateCallback callback) override;
  void SetUserName(const std::string& name) override;
  void OpenImport() override;
  void SetAsDefaultBrowser(SetAsDefaultBrowserCallback callback) override;
  void RenameSpace(const std::string& id, const std::string& name) override;
  void SetSpaceColor(const std::string& id,
                     sidebar::mojom::SpaceColorPtr color) override;
  void SetSpaceIcon(const std::string& id,
                    sidebar::mojom::SpaceIconPtr icon) override;
  void OpenSync() override;
  void SetAdBlockEnabled(bool enabled) override;
  void SetAnalyticsEnabled(bool enabled) override;
  void GetAnalyticsPreview(GetAnalyticsPreviewCallback callback) override;
  void OpenAiSettings() override;
  void Finish() override;

 private:
  // The space of the window the page is in, or null.
  SpaceModel* WindowSpace();
  // The profile's space |id|, if it can be edited.
  SpaceModel* FindEditableSpace(const std::string& id);
  // Opens the settings window at |sub_page|.
  void ShowSettingsSubPage(const char* sub_page);

  void OnDefaultBrowserState(
      base::OnceCallback<void(sidebar::mojom::DefaultBrowserStatePtr)>
          callback,
      shell_integration::DefaultWebClientState state);
  void OnImportSources(GetStateCallback callback, bool has_import_sources);

  mojo::Receiver<welcome::mojom::PageHandler> receiver_{this};
  base::WeakPtrFactory<WelcomeUI> weak_factory_{this};

  WEB_UI_CONTROLLER_TYPE_DECL();
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_WEBUI_WELCOME_WELCOME_UI_H_
