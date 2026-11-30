// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_BROWSER_SAFARI_USER_AGENT_H_
#define COMPASS_MEDIA_WEBKIT_BROWSER_SAFARI_USER_AGENT_H_

namespace content {
class WebContents;
}

namespace compass::webkit {

// WebKit player sites present as Safari (docs/design/webkit-player.md):
// their players pick FairPlay, and their license servers expect Safari.
// Gives main-frame navigations to them Safari's user agent, with no client
// hints, and takes it back for other sites. Attached to every tab by
// chrome/browser/ui/tabs/tab_features.cc
// (patches/chrome-browser-ui-tabs-tab_features.cc.patch).
void AttachSafariUserAgent(content::WebContents* web_contents);

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_BROWSER_SAFARI_USER_AGENT_H_
