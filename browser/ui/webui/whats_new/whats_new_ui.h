// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_WHATS_NEW_WHATS_NEW_UI_H_
#define COMPASS_BROWSER_UI_WEBUI_WHATS_NEW_WHATS_NEW_UI_H_

#include "compass/browser/ui/webui/whats_new/whats_new.mojom.h"
#include "content/public/browser/webui_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"
#include "url/gurl.h"

namespace content {
class WebUI;
}

namespace compass {

// compass://whats-new. Upstream's chrome://whats-new (Google's, off in
// Compass) is replaced (compass_web_ui_registry.cc).
inline constexpr char kWhatsNewHost[] = "whats-new";

GURL WhatsNewUrl();

class WhatsNewUI;

class WhatsNewUIConfig : public content::DefaultWebUIConfig<WhatsNewUI> {
 public:
  WhatsNewUIConfig();
};

// What's new since the version the user last saw (docs/design/whats-new.md),
// from whats_new::WhatsNew. The page is in the sidebar's pak.
class WhatsNewUI : public ui::MojoWebUIController,
                   public whats_new::mojom::PageHandler {
 public:
  explicit WhatsNewUI(content::WebUI* web_ui);
  WhatsNewUI(const WhatsNewUI&) = delete;
  WhatsNewUI& operator=(const WhatsNewUI&) = delete;
  ~WhatsNewUI() override;

  void BindInterface(
      mojo::PendingReceiver<whats_new::mojom::PageHandler> receiver);

  // whats_new::mojom::PageHandler:
  void GetNotes(GetNotesCallback callback) override;

 private:
  mojo::Receiver<whats_new::mojom::PageHandler> receiver_{this};

  WEB_UI_CONTROLLER_TYPE_DECL();
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_WEBUI_WHATS_NEW_WHATS_NEW_UI_H_
