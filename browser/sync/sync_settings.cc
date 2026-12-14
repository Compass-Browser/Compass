// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sync/sync_settings.h"

#include <algorithm>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/values.h"
#include "compass/components/sync/pref_names.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/sync/service/sync_user_settings.h"
#include "ui/base/l10n/l10n_util.h"

namespace compass::sync {

std::string_view SyncDataTypeName(SyncDataType type) {
  switch (type) {
    case SyncDataType::kPasswords:
      return "passwords";
    case SyncDataType::kHistory:
      return "history";
    case SyncDataType::kBookmarks:
      return "bookmarks";
    case SyncDataType::kAutofill:
      return "autofill";
    case SyncDataType::kExtensions:
      return "extensions";
    case SyncDataType::kSettings:
      return "settings";
    case SyncDataType::kReadingList:
      return "reading_list";
    case SyncDataType::kOpenTabs:
      return "open_tabs";
    case SyncDataType::kSpaces:
      return "spaces";
    case SyncDataType::kEasels:
      return "easels";
  }
  return "";
}

std::optional<SyncDataType> SyncDataTypeFromName(std::string_view name) {
  for (SyncDataType type : kAllSyncDataTypes) {
    if (SyncDataTypeName(type) == name) {
      return type;
    }
  }
  return std::nullopt;
}

std::optional<syncer::UserSelectableType> GetSelectableType(SyncDataType type) {
  switch (type) {
    case SyncDataType::kPasswords:
      return syncer::UserSelectableType::kPasswords;
    case SyncDataType::kHistory:
      return syncer::UserSelectableType::kHistory;
    case SyncDataType::kBookmarks:
      return syncer::UserSelectableType::kBookmarks;
    case SyncDataType::kAutofill:
      return syncer::UserSelectableType::kAutofill;
    case SyncDataType::kExtensions:
      return syncer::UserSelectableType::kExtensions;
    case SyncDataType::kSettings:
      return syncer::UserSelectableType::kPreferences;
    case SyncDataType::kReadingList:
      return syncer::UserSelectableType::kReadingList;
    case SyncDataType::kOpenTabs:
      return syncer::UserSelectableType::kTabs;
    case SyncDataType::kSpaces:
    case SyncDataType::kEasels:
      return std::nullopt;
  }
  return std::nullopt;
}

syncer::UserSelectableTypeSet GetUnwantedSelectableTypes() {
  // docs/design/sync.md, "What syncs" and "Types". WebAuthn
  // credentials ride with Passwords; their controller is left out instead
  // (patches/chrome-browser-sync-sync_service_factory.cc.patch).
  return {
      syncer::UserSelectableType::kApps,
      syncer::UserSelectableType::kPayments,
      syncer::UserSelectableType::kProductComparison,
      syncer::UserSelectableType::kSavedTabGroups,
      syncer::UserSelectableType::kThemes,
  };
}

void RegisterSyncSettingsPrefs(PrefRegistrySimple* registry) {
  registry->RegisterListPref(prefs::kDisabledTypes);
}

SyncDataTypeSet GetDisabledSyncDataTypes(const PrefService* prefs) {
  SyncDataTypeSet disabled;
  for (const base::Value& item : prefs->GetList(prefs::kDisabledTypes)) {
    if (const std::string* name = item.GetIfString()) {
      if (std::optional<SyncDataType> type = SyncDataTypeFromName(*name)) {
        disabled.insert(*type);
      }
    }
  }
  return disabled;
}

void SetSyncDataTypeEnabled(PrefService* prefs,
                            SyncDataType type,
                            bool enabled) {
  ScopedListPrefUpdate update(prefs, prefs::kDisabledTypes);
  base::ListValue& list = update.Get();
  const std::string name(SyncDataTypeName(type));
  list.EraseValue(base::Value(name));
  if (!enabled) {
    list.Append(name);
  }
}

SyncSwitchWatcher::SyncSwitchWatcher(
    PrefService* prefs,
    SyncDataType type,
    base::RepeatingCallback<void(bool)> callback)
    : prefs_(prefs), type_(type), callback_(std::move(callback)) {
  registrar_.Init(prefs);
  registrar_.Add(prefs::kDisabledTypes,
                 base::BindRepeating(&SyncSwitchWatcher::Update,
                                     base::Unretained(this)));
  Update();
}

SyncSwitchWatcher::~SyncSwitchWatcher() = default;

void SyncSwitchWatcher::Update() {
  const bool enabled = !GetDisabledSyncDataTypes(prefs_).contains(type_);
  if (enabled_ == enabled) {
    return;
  }
  enabled_ = enabled;
  callback_.Run(enabled);
}

syncer::UserSelectableTypeSet ComputeSelectedTypes(
    syncer::UserSelectableTypeSet registered,
    const SyncDataTypeSet& disabled) {
  syncer::UserSelectableTypeSet types = registered;
  types.RemoveAll(GetUnwantedSelectableTypes());
  for (SyncDataType type : disabled) {
    if (std::optional<syncer::UserSelectableType> selectable =
            GetSelectableType(type)) {
      types.Remove(*selectable);
    }
  }
  return types;
}

void HoldSelectableTypes(syncer::SyncUserSettings* settings) {
  settings->SetSelectedTypes(/*sync_everything=*/false,
                             syncer::UserSelectableTypeSet());
}

void SelectSelectableTypes(syncer::SyncUserSettings* settings,
                           const SyncDataTypeSet& disabled) {
  settings->SetSelectedTypes(
      /*sync_everything=*/false,
      ComputeSelectedTypes(settings->GetRegisteredSelectableTypes(), disabled));
}

std::string GetDeviceKind(syncer::DeviceInfo::OsType os,
                          syncer::DeviceInfo::FormFactor form_factor) {
  using FormFactor = syncer::DeviceInfo::FormFactor;
  using OsType = syncer::DeviceInfo::OsType;
  const bool tablet = form_factor == FormFactor::kTablet;
  const bool phone = form_factor == FormFactor::kPhone;
  switch (os) {
    case OsType::kMac:
      return "Mac";
    case OsType::kWindows:
      return "Windows PC";
    case OsType::kLinux:
      return "Linux computer";
    case OsType::kChromeOsAsh:
    case OsType::kChromeOsLacros:
      return "Chromebook";
    case OsType::kIOS:
      return tablet ? "iPad" : "iPhone";
    case OsType::kAndroid:
      return tablet ? "Android tablet" : "Android phone";
    case OsType::kFuchsia:
    case OsType::kUnknown:
      break;
  }
  if (phone) {
    return "Phone";
  }
  if (tablet) {
    return "Tablet";
  }
  return "Computer";
}

std::u16string GetSyncMenuLabel(const SyncStatus& status) {
  if (status.device_removed) {
    return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_DEVICE_REMOVED);
  }
  switch (status.limit) {
    case SyncLimit::kServerFull:
      return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_SERVER_FULL);
    case SyncLimit::kThrottled:
      return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_THROTTLED);
    case SyncLimit::kHistoryFull:
      if (status.state == SyncState::kOn) {
        return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_HISTORY_FULL);
      }
      break;
    case SyncLimit::kNone:
      break;
  }
  switch (status.state) {
    case SyncState::kOff:
      return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_OFF);
    case SyncState::kNeedsRestart:
      return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_NEEDS_RESTART);
    case SyncState::kStarting:
      return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_STARTING);
    case SyncState::kOn:
      return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_ON);
    case SyncState::kError:
      return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_ERROR);
    case SyncState::kLoginRequired:
      return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_LOGIN_REQUIRED);
  }
  return l10n_util::GetStringUTF16(IDS_COMPASS_SYNC_MENU_DEFAULT);
}

