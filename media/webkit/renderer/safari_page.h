// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_RENDERER_SAFARI_PAGE_H_
#define COMPASS_MEDIA_WEBKIT_RENDERER_SAFARI_PAGE_H_

namespace blink {
class WebLocalFrame;
}

namespace compass::webkit {

// Whether `frame`'s page presents as Safari: its navigation committed with
// kSafariUserAgent, which the browser gives WebKit player sites while
// "Play protected video with WebKit" is on.
bool IsSafariPage(blink::WebLocalFrame* frame);

// Whether `frame`'s page presents as Edge (Windows): its navigation committed
// with EdgeUserAgent(), which the browser gives protected video sites there
// (docs/design/present-as-edge.md).
bool IsEdgePage(blink::WebLocalFrame* frame);

// Runs safari_page.js in `frame`'s main world if its page presents as
// Safari (its navigation committed with kSafariUserAgent: a WebKit player
// site): Safari's navigator.vendor and legacy EME. Called by
// ChromeContentRendererClient::RunScriptsAtDocumentStart()
// (patches/chrome-renderer-chrome_content_renderer_client.cc.patch), before
// the page's scripts.
//
// On a page that presents as Edge, it runs edge_page.js instead: Edge's
// legacy window.MSMediaKeys (docs/design/present-as-edge.md, "MSMediaKeys").
void MaybeInjectSafariPage(blink::WebLocalFrame* frame);

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_RENDERER_SAFARI_PAGE_H_
