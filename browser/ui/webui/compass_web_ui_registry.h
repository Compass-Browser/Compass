// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_COMPASS_WEB_UI_REGISTRY_H_
#define COMPASS_BROWSER_UI_WEBUI_COMPASS_WEB_UI_REGISTRY_H_

#include "mojo/public/cpp/bindings/binder_map.h"

namespace content {
class RenderFrameHost;
class WebUIBrowserInterfaceBrokerRegistry;
class WebUIConfigMap;
}  // namespace content

namespace compass {

// Called from RegisterChromeWebUIConfigs() (see patches/).
void RegisterWebUIConfigs(content::WebUIConfigMap& map);

// Called from PopulateChromeWebUIFrameInterfaceBrokersTrustedPartsDesktop()
// (see patches/).
void PopulateWebUIInterfaceBrokers(
    content::WebUIBrowserInterfaceBrokerRegistry& registry);

// Called from PopulateChromeWebUIFrameBindersPartsDesktop() (see patches/),
// for interfaces upstream's own WebUI pages bind: the page look's
// (page_look_binder.h).
void PopulateWebUIFrameBinders(
    mojo::BinderMapWithContext<content::RenderFrameHost*>* map);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_WEBUI_COMPASS_WEB_UI_REGISTRY_H_
