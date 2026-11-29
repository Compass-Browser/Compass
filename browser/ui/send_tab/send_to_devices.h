// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_SEND_TAB_SEND_TO_DEVICES_H_
#define COMPASS_BROWSER_UI_SEND_TAB_SEND_TO_DEVICES_H_

#include <string>
#include <vector>

#include "components/send_tab_to_self/metrics_util.h"
#include "components/sync_device_info/remote_device_info.h"

class GURL;
class Profile;

namespace content {
class WebContents;
}  // namespace content

namespace send_tab_to_self {
class SendTabToSelfModel;
}  // namespace send_tab_to_self

namespace compass::send_to_devices {

// At most this many devices (as Chromium's page menu).
inline constexpr size_t kMaxTargets = 5;

// "Send to Your Devices" over Compass sync (docs/design/send-tab.md,
// "Desktop"): the devices |url| can go to, newest first, at most
// kMaxTargets, and none unless sync offers it (the chain is on and another
// device takes tabs). The sidebar's tab menu and site info's Share use it.
std::vector<syncer::RemoteDeviceInfo> GetTargets(Profile* profile,
                                                 const GURL& url);

// Sends |url| to |device|. |toast_contents| (may be null) shows the toast
// that says it went.
void Send(Profile* profile,
          const GURL& url,
          const std::u16string& title,
          const syncer::RemoteDeviceInfo& device,
          content::WebContents* toast_contents,
          send_tab_to_self::ShareEntryPoint entry_point);

// Uses |model| as if sync offered it, while set (tests). Null restores the
// profile's.
void SetModelForTesting(send_tab_to_self::SendTabToSelfModel* model);

}  // namespace compass::send_to_devices

#endif  // COMPASS_BROWSER_UI_SEND_TAB_SEND_TO_DEVICES_H_
