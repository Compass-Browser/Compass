// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_NODE_LOOK_NODE_LOOK_UI_H_
#define COMPASS_BROWSER_UI_WEBUI_NODE_LOOK_NODE_LOOK_UI_H_

#include <memory>
#include <string>
#include <string_view>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/uuid.h"
#include "chrome/browser/ui/webui/top_chrome/top_chrome_web_ui_controller.h"
#include "chrome/browser/ui/webui/top_chrome/top_chrome_webui_config.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/webui/node_look/node_look.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "url/gurl.h"

class BrowserWindowInterface;

namespace content {
class WebUI;
}  // namespace content

namespace compass {

class SidebarNode;

// chrome://compass-node-look/?id=<node>: a folder's or divider's icon and
// color, in a bubble beside its row (ShowNodeLookBubble();
// docs/design/sidebar.md, "Icon and color").
inline constexpr char kCompassNodeLookHost[] = "compass-node-look";

// The bubble's URL for a folder or divider.
GURL NodeLookUrl(const base::Uuid& node_id);

class CompassNodeLookUI;

class CompassNodeLookUIConfig
    : public DefaultTopChromeWebUIConfig<CompassNodeLookUI> {
 public:
  CompassNodeLookUIConfig();

  // DefaultTopChromeWebUIConfig:
  bool ShouldAutoResizeHost() override;
};

// Edits one folder or divider of the window's profile. It closes the bubble
// when that goes, or goes to another space.
class NodeLookPageHandler : public node_look::mojom::PageHandler,
                            public SpaceList::Observer,
                            public SpaceModel::Observer {
 public:
  NodeLookPageHandler(
      mojo::PendingReceiver<node_look::mojom::PageHandler> receiver,
      mojo::PendingRemote<node_look::mojom::Page> page,
      CompassNodeLookUI* controller,
      BrowserWindowInterface* browser,
      const base::Uuid& node_id);
  NodeLookPageHandler(const NodeLookPageHandler&) = delete;
  NodeLookPageHandler& operator=(const NodeLookPageHandler&) = delete;
  ~NodeLookPageHandler() override;

  // node_look::mojom::PageHandler:
  void GetNode(GetNodeCallback callback) override;
  void SetColor(sidebar::mojom::SpaceColorPtr color) override;
  void SetIcon(sidebar::mojom::SpaceIconPtr icon) override;
  void GetLook(GetLookCallback callback) override;
  void ShowUI() override;
  void Close() override;

  // SpaceList::Observer:
  void OnSpaceWillBeRemoved(SpaceModel& space) override;

  // SpaceModel::Observer:
  void OnNodeChanged(const SidebarNode& node) override;
  void OnNodeWillBeRemoved(const SidebarNode& node) override;
  void OnNodeWillMoveToSpace(const SidebarNode& node) override;

 private:
  // The folder or divider, or null once it's gone.
  SidebarNode* FindNode();
  // The same, unless it's a viewer's (sharing).
  SidebarNode* FindEditableNode();
  // Closes the bubble once the observers' caller is done.
  void CloseSoon();

  mojo::Receiver<node_look::mojom::PageHandler> receiver_;
  mojo::Remote<node_look::mojom::Page> page_;
  const raw_ptr<CompassNodeLookUI> controller_;
  const raw_ptr<BrowserWindowInterface> browser_;
  const base::Uuid node_id_;
  base::ScopedObservation<SpaceList, SpaceList::Observer> list_observation_{
      this};
  // The node's space; none once the node is gone from it.
  base::ScopedObservation<SpaceModel, SpaceModel::Observer> space_observation_{
      this};
  base::WeakPtrFactory<NodeLookPageHandler> weak_factory_{this};
};

class CompassNodeLookUI : public TopChromeWebUIController,
                          public node_look::mojom::PageHandlerFactory {
 public:
  CompassNodeLookUI(content::WebUI* web_ui, const GURL& url);
  CompassNodeLookUI(const CompassNodeLookUI&) = delete;
  CompassNodeLookUI& operator=(const CompassNodeLookUI&) = delete;
  ~CompassNodeLookUI() override;

  void BindInterface(
      mojo::PendingReceiver<node_look::mojom::PageHandlerFactory> receiver);

  static constexpr std::string_view GetWebUIName() { return "CompassNodeLook"; }

 private:
  // node_look::mojom::PageHandlerFactory:
  void CreatePageHandler(
      mojo::PendingRemote<node_look::mojom::Page> page,
      mojo::PendingReceiver<node_look::mojom::PageHandler> receiver) override;

  // From the URL.
  base::Uuid node_id_;
  std::unique_ptr<NodeLookPageHandler> handler_;
  mojo::Receiver<node_look::mojom::PageHandlerFactory> factory_receiver_{this};

  WEB_UI_CONTROLLER_TYPE_DECL();
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_WEBUI_NODE_LOOK_NODE_LOOK_UI_H_
