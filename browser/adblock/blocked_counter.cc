// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/adblock/blocked_counter.h"

#include <utility>

#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"

namespace compass::adblock {

BlockedCounter::BlockedCounter(content::WebContents* contents)
    : content::WebContentsUserData<BlockedCounter>(*contents),
      content::WebContentsObserver(contents) {
  if (auto* manager =
          subresource_filter::SubresourceFilterObserverManager::FromWebContents(
              contents)) {
    observation_.Observe(manager);
  }
}

BlockedCounter::~BlockedCounter() = default;

base::CallbackListSubscription BlockedCounter::RegisterCountChanged(
    base::RepeatingClosure callback) {
  return callbacks_.Add(std::move(callback));
}

void BlockedCounter::OnSubresourceFilterGoingAway() {
  observation_.Reset();
}

void BlockedCounter::OnChildFrameNavigationEvaluated(
    content::NavigationHandle* navigation_handle,
    subresource_filter::LoadPolicy load_policy) {
  // DISALLOW only while blocking: dry run says WOULD_DISALLOW. A blocked
  // frame's navigation is canceled, so it's told once.
  if (load_policy != subresource_filter::LoadPolicy::DISALLOW) {
    return;
  }
  content::RenderFrameHost* parent =
      navigation_handle->GetParentFrameOrOuterDocument();
  if (!parent || !IsInPrimaryPage(parent)) {
    return;
  }
  SetCount(count_ + 1);
}

void BlockedCounter::OnDocumentLoadStatistics(
    content::RenderFrameHost* render_frame_host,
    int num_loads_disallowed) {
  if (!render_frame_host || !IsInPrimaryPage(render_frame_host)) {
    return;
  }
  int& document = documents_[render_frame_host->GetDocumentToken()];
  const int change = num_loads_disallowed - document;
  document = num_loads_disallowed;
  if (change != 0) {
    SetCount(count_ + change);
  }
}

void BlockedCounter::PrimaryPageChanged(content::Page& page) {
  documents_.clear();
  // A page restored from the back/forward cache reports nothing again, so
  // it shows 0 until a document of it loads.
  SetCount(0);
}

// static
bool BlockedCounter::IsInPrimaryPage(content::RenderFrameHost* frame) {
  return frame->GetOutermostMainFrame()->IsInPrimaryMainFrame();
}

void BlockedCounter::SetCount(int count) {
  if (count == count_) {
    return;
  }
  count_ = count;
  callbacks_.Notify();
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(BlockedCounter);

}  // namespace compass::adblock
