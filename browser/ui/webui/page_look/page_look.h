// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_PAGE_LOOK_PAGE_LOOK_H_
#define COMPASS_BROWSER_UI_WEBUI_PAGE_LOOK_PAGE_LOOK_H_

namespace content {
class WebUIDataSource;
}  // namespace content

namespace compass {

// Gives one of upstream's WebUI pages (chrome://downloads,
// chrome://extensions) Compass's look (docs/design/page-look.md): serves the
// page_look/ modules from `source`, which the page's HTML loads before its own
// script (see patches/). The page then binds compass.mojom.PageLookHandler
// (BindPageLookHandler(), page_look_binder.h) for its window's space color.
// Upstream's controllers call it once they've made their data source.
// Defined in //compass/browser/ui:ui; the header alone is
// //compass/browser/ui:page_look_hooks, so upstream's targets can depend on
// it without a cycle.
void AddPageLook(content::WebUIDataSource* source);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_WEBUI_PAGE_LOOK_PAGE_LOOK_H_
