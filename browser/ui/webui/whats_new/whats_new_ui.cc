// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/whats_new/whats_new_ui.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/ui/webui/localized_strings/localized_strings.h"
#include "compass/browser/whats_new/whats_new.h"
#include "compass/browser/whats_new/whats_new_notes.h"
#include "compass/grit/compass_sidebar_resources.h"
#include "compass/grit/compass_sidebar_resources_map.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/webui/webui_util.h"

namespace compass {
namespace {

whats_new::mojom::NotesPtr ToMojo(const whats_new::WhatsNew::Notes& notes) {
  auto result = whats_new::mojom::Notes::New();
  result->from_version = notes.from_version;
  result->to_version = notes.to_version;
  result->changelog_url = whats_new::ChangelogUrl().spec();
  for (const whats_new::Release& release : notes.releases) {
    auto entry = whats_new::mojom::Release::New();
    entry->version = release.version;
    entry->channel = release.channel;
    entry->date = release.date;
    entry->chromium = release.chromium;
    entry->lead = release.lead;
    for (const whats_new::Item& item : release.items) {
      entry->items.push_back(
          whats_new::mojom::Item::New(item.title, item.text, item.glyph));
    }
    result->releases.push_back(std::move(entry));
  }
  return result;
}

}  // namespace

GURL WhatsNewUrl() {
  return GURL(
      base::StrCat({content::kChromeUIScheme, "://", kWhatsNewHost, "/"}));
}

WhatsNewUIConfig::WhatsNewUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kWhatsNewHost) {}

WhatsNewUI::WhatsNewUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui) {
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      Profile::FromWebUI(web_ui), kWhatsNewHost);
  // Shares the sidebar's resource pak; only the default page differs.
  webui::SetupWebUIDataSource(source, kCompassSidebarResources,
                              IDR_COMPASS_SIDEBAR_WHATS_NEW_HTML);
  AddSidebarPakLocalizedStrings(source);
  // The website's typefaces, from the pak (fonts/).
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FontSrc, "font-src 'self';");
}

WhatsNewUI::~WhatsNewUI() = default;

void WhatsNewUI::BindInterface(
    mojo::PendingReceiver<whats_new::mojom::PageHandler> receiver) {
  receiver_.reset();
  receiver_.Bind(std::move(receiver));
}

void WhatsNewUI::GetNotes(GetNotesCallback callback) {
  whats_new::WhatsNew& whats_new = whats_new::WhatsNew::Get();
  // Open is seen, however the page was opened.
  whats_new.MarkSeen();
  whats_new.GetNotes(base::BindOnce(
      [](GetNotesCallback callback,
         std::optional<whats_new::WhatsNew::Notes> notes) {
        if (!notes || notes->releases.empty()) {
          std::move(callback).Run(nullptr);
          return;
        }
        std::move(callback).Run(ToMojo(*notes));
      },
      std::move(callback)));
}

WEB_UI_CONTROLLER_TYPE_IMPL(WhatsNewUI)

}  // namespace compass
