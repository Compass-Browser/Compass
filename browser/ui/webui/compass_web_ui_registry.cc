// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/compass_web_ui_registry.h"

#include <memory>

#include "base/functional/bind.h"

#include "chrome/common/webui_url_constants.h"
#include "content/public/browser/web_ui_browser_interface_broker_registry.h"
#include "content/public/browser/webui_config_map.h"
#include "compass/browser/ui/webui/arc_import/compass_arc_import_ui.h"
#include "compass/browser/ui/webui/archive/archive.mojom.h"
#include "compass/browser/ui/webui/archive/archive_ui.h"
#include "compass/browser/ui/webui/claude/chat.mojom.h"
#include "compass/browser/ui/webui/claude/claude.mojom.h"
#include "compass/browser/ui/webui/claude/claude_chat_ui.h"
#include "compass/browser/ui/webui/command_bar/command_bar.mojom.h"
#include "compass/browser/ui/webui/command_bar/command_bar_ui.h"
#include "compass/browser/ui/webui/easel/easel.mojom.h"
#include "compass/browser/ui/webui/easel/easel_ui.h"
#include "compass/browser/ui/webui/empty/compass_empty_ui.h"
#include "compass/browser/ui/webui/find_bar/find_bar.mojom.h"
#include "compass/browser/ui/webui/find_bar/find_bar_ui.h"
#include "compass/browser/ui/live_folders/live_folders_untrusted_ui.h"
#include "compass/browser/ui/webui/live_folder_editor/live_folder_editor.mojom.h"
#include "compass/browser/ui/webui/live_folder_editor/live_folder_editor_ui.h"
#include "compass/browser/ui/webui/live_folders/live_folders.mojom.h"
#include "compass/browser/ui/webui/node_look/node_look.mojom.h"
#include "compass/browser/ui/webui/node_look/node_look_ui.h"
#include "compass/browser/ui/webui/page_look/page_look.mojom.h"
#include "compass/browser/ui/webui/page_look/page_look_binder.h"
#include "compass/browser/ui/webui/placeholder/compass_placeholder_ui.h"
#include "compass/browser/ui/webui/reader/reader_untrusted_ui.h"
#include "compass/browser/ui/webui/settings/compass_settings_ui.h"
#include "compass/browser/ui/webui/share/compass_share_ui.h"
#include "compass/browser/ui/webui/share/share.mojom.h"
#include "compass/browser/ui/webui/space_editor/space_editor.mojom.h"
#include "compass/browser/ui/webui/space_editor/space_editor_ui.h"
#include "compass/browser/ui/webui/sidebar/sidebar.mojom.h"
#include "compass/browser/ui/webui/sidebar/compass_sidebar_ui.h"
#include "compass/browser/ui/webui/sync/compass_sync.mojom.h"
#include "compass/browser/ui/webui/sync/compass_sync_ui.h"
#include "compass/browser/ui/webui/feedback/feedback.mojom.h"
#include "compass/browser/ui/webui/feedback/feedback_ui.h"
#include "compass/browser/ui/webui/welcome/welcome.mojom.h"
#include "compass/browser/ui/webui/welcome/welcome_ui.h"
#include "compass/browser/ui/webui/whats_new/whats_new.mojom.h"
#include "compass/browser/ui/webui/whats_new/whats_new_ui.h"
#include "url/gurl.h"

