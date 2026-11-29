// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/send_tab/send_to_devices.h"

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sync/send_tab_to_self_sync_service_factory.h"
#include "chrome/browser/ui/send_tab_to_self/send_tab_to_self_util.h"
#include "components/send_tab_to_self/entry_point_display_reason.h"
#include "components/send_tab_to_self/page_context.h"
#include "components/send_tab_to_self/send_tab_to_self_entry.h"
#include "components/send_tab_to_self/send_tab_to_self_model.h"
#include "components/send_tab_to_self/send_tab_to_self_sync_service.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace compass::send_to_devices {

namespace {

send_tab_to_self::SendTabToSelfModel* g_model_for_testing = nullptr;

send_tab_to_self::SendTabToSelfModel* GetModel(Profile* profile) {
  if (g_model_for_testing) {
    return g_model_for_testing;
  }
  send_tab_to_self::SendTabToSelfSyncService* service =
      SendTabToSelfSyncServiceFactory::GetForProfile(profile);
  return service ? service->GetSendTabToSelfModel() : nullptr;
}

}  // namespace

std::vector<syncer::RemoteDeviceInfo> GetTargets(Profile* profile,
                                                 const GURL& url) {
  if (!send_tab_to_self::SendTabToSelfEntry::IsValidUrl(url)) {
    return {};
  }
  if (!g_model_for_testing) {
    // Sync must offer it: the chain is on and some other device takes tabs.
    send_tab_to_self::SendTabToSelfSyncService* service =
        SendTabToSelfSyncServiceFactory::GetForProfile(profile);
    if (!service ||
        service->GetEntryPointDisplayReason(url) !=
            send_tab_to_self::EntryPointDisplayReason::kOfferFeature) {
      return {};
    }
  }
  send_tab_to_self::SendTabToSelfModel* model = GetModel(profile);
  if (!model) {
    return {};
  }
  std::vector<syncer::RemoteDeviceInfo> devices =
      model->GetTargetDeviceInfoSortedList();
  if (devices.size() > kMaxTargets) {
    devices.resize(kMaxTargets);
  }
  return devices;
}

void Send(Profile* profile,
          const GURL& url,
          const std::u16string& title,
          const syncer::RemoteDeviceInfo& device,
          content::WebContents* toast_contents,
          send_tab_to_self::ShareEntryPoint entry_point) {
  send_tab_to_self::SendTabToSelfModel* model = GetModel(profile);
  if (!model) {
    return;
  }
  model->SendEntry(
      url, base::UTF16ToUTF8(title), device.cache_guid,
      send_tab_to_self::PageContext(), send_tab_to_self::NavigationHistory(),
      base::BindOnce(&send_tab_to_self::OnSendTabToDeviceComplete,
                     toast_contents ? toast_contents->GetWeakPtr()
                                    : base::WeakPtr<content::WebContents>(),
                     device.device_name, device.form_factor),
      entry_point);
}

void SetModelForTesting(send_tab_to_self::SendTabToSelfModel* model) {
  g_model_for_testing = model;
}

}  // namespace compass::send_to_devices
