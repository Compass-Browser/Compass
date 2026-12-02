// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_RENDERER_WIDEVINE_WATCH_H_
#define COMPASS_MEDIA_WEBKIT_RENDERER_WIDEVINE_WATCH_H_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "compass/media/webkit/public/mojom/webkit_player.mojom-forward.h"
#include "media/base/cdm_factory.h"
#include "media/base/content_decryption_module.h"

namespace compass::webkit {

using ReportCallback =
    base::OnceCallback<void(mojom::WidevineFailure failure)>;

// A frame's Widevine failures, across its CDMs (a player that fails often
// starts over with a new one): the first is reported, once, and the browser
// then moves the site to the WebKit player.
class WidevineFrame : public base::RefCounted<WidevineFrame> {
 public:
  // Sessions the page closed after a licence request and before a usable
  // key that make a failure: one could be a player's probe, two aren't.
  static constexpr int kAbandonedToReport = 2;

  explicit WidevineFrame(ReportCallback report);
  WidevineFrame(const WidevineFrame&) = delete;
  WidevineFrame& operator=(const WidevineFrame&) = delete;

  void Report(mojom::WidevineFailure failure);
  // A session closed by the page while it waited for its licence.
  void OnAbandoned();
  bool reported() const { return !report_; }

 private:
  friend class base::RefCounted<WidevineFrame>;
  ~WidevineFrame();

  ReportCallback report_;
  int abandoned_ = 0;
};

// Watches a page's Widevine CDM for the failures that mean the site needs
// FairPlay (docs/design/webkit-player.md, "Which videos"): its update() with
// the licence rejected, a key output-restricted or in error, no usable key
// 10 seconds after a session's licence request, or sessions the page closed
// while waiting for one (WidevineFrame::kAbandonedToReport). They go to the
// frame's WidevineFrame.
class WidevineWatch : public base::RefCounted<WidevineWatch> {
 public:
  static constexpr base::TimeDelta kLicenceTimeout = base::Seconds(10);

  explicit WidevineWatch(scoped_refptr<WidevineFrame> frame);
  WidevineWatch(const WidevineWatch&) = delete;
  WidevineWatch& operator=(const WidevineWatch&) = delete;

  // The CDM's callbacks, watched; they go on to `cb` as they were.
  media::SessionMessageCB WatchMessages(media::SessionMessageCB cb);
  media::SessionKeysChangeCB WatchKeys(media::SessionKeysChangeCB cb);
  media::SessionClosedCB WatchClosed(media::SessionClosedCB cb);

  // `cdm`, its UpdateSession() watched.
  scoped_refptr<media::ContentDecryptionModule> WrapCdm(
      scoped_refptr<media::ContentDecryptionModule> cdm);

  // A CdmFactory's CdmCreatedCB that wraps the CDM.
  media::CdmCreatedCB WrapCreated(media::CdmCreatedCB cb);

  void OnLicenceRequest(const std::string& session_id);
  void OnKeysChange(const std::string& session_id,
                    const media::CdmKeysInfo& keys);
  void OnClosed(const std::string& session_id);
  void OnUpdateRejected();

  bool reported() const;

 private:
  friend class base::RefCounted<WidevineWatch>;
  ~WidevineWatch();

  void Report(mojom::WidevineFailure failure);

  const scoped_refptr<WidevineFrame> frame_;
  // Sessions waiting for a usable key since their licence request.
  std::map<std::string, std::unique_ptr<base::OneShotTimer>> waiting_;

  base::WeakPtrFactory<WidevineWatch> weak_factory_{this};
};

// The key systems watched: Widevine's ("com.widevine.alpha" and its
// experiments).
bool IsWidevineKeySystem(const std::string& key_system);

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_RENDERER_WIDEVINE_WATCH_H_