namespace compass {

void RegisterWebUIConfigs(content::WebUIConfigMap& map) {
  map.AddWebUIConfig(std::make_unique<CompassSidebarUIConfig>());
  map.AddWebUIConfig(std::make_unique<CompassPlaceholderUIConfig>());
  map.AddWebUIConfig(std::make_unique<CompassEmptyUIConfig>());
  map.AddWebUIConfig(std::make_unique<CommandBarUIConfig>());
  map.AddWebUIConfig(std::make_unique<FindBarUIConfig>());
  map.AddWebUIConfig(std::make_unique<claude::ClaudeChatUIConfig>());
  map.AddWebUIConfig(std::make_unique<CompassArcImportUIConfig>());
  map.AddWebUIConfig(std::make_unique<CompassSyncUIConfig>());
  map.AddWebUIConfig(std::make_unique<CompassSettingsUIConfig>());
  // Sharing with other people (docs/design/sync.md, "Rooms: clients").
  map.AddWebUIConfig(std::make_unique<CompassShareUIConfig>());
  // A space's editor, in a bubble (docs/design/spaces.md, "UI").
  map.AddWebUIConfig(std::make_unique<CompassSpaceEditorUIConfig>());
  // A folder's or divider's icon and color, in a bubble
  // (docs/design/sidebar.md, "Icon and color").
  map.AddWebUIConfig(std::make_unique<CompassNodeLookUIConfig>());
  // The live folder editor, in a bubble (docs/design/live-folders.md, "UI").
  map.AddWebUIConfig(std::make_unique<CompassLiveFolderEditorUIConfig>());
  // A space's archive, in a bubble (docs/design/sidebar.md).
  map.AddWebUIConfig(std::make_unique<CompassArchiveUIConfig>());
  // Easels (docs/design/easels.md); Android registers it too
  // (browser/android/android_web_ui_configs.cc).
  map.AddWebUIConfig(std::make_unique<easel::EaselUIConfig>());
  // What's new after an update (docs/design/whats-new.md), in place of
  // upstream's Google page, which is off in Compass builds anyway.
  map.RemoveConfig(GURL(chrome::kChromeUIWhatsNewURL));
  map.AddWebUIConfig(std::make_unique<WhatsNewUIConfig>());
  // The first-run onboarding (docs/design/onboarding.md).
  map.AddWebUIConfig(std::make_unique<WelcomeUIConfig>());
  map.AddWebUIConfig(std::make_unique<FeedbackUIConfig>());
  // Runs live folder plugins (docs/design/live-folders.md, "Runtime").
  map.AddUntrustedWebUIConfig(
      std::make_unique<LiveFoldersUntrustedUIConfig>());
  // The reader view (docs/design/reader-mode.md).
  map.AddUntrustedWebUIConfig(std::make_unique<ReaderUntrustedUIConfig>());

  // No bookmark manager: pinned tabs are the bookmarks. Upstream registers
  // it before calling here.
  map.RemoveConfig(GURL(chrome::kChromeUIBookmarksURL));
}

void PopulateWebUIInterfaceBrokers(
    content::WebUIBrowserInterfaceBrokerRegistry& registry) {
  registry.ForWebUI<CompassSidebarUI>()
      .Add<sidebar::mojom::PageHandlerFactory>();
  registry.ForWebUI<CompassPlaceholderUI>()
      .Add<sidebar::mojom::PlaceholderHandler>();
  registry.ForWebUI<CompassEmptyUI>()
      .Add<sidebar::mojom::EmptyPageHandler>();
  registry.ForWebUI<CommandBarUI>()
      .Add<command_bar::mojom::PageHandlerFactory>();
  registry.ForWebUI<FindBarUI>()
      .Add<find_bar::mojom::PageHandlerFactory>();
  registry.ForWebUI<claude::ClaudeChatUI>()
      .Add<claude::chat::mojom::PageHandlerFactory>();
  registry.ForWebUI<CompassArcImportUI>()
      .Add<sidebar::mojom::ArcImportHandler>();
  registry.ForWebUI<CompassSyncUI>()
      .Add<sync::mojom::PageHandlerFactory>();
  registry.ForWebUI<CompassSettingsUI>()
      .Add<sidebar::mojom::SettingsWindowHandlerFactory>()
      .Add<sidebar::mojom::SettingsHandler>()
      .Add<sidebar::mojom::ArcImportHandler>()
      .Add<sync::mojom::PageHandlerFactory>()
      .Add<claude::mojom::SettingsHandler>();
  registry.ForWebUI<CompassShareUI>()
      .Add<share::mojom::PageHandlerFactory>();
  registry.ForWebUI<CompassSpaceEditorUI>()
      .Add<space_editor::mojom::PageHandlerFactory>();
  registry.ForWebUI<CompassNodeLookUI>()
      .Add<node_look::mojom::PageHandlerFactory>();
  registry.ForWebUI<CompassLiveFolderEditorUI>()
      .Add<live_folder_editor::mojom::PageHandlerFactory>();
  registry.ForWebUI<CompassArchiveUI>()
      .Add<archive::mojom::PageHandlerFactory>();
  registry.ForWebUI<easel::EaselUI>()
      .Add<easel::mojom::PageHandlerFactory>();
  registry.ForWebUI<WhatsNewUI>().Add<whats_new::mojom::PageHandler>();
  registry.ForWebUI<WelcomeUI>().Add<welcome::mojom::PageHandler>();
  registry.ForWebUI<FeedbackUI>().Add<feedback::mojom::PageHandler>();

  // Upstream fills the untrusted registry elsewhere; this is called once,
  // as the trusted one is filled.
  content::WebUIBrowserInterfaceBrokerRegistry::GetUntrustedRegistry()
      .ForWebUI<LiveFoldersUntrustedUI>()
      .Add<live_folders::mojom::PageHandlerFactory>();
}

void PopulateWebUIFrameBinders(
    mojo::BinderMapWithContext<content::RenderFrameHost*>* map) {
  map->Add<mojom::PageLookHandler>(base::BindRepeating(&BindPageLookHandler));
}

}  // namespace compass
