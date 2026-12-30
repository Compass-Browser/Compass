// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/node_look/node_look_ui.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/webui/theme_source.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "compass/browser/rooms/room_service.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/ui/webui/bubble/bubble_look_mojo.h"
#include "compass/browser/ui/webui/localized_strings/localized_strings.h"
#include "compass/browser/ui/webui/sidebar/space_mojo.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/grit/compass_sidebar_resources.h"
#include "compass/grit/compass_sidebar_resources_map.h"
#include "content/public/browser/url_data_source.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "net/base/url_util.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/webui/webui_util.h"

namespace compass {

GURL NodeLookUrl(const base::Uuid& node_id) {
  return GURL(
      base::StrCat({content::kChromeUIScheme, "://", kCompassNodeLookHost,
                    "/?id=", node_id.AsLowercaseString()}));
}

// The UI ----------------------------------------------------------------------

CompassNodeLookUIConfig::CompassNodeLookUIConfig()
    : DefaultTopChromeWebUIConfig(content::kChromeUIScheme,
                                  kCompassNodeLookHost) {}

bool CompassNodeLookUIConfig::ShouldAutoResizeHost() {
  // The pickers are taller than the choices.
  return true;
}

CompassNodeLookUI::CompassNodeLookUI(content::WebUI* web_ui, const GURL& url)
    : TopChromeWebUIController(web_ui) {
  std::string id;
  net::GetValueForKeyInQuery(url, "id", &id);
  node_id_ = base::Uuid::ParseLowercase(id);
  Profile* profile = Profile::FromWebUI(web_ui);
  content::WebUIDataSource* source =
      content::WebUIDataSource::CreateAndAdd(profile, kCompassNodeLookHost);
  webui::SetupWebUIDataSource(source, kCompassSidebarResources,
                              IDR_COMPASS_SIDEBAR_NODE_LOOK_HTML);
  AddSidebarPakLocalizedStrings(source);
  content::URLDataSource::Add(profile, std::make_unique<ThemeSource>(profile));
}

CompassNodeLookUI::~CompassNodeLookUI() = default;

void CompassNodeLookUI::BindInterface(
    mojo::PendingReceiver<node_look::mojom::PageHandlerFactory> receiver) {
  factory_receiver_.reset();
  factory_receiver_.Bind(std::move(receiver));
}

void CompassNodeLookUI::CreatePageHandler(
    mojo::PendingRemote<node_look::mojom::Page> page,
    mojo::PendingReceiver<node_look::mojom::PageHandler> receiver) {
  // Only in a window's bubble (ShowNodeLookBubble()): the window says whose
  // sidebar this is.
  BrowserWindowInterface* browser =
      webui::GetBrowserWindowInterface(web_ui()->GetWebContents());
  if (!browser || !WindowFeatures::From(browser)) {
    return;
  }
  handler_ = std::make_unique<NodeLookPageHandler>(
      std::move(receiver), std::move(page), this, browser, node_id_);
}

WEB_UI_CONTROLLER_TYPE_IMPL(CompassNodeLookUI)

// The handler -----------------------------------------------------------------

NodeLookPageHandler::NodeLookPageHandler(
    mojo::PendingReceiver<node_look::mojom::PageHandler> receiver,
    mojo::PendingRemote<node_look::mojom::Page> page,
    CompassNodeLookUI* controller,
    BrowserWindowInterface* browser,
    const base::Uuid& node_id)
    : receiver_(this, std::move(receiver)),
      page_(std::move(page)),
      controller_(controller),
      browser_(browser),
      node_id_(node_id) {
  SpaceList& list = WindowFeatures::From(browser_)->service().space_list();
  list_observation_.Observe(&list);
  if (node_id_.is_valid()) {
    for (const auto& space : list.spaces()) {
      if (space->FindById(node_id_)) {
        space_observation_.Observe(space.get());
        break;
      }
    }
  }
}

NodeLookPageHandler::~NodeLookPageHandler() = default;

void NodeLookPageHandler::GetNode(GetNodeCallback callback) {
  const SidebarNode* node = FindNode();
  if (!node) {
    std::move(callback).Run(nullptr);
    return;
  }
  std::move(callback).Run(node_look::mojom::NodeLook::New(
      base::UTF16ToUTF8(node->title()),
      node->type() == SidebarNode::Type::kDivider,
      ToMojoColor(GetNodeColor(*node)), ToMojoIcon(node->icon())));
}

void NodeLookPageHandler::SetColor(sidebar::mojom::SpaceColorPtr color) {
  if (SidebarNode* node = FindEditableNode()) {
    space_observation_.GetSource()->SetNodeColor(
        node, color ? SpaceColor::FromSkColor(
                          SkColorSetRGB(color->red, color->green, color->blue))
                    : SpaceColor());
  }
}

void NodeLookPageHandler::SetIcon(sidebar::mojom::SpaceIconPtr icon) {
  SidebarNode* node = FindEditableNode();
  std::optional<SpaceIcon> valid = FromMojoIcon(icon);
  if (node && valid) {
    space_observation_.GetSource()->SetNodeIcon(node, std::move(*valid));
  }
}

void NodeLookPageHandler::GetLook(GetLookCallback callback) {
  std::move(callback).Run(
      GetBubbleLookFor(controller_->web_ui()->GetWebContents()));
}

void NodeLookPageHandler::ShowUI() {
  if (controller_->embedder()) {
    controller_->embedder()->ShowUI();
  }
}

void NodeLookPageHandler::Close() {
  if (controller_->embedder()) {
    controller_->embedder()->CloseUI();
  }
}

void NodeLookPageHandler::OnSpaceWillBeRemoved(SpaceModel& space) {
  if (space_observation_.IsObservingSource(&space)) {
    space_observation_.Reset();
    CloseSoon();
  }
}

void NodeLookPageHandler::OnNodeChanged(const SidebarNode& node) {
  if (node.id() == node_id_) {
    page_->NodeChanged();
  }
}

void NodeLookPageHandler::OnNodeWillBeRemoved(const SidebarNode& node) {
  // It, or a folder it's in.
  const SidebarNode* own = FindNode();
  if (own && node.Contains(own)) {
    space_observation_.Reset();
    CloseSoon();
  }
}

void NodeLookPageHandler::OnNodeWillMoveToSpace(const SidebarNode& node) {
  OnNodeWillBeRemoved(node);
}

SidebarNode* NodeLookPageHandler::FindNode() {
  if (!space_observation_.IsObserving()) {
    return nullptr;
  }
  SidebarNode* node = space_observation_.GetSource()->FindById(node_id_);
  return node && CanHaveNodeLook(*node) ? node : nullptr;
}

SidebarNode* NodeLookPageHandler::FindEditableNode() {
  SidebarNode* node = FindNode();
  rooms::RoomService* rooms =
      rooms::RoomService::GetIfExists(browser_->GetProfile());
  return node && rooms && rooms->GetNodeState(*node).read_only ? nullptr : node;
}

void NodeLookPageHandler::CloseSoon() {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&NodeLookPageHandler::Close, weak_factory_.GetWeakPtr()));
}

}  // namespace compass