SyncLimit GetSyncLimit(bool throttled, bool server_full, bool history_full) {
  if (server_full) {
    return SyncLimit::kServerFull;
  }
  if (throttled) {
    return SyncLimit::kThrottled;
  }
  if (history_full) {
    return SyncLimit::kHistoryFull;
  }
  return SyncLimit::kNone;
}

void ApplySyncLimit(SyncLimit limit, SyncStatus& status) {
  if (status.state != SyncState::kOn || limit == SyncLimit::kNone) {
    return;
  }
  status.limit = limit;
  switch (limit) {
    case SyncLimit::kServerFull:
      status.state = SyncState::kError;
      status.message =
          l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_SERVER_FULL);
      return;
    case SyncLimit::kThrottled:
      status.state = SyncState::kError;
      status.message =
          l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_THROTTLED);
      return;
    case SyncLimit::kHistoryFull:
      status.message = base::StrCat(
          {status.message, status.message.empty() ? "" : " ",
           l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_HISTORY_FULL)});
      return;
    case SyncLimit::kNone:
      return;
  }
}

SyncStatus StartingStatus(StartingStep step, bool stuck) {
  SyncStatus status;
  status.state = SyncState::kStarting;
  switch (step) {
    case StartingStep::kReadingKey:
      status.message =
          l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STARTING_READING_KEY);
      break;
    case StartingStep::kConnecting:
      status.message =
          l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STARTING_CONNECTING);
      break;
    case StartingStep::kEncryption:
      status.message =
          l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STARTING_ENCRYPTION);
      break;
    case StartingStep::kConfiguring:
      status.message =
          l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STARTING_CONFIGURING);
      break;
  }
  if (stuck) {
    status.message = base::StrCat(
        {status.message, " ",
         l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STARTING_STUCK)});
    status.offer_restart = true;
  }
  return status;
}

void ApplyDeviceRemoved(SyncStatus& status) {
  status.state = SyncState::kError;
  status.limit = SyncLimit::kNone;
  status.device_removed = true;
  status.message =
      l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_DEVICE_REMOVED);
}

DeviceSignature GetDeviceSignature(const syncer::DeviceInfo& info) {
  DeviceSignature signature;
  signature.name = info.client_name();
  signature.os_type = static_cast<int>(info.os_type());
  signature.form_factor = static_cast<int>(info.form_factor());
  signature.manufacturer = info.manufacturer_name();
  signature.model = info.model_name();
  signature.hardware_class = info.full_hardware_class();
  return signature;
}

std::string FindSameDevice(const std::string& guid,
                           const std::vector<SignedDevice>& mine,
                           const std::vector<SignedDevice>& others) {
  const auto device = std::ranges::find(mine, guid, &SignedDevice::guid);
  if (device == mine.end() || device->signature.name.empty()) {
    return std::string();
  }
  auto alike = [&](const SignedDevice& other) {
    return other.signature == device->signature;
  };
  if (std::ranges::count_if(mine, alike) != 1) {
    return std::string();
  }
  const auto match = std::ranges::find_if(others, alike);
  if (match == others.end() ||
      std::ranges::count_if(others, alike) != 1) {
    return std::string();
  }
  return match->guid;
}

}  // namespace compass::sync
