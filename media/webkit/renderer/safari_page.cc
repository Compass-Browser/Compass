// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/renderer/safari_page.h"

#include "compass/media/webkit/common/webkit_player_features.h"
#include "compass/media/webkit/renderer/edge_page_js.h"
#include "compass/media/webkit/renderer/safari_page_js.h"
#include "third_party/blink/public/platform/web_runtime_features.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_local_frame_client.h"
#include "third_party/blink/public/web/web_script_source.h"

namespace compass::webkit {

bool IsSafariPage(blink::WebLocalFrame* frame) {
  // The user agent override the frame's navigation committed with: the
  // tab's, which present_as_user_agent.cc sets for WebKit player sites while
  // the setting is on.
  return frame && IsFairPlayEnabled() && frame->Client() &&
         frame->Client()->UserAgentOverride().Utf8() == kSafariUserAgent;
}

bool IsEdgePage(blink::WebLocalFrame* frame) {
  return frame && IsPresentAsEdgeEnabled() && frame->Client() &&
         frame->Client()->UserAgentOverride().Utf8() == EdgeUserAgent();
}

void MaybeInjectSafariPage(blink::WebLocalFrame* frame) {
  if (IsEdgePage(frame)) {
    // Edge's legacy window.MSMediaKeys, which Netflix asks before it picks
    // PlayReady (edge_page.js).
    frame->ExecuteScript(blink::WebScriptSource(
        blink::WebString::FromUtf8(assets::kEdgePageJs)));
    return;
  }
  if (!IsSafariPage(frame)) {
    return;
  }
  // The element's audioTracks and videoTracks, as Safari has them: Prime
  // Video's player picks the language with them (a URL player's tracks are
  // WebKit's, WebKitUrlDemuxer). Blink's are behind a flag, for the whole
  // process: this one is the site's (site isolation), and its media
  // elements' bindings aren't made yet (this runs before the page's
  // scripts, and safari_page.js below is the first to use them).
  blink::WebRuntimeFeatures::EnableFeatureFromString("AudioVideoTracks", true);
  frame->ExecuteScript(blink::WebScriptSource(
      blink::WebString::FromUtf8(assets::kSafariPageJs)));
}

}  // namespace compass::webkit
