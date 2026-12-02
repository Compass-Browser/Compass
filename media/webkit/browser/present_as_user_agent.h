// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_BROWSER_PRESENT_AS_USER_AGENT_H_
#define COMPASS_MEDIA_WEBKIT_BROWSER_PRESENT_AS_USER_AGENT_H_

namespace blink {
struct UserAgentMetadata;
}

namespace content {
class WebContents;
}

namespace compass::webkit {

// Protected video sites present as the browser whose DRM Compass can give
// them, so their players pick it and their licence servers accept it:
//  - macOS: Safari (docs/design/webkit-player.md), for FairPlay. Safari's
//    user agent, no client hints.
//  - Windows: Edge (docs/design/present-as-edge.md), for PlayReady. Edge's
//    user agent and client hints with Microsoft Edge among the brands.
// Sets the tab's user agent for main-frame navigations to them, and takes
// it back for other sites. Attached to every tab by
// chrome/browser/ui/tabs/tab_features.cc
// (patches/chrome-browser-ui-tabs-tab_features.cc.patch).
void AttachPresentAsUserAgent(content::WebContents* web_contents);

// `chromium`'s client hints as Edge's: "Microsoft Edge" added to both brand
// lists at Chromium's versions, before Chromium itself, as Edge lists it.
// Everything else (platform, architecture...) stays Compass's own.
blink::UserAgentMetadata EdgeUserAgentMetadata(
    const blink::UserAgentMetadata& chromium);

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_BROWSER_PRESENT_AS_USER_AGENT_H_
