// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_BROWSER_WIDEVINE_HELPER_WIN_H_
#define COMPASS_MEDIA_WEBKIT_BROWSER_WIDEVINE_HELPER_WIN_H_

#include <stdint.h>

#include <map>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/timer/timer.h"
#include "base/values.h"

namespace compass::webkit {

class WidevineHelperChannel;

// The Widevine helper (docs/design/widevine-helper.md): a windowless,
// VMP-signed app that plays protected audio for sites whose licence servers
// refuse Compass's own Widevine. One process for the browser, started for
// the first page and ended a while after the last, spoken to over a named
// pipe that only it can open. UI thread only.
class WidevineHelper {
 public:
  // One of the helper's player pages (WebKitPlayerPage on Windows).
  class Page {
   public:
    virtual void OnHelperMessage(base::DictValue message) = 0;
    // The page or the whole helper ended, or never started. The page's id
    // is no longer the helper's.
    virtual void OnHelperGone() = 0;

   protected:
    virtual ~Page() = default;
  };

  static WidevineHelper& Get();

  WidevineHelper(const WidevineHelper&) = delete;
  WidevineHelper& operator=(const WidevineHelper&) = delete;

  // Whether there's a helper to start: the installed one
  // (WidevineHelperInstaller), or --compass-widevine-helper's.
  static bool IsInstalled();

  // Opens a page in the helper, starting it if it isn't running; returns the
  // page's id. Messages can be sent at once.
  int OpenPage(Page* page);
  void ClosePage(int id);
  // Calls the page's relay(message), with `data` for an append.
  void Send(int id, base::DictValue message, std::vector<uint8_t> data);

 private:
  friend class base::NoDestructor<WidevineHelper>;
  WidevineHelper();
  ~WidevineHelper();

  void Start();
  void Stop();
  void OnMessage(base::DictValue message);
  // The pipe closed, or the helper couldn't start.
  void OnEnded();

  int next_page_ = 1;
  std::map<int, raw_ptr<Page>> pages_;
  scoped_refptr<WidevineHelperChannel> channel_;
  base::OneShotTimer idle_;
  // Invalidated with each channel, so an old one is never heard.
  base::WeakPtrFactory<WidevineHelper> weak_factory_{this};
};

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_BROWSER_WIDEVINE_HELPER_WIN_H_
