// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sync/compass_sync_service.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "base/base64.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/time_formatting.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/power_monitor/power_monitor.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/lifetime/application_lifetime.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/sync/device_info_sync_service_factory.h"
#include "chrome/common/chrome_constants.h"
#include "compass/browser/rooms/room_service.h"
#include "compass/browser/sync/compass_profile_creator.h"
#include "compass/components/sync/local_sync_folder.h"
#include "compass/browser/sync/compass_spaces_sync.h"
#include "compass/browser/sync/compass_sync_service_factory.h"
#include "compass/browser/sync/sync_settings.h"
#include "compass/browser/sync/cloudflare_sign_in.h"
#include "ui/base/resource/resource_bundle.h"
// The sync server's script, in a pak that ships here: the sidebar's on the
// desktop, chrome://easel's on Android (resources/easel/BUILD.gn).
#if BUILDFLAG(IS_ANDROID)
#include "compass/grit/compass_easel_resources_map.h"  // nogncheck
#else
#include "compass/grit/compass_sidebar_resources_map.h"  // nogncheck
#endif
#include "compass/components/sync/compass_sync_notifier.h"
#include "compass/components/sync/login_client.h"
#if BUILDFLAG(IS_ANDROID)
#include "chrome/browser/gcm/gcm_profile_service_factory.h"  // nogncheck
#include "chrome/browser/gcm/instance_id/instance_id_profile_service_factory.h"  // nogncheck
#include "compass/browser/sync/compass_push_android.h"
#include "components/gcm_driver/gcm_profile_service.h"
#include "components/gcm_driver/instance_id/instance_id_profile_service.h"
#else
#include "chrome/browser/profiles/delete_profile_helper.h"
#include "chrome/browser/profiles/profile_metrics.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "url/origin.h"
#endif
#include "compass/components/sync/pairing_network_transport.h"
#include "compass/components/sync/pref_names.h"
#include "compass/components/sync/sync_credentials.h"
#include "compass/components/sync/sync_hooks.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/signin/public/base/gaia_id_hash.h"
#include "components/sync/base/data_type.h"
#include "components/sync/base/passphrase_enums.h"
#include "components/sync/base/pref_names.h"
#include "components/sync/base/user_selectable_type.h"
#include "components/sync/engine/cycle/model_neutral_state.h"
#include "components/sync/engine/cycle/sync_cycle_snapshot.h"
#include "components/sync/engine/sync_status.h"
#include "components/sync/service/glue/sync_transport_data_prefs.h"
#include "components/sync/service/sync_service.h"
#include "components/sync/service/sync_token_status.h"
#include "components/sync/service/sync_user_settings.h"
#include "components/sync_device_info/device_info.h"
#include "components/sync_device_info/device_info_sync_service.h"
#include "components/sync_device_info/local_device_info_provider.h"
#include "components/sync_device_info/local_device_info_util.h"
#include "content/public/browser/network_service_instance.h"
#include "content/public/browser/storage_partition.h"
#include "google_apis/gaia/gaia_id.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "ui/base/l10n/l10n_util.h"

namespace compass::sync {
namespace {

// What the sync page says when this device's other profiles need matching
// with the chain's, naming the device Compass runs on.
#if BUILDFLAG(IS_MAC)
constexpr int kMapProfilesStatus = IDS_COMPASS_SYNC_STATUS_MAP_PROFILES_MAC;
constexpr int kMapProfilesPairing = IDS_COMPASS_SYNC_PAIRING_MAP_PROFILES_MAC;
#else
constexpr int kMapProfilesStatus = IDS_COMPASS_SYNC_STATUS_MAP_PROFILES;
constexpr int kMapProfilesPairing = IDS_COMPASS_SYNC_PAIRING_MAP_PROFILES;
#endif

// Focus and wake ask the server for changes at most this often.
constexpr base::TimeDelta kMinRefreshInterval = base::Seconds(10);
// Linking a profile account again after the server refused it.
constexpr base::TimeDelta kMinLinkInterval = base::Minutes(1);
constexpr base::TimeDelta kLinkRetry = base::Minutes(5);

// How often the server's quota status is asked for (slice 7): normally, and
// while commits fail or a limit is in the way.
constexpr base::TimeDelta kQuotaCheckInterval = base::Minutes(30);
constexpr base::TimeDelta kQuotaRecheckInterval = base::Minutes(1);

// The chain's sign-in state is asked again at most this often when the
// engine or the notifier is refused (Company sign-in).
constexpr base::TimeDelta kLoginCheckInterval = base::Seconds(30);

// The types Compass never syncs are GetUnwantedSelectableTypes()
// (sync_settings.h). History (kHistory: HISTORY and
// HISTORY_DELETE_DIRECTIVES) is wanted and selected like the rest; it runs
// under local sync, encrypted (sync.md, "History").
// Its USER_EVENTS and JOURNEY stay off: local sync leaves them out.

std::string HostResultMessage(PairingHost::Result result) {
  switch (result) {
    case PairingHost::Result::kAdded:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_PAIRING_ADDED);
    case PairingHost::Result::kDenied:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_PAIRING_DENIED);
    case PairingHost::Result::kWrongCode:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_PAIRING_WRONG_CODE);
    case PairingHost::Result::kCanceled:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_PAIRING_CANCELED);
    case PairingHost::Result::kExpired:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_PAIRING_EXPIRED);
    case PairingHost::Result::kRateLimited:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_PAIRING_RATE_LIMITED);
    case PairingHost::Result::kFailed:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SERVER_UNREACHABLE);
  }
  return std::string();
}

std::string JoinResultMessage(PairingJoiner::Result result) {
  switch (result) {
    case PairingJoiner::Result::kJoined:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_JOIN_JOINED);
    case PairingJoiner::Result::kDenied:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_JOIN_DENIED);
    case PairingJoiner::Result::kBadCode:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_JOIN_BAD_CODE);
    case PairingJoiner::Result::kNoSuchCode:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_JOIN_NO_SUCH_CODE);
    case PairingJoiner::Result::kCodeUsed:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_JOIN_CODE_USED);
    case PairingJoiner::Result::kWrongCode:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_JOIN_WRONG_CODE);
    case PairingJoiner::Result::kCanceled:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_JOIN_CANCELED);
    case PairingJoiner::Result::kClosed:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_JOIN_CLOSED);
    case PairingJoiner::Result::kExpired:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_JOIN_EXPIRED);
    case PairingJoiner::Result::kRateLimited:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_JOIN_RATE_LIMITED);
    case PairingJoiner::Result::kFailed:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SERVER_UNREACHABLE);
  }
  return std::string();
}

ProfileManager* GetProfileManager() {
  return g_browser_process ? g_browser_process->profile_manager() : nullptr;
}

ProfileAttributesEntry* GetAttributes(const Profile* profile) {
  ProfileManager* profile_manager = GetProfileManager();
  return profile_manager ? profile_manager->GetProfileAttributesStorage()
                               .GetProfileAttributesWithPath(
                                   profile->GetOriginalProfile()->GetPath())
                         : nullptr;
}

int GetAvatarIndex(const Profile* profile) {
  ProfileAttributesEntry* entry = GetAttributes(profile);
  return entry ? static_cast<int>(entry->GetAvatarIconIndex()) : -1;
}

// Loaded profiles that can have spaces (not off the record, guest or
// system).
std::vector<Profile*> GetListableProfiles() {
  std::vector<Profile*> profiles;
  if (ProfileManager* profile_manager = GetProfileManager()) {
    for (Profile* profile : profile_manager->GetLoadedProfiles()) {
      if (SpaceDirectory::IsListable(profile)) {
        profiles.push_back(profile);
      }
    }
  }
  return profiles;
}

// The loaded profile with directory name |id|.
Profile* FindLoadedProfile(const std::string& id) {
  for (Profile* profile : GetListableProfiles()) {
    if (profile->GetPath().BaseName().AsUTF8Unsafe() == id) {
      return profile;
    }
  }
  return nullptr;
}

// Fills in the sync prefs of |dirs| that aren't loaded, from their
// Preferences files under |user_data_dir|, and adds the directories with a
// Preferences file that Local State doesn't have (|dirs| are those it has),
// as unregistered. Blocking.
std::vector<ProfileDir> ReadProfileDirs(const base::FilePath& user_data_dir,
                                        std::vector<ProfileDir> dirs) {
  std::set<std::string> known;
  for (const ProfileDir& dir : dirs) {
    known.insert(dir.id);
  }
  base::FileEnumerator subdirs(user_data_dir, /*recursive=*/false,
                               base::FileEnumerator::DIRECTORIES);
  for (base::FilePath path = subdirs.Next(); !path.empty();
       path = subdirs.Next()) {
    const std::string id = path.BaseName().AsUTF8Unsafe();
    if (!known.contains(id) &&
        base::PathExists(path.Append(chrome::kPreferencesFilename))) {
      ProfileDir dir;
      dir.id = id;
      dir.registered = false;
      dirs.push_back(std::move(dir));
    }
  }
  for (ProfileDir& dir : dirs) {
    if (dir.loaded) {
      continue;
    }
    std::string json;
    if (!base::ReadFileToStringWithMaxSize(
            user_data_dir.Append(base::FilePath::FromUTF8Unsafe(dir.id))
                .Append(chrome::kPreferencesFilename),
            &json, 64 * 1024 * 1024)) {
      continue;
    }
    std::optional<base::DictValue> preferences = base::JSONReader::ReadDict(
        json, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
    if (!preferences) {
      continue;
    }
    auto get = [&preferences](const char* path) {
      const std::string* value = preferences->FindStringByDottedPath(path);
      return value ? *value : std::string();
    };
    dir.uuid = get(prefs::kProfileUuid);
    dir.seed = get(prefs::kSeed);
    dir.server_url = get(prefs::kServerUrl);
    dir.account = preferences->FindBoolByDottedPath(prefs::kProfileAccount)
                      .value_or(false);
  }
  return dirs;
}

ChainProfile ToChainProfile(const sync_pb::CompassProfile& entity) {
  ChainProfile profile;
  profile.uuid = entity.uuid();
  profile.name = entity.name();
  profile.avatar_index = entity.avatar() > 0 ? entity.avatar() - 1 : -1;
  profile.home = entity.home();
  profile.removed = entity.removed() && !entity.home();
  return profile;
}

}  // namespace

CompassSyncService::PendingJoin::PendingJoin() = default;
CompassSyncService::PendingJoin::PendingJoin(PendingJoin&&) = default;
CompassSyncService::PendingJoin& CompassSyncService::PendingJoin::operator=(
    PendingJoin&&) = default;
CompassSyncService::PendingJoin::~PendingJoin() = default;

CompassSyncService::CompassSyncService(
    Profile *profile, syncer::SyncService *sync_service,
    os_crypt_async::OSCryptAsync *os_crypt_async)
    : profile_(profile), prefs_(profile->GetPrefs()),
      local_state_(g_browser_process ? g_browser_process->local_state()
                                     : nullptr),
      sync_service_(sync_service),
      device_info_(sync_service
                       ? DeviceInfoSyncServiceFactory::GetForProfile(profile)
                       : nullptr),
      os_crypt_async_(os_crypt_async),
      credentials_(SyncCredentials::ForPrefs(profile->GetPrefs())) {
  MigrateSwitches();
  if (local_state_) {
    switches_registrar_.Init(local_state_);
    switches_registrar_.Add(
        prefs::kDisabledTypes,
        base::BindRepeating(&CompassSyncService::OnSwitchesChanged,
                            base::Unretained(this)));
  }
  if (sync_service_) {
    sync_observation_.Observe(sync_service_);
  }
  if (device_info_ && device_info_->GetDeviceInfoTracker()) {
    device_info_observation_.Observe(device_info_->GetDeviceInfoTracker());
  }
#if BUILDFLAG(IS_ANDROID)
  app_status_listener_ = base::android::ApplicationStatusListener::New(
      base::BindRepeating(
          [](base::WeakPtr<CompassSyncService> self,
             base::android::ApplicationState state) {
            if (self &&
                state == base::android::APPLICATION_STATE_HAS_RUNNING_ACTIVITIES) {
              self->TriggerRefresh();
            }
          },
          weak_factory_.GetWeakPtr()));
#else
  if (ProfileBrowserCollection* browsers =
          ProfileBrowserCollection::GetForProfile(profile)) {
    browser_observation_.Observe(browsers);
  }
#endif
  if (base::PowerMonitor* power = base::PowerMonitor::GetInstance()) {
    power->AddPowerSuspendObserver(this);
    observing_power_ = true;
  }
  // Removed in an earlier run: nothing is asked of the server.
  if (prefs_->GetBoolean(prefs::kDeviceRemoved)) {
    credentials_->SetDeviceRemoved();
  }
  // The server refusing this account (401) shows on the page, and a
  // profile account links itself again (sync.md, "Profiles").
  credentials_->SetRefusedCallback(base::BindRepeating(
      &CompassSyncService::OnRefusedChanged, weak_factory_.GetWeakPtr()));
  // A stable sync UUID, made once (slice 5).
  if (prefs_->GetString(prefs::kProfileUuid).empty()) {
    prefs_->SetString(prefs::kProfileUuid,
                      base::Uuid::GenerateRandomV4().AsLowercaseString());
  }
  if (SpaceDirectory* directory = SpaceDirectory::Get()) {
    directory->AddObserver(&directory_observer_);
    observing_directory_ = true;
  }
  if (ProfileManager* profile_manager = GetProfileManager()) {
    attributes_observation_.Observe(
        &profile_manager->GetProfileAttributesStorage());
  }
  if (IsChainRunning()) {
    // No data type is selected, so nothing is committed, until the
    // passphrase is in place (UpdatePassphrase()). Nigori still configures,
    // which is how the passphrase state becomes known. (A setup-in-progress
    // handle would hold Nigori back too, and the two would wait on each
    // other.)
    HoldTypes();
    LoadSeed();
  }
}

CompassSyncService::~CompassSyncService() = default;

// static
void CompassSyncService::RegisterProfilePrefs(
    user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterStringPref(prefs::kServerUrl, std::string());
  registry->RegisterStringPref(prefs::kSeed, std::string());
  registry->RegisterStringPref(prefs::kProfileUuid, std::string());
  registry->RegisterStringPref(prefs::kAccountLinkedServer, std::string());
  registry->RegisterBooleanPref(prefs::kProfileAccount, false);
  registry->RegisterBooleanPref(prefs::kProfilesPending, false);
  registry->RegisterDictionaryPref(prefs::kProfileDirs);
  registry->RegisterListPref(prefs::kProfilesRemoved);
  registry->RegisterListPref(prefs::kProfilesRetired);
  registry->RegisterBooleanPref(prefs::kResetPending, false);
  registry->RegisterBooleanPref(prefs::kDeviceRemoved, false);
  registry->RegisterListPref(prefs::kLoginLinksPending);
  registry->RegisterDictionaryPref(prefs::kCloudflare);
  // Only to read a profile's own switches from before they were the
  // device's (MigrateSwitches()).
  RegisterSyncSettingsPrefs(registry);
}

void CompassSyncService::Shutdown() {
  switches_registrar_.RemoveAll();
  starting_timer_.Stop();
  link_retry_timer_.Stop();
  account_linker_.reset();
  credentials_->SetRefusedCallback(base::RepeatingClosure());
  notifier_.reset();
#if BUILDFLAG(IS_ANDROID)
  push_.reset();
#endif
  quota_fetcher_.reset();
  device_remover_.reset();
  login_.reset();
  login_client_.reset();
  setup_client_.reset();
  deployer_.reset();
  cloudflare_sign_in_.reset();
  reset_linker_.reset();
  access_client_.reset();
  invite_client_.reset();
  oneshot_clients_.clear();
  host_.reset();
  joiner_.reset();
  missing_profiles_.reset();
  profile_creator_.reset();
  space_profiles_.clear();
  attributes_observation_.Reset();
  // The directory goes with the profile manager, maybe first.
  if (SpaceDirectory* directory = SpaceDirectory::GetIfExists();
      directory && observing_directory_) {
    directory->RemoveObserver(&directory_observer_);
  }
  observing_directory_ = false;
  setup_handle_.reset();
  sync_observation_.Reset();
  device_info_observation_.Reset();
  device_info_ = nullptr;
#if !BUILDFLAG(IS_ANDROID)
  browser_observation_.Reset();
#else
  app_status_listener_.reset();
#endif
  if (observing_power_) {
    base::PowerMonitor::GetInstance()->RemovePowerSuspendObserver(this);
    observing_power_ = false;
  }
  sync_service_ = nullptr;
  SyncCredentials::Forget(prefs_);
}

bool CompassSyncService::HasSeed() const {
  return !prefs_->GetString(prefs::kSeed).empty();
}

GURL CompassSyncService::GetServerUrl() const {
  // With --sync-url, the sync service's URL is it.
  return compass::sync::GetServerUrl(
      prefs_,
      sync_service_ ? sync_service_->GetSyncServiceUrlForDebugging() : GURL());
}

bool CompassSyncService::AreDataTypesReleased() const {
  return AreTypesSelected() && !GetDisabledSyncDataTypes(switches_prefs())
                                    .contains(SyncDataType::kSpaces);
}

bool CompassSyncService::AreTypesSelected() const {
  return IsChainRunning() && seed_ && !types_held_ && !setup_handle_;
}

bool CompassSyncService::IsChainRunning() const {
  // As compass::sync::IsChainEnabled(), which picks the engine.
  return sync_service_ && sync_service_->IsLocalSyncEnabled() && HasSeed() &&
         GetServerUrl().is_valid() && !left_ && !reset_;
}

// Status ----------------------------------------------------------------------

void CompassSyncService::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void CompassSyncService::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

SyncStatus CompassSyncService::GetStatus() const {
  SyncStatus status;
  status.server_url = prefs_->GetString(prefs::kServerUrl);
  status.server_setup = server_setup_;
  status.cloudflare_sign_in = !!cloudflare_sign_in_;
  // Company sign-in. A profile account's sign-in runs in its home profile.
  const CompassSyncService* home = IsProfileAccount() ? FindHome() : nullptr;
  const LoginFlow* flow =
      login_ ? login_.get() : (home ? home->login_.get() : nullptr);
  if (server_login_ && server_login_->login) {
    status.login.server_requires = true;
    status.login.provider_name = server_login_->name;
  }
  if (account_ && !account_->login_required && account_->user) {
    status.login.user_name = account_->user->name;
    status.login.user_email = account_->user->email;
  }
  if (flow) {
    status.login.in_progress = true;
    status.login.user_code = flow->request.user_code;
    status.login.url = flow->started ? flow->request.url.spec() : std::string();
  }
  const std::string finish_in_tab =
      flow && flow->started
          ? l10n_util::GetStringFUTF8(
                IDS_COMPASS_SYNC_LOGIN_FINISH_IN_TAB,
                base::UTF8ToUTF16(flow->request.user_code))
          : l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_LOGIN_STARTING);
  if (left_) {
    status.state = SyncState::kNeedsRestart;
    status.message = l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_LEFT);
    return status;
  }
  if (reset_) {
    status.state = SyncState::kNeedsRestart;
    status.message = l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_RESET);
    return status;
  }
  if (!HasSeed()) {
    status.state = SyncState::kOff;
    if (flow) {
      // Starting or joining a chain on a server that asks for sign-in.
      status.message = base::StrCat(
          {status.login.provider_name.empty()
               ? l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_LOGIN_REQUIRED)
               : l10n_util::GetStringFUTF8(
                     IDS_COMPASS_SYNC_LOGIN_REQUIRED_WITH,
                     base::UTF8ToUTF16(status.login.provider_name)),
           " ", finish_in_tab});
    }
    return status;
  }
  if (!sync_service_) {
    status.state = SyncState::kError;
    status.message =
        l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_OFF_FOR_PROFILE);
    return status;
  }
  if (!sync_service_->IsLocalSyncEnabled()) {
    status.state = SyncState::kNeedsRestart;
    status.message =
        l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_RESTART_TO_START);
    return status;
  }
  if (IsDeviceRemoved()) {
    ApplyDeviceRemoved(status);
    return status;
  }
  if (credentials_->IsRefused() && !(account_ && account_->login_required)) {
    // A 401: a private server that doesn't list this account. A profile
    // account links itself (LinkAccount()), which lets it in when the
    // chain's own is listed. (A server that asks the chain to sign in
    // refuses it too: kLoginRequired below says so instead.)
    status.state = SyncState::kError;
    status.message =
        IsProfileAccount()
            ? l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_PROFILE_REFUSED)
            : l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_CHAIN_REFUSED);
    return status;
  }
  if (seed_unreadable_) {
    status.state = SyncState::kError;
    status.message =
        l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_KEY_UNREADABLE);
    return status;
  }
  if (passphrase_rejected_) {
    status.state = SyncState::kError;
    status.message =
        l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_PASSPHRASE_REJECTED);
    return status;
  }
  if (sync_service_->HasUnrecoverableError()) {
    status.state = SyncState::kError;
    status.message = l10n_util::GetStringFUTF8(
        IDS_COMPASS_SYNC_STATUS_STOPPED,
        base::UTF8ToUTF16(
            sync_service_->GetUnrecoverableErrorMessageForDebugging()));
    return status;
  }
  if (account_ && account_->login_required && seed_ && IsChainRunning()) {
    // The server refuses the chain until it signs in.
    status.state = SyncState::kLoginRequired;
    status.message =
        flow ? finish_in_tab
             : base::StrCat({login_error_.empty()
                                 ? std::string()
                                 : base::StrCat({login_error_, " "}),
                             SignInToSyncPhrase()});
    return status;
  }
  const syncer::SyncTokenStatus token =
      sync_service_->GetSyncTokenStatusForDebugging();
  if (token.connection_status == syncer::CONNECTION_SERVER_ERROR ||
      token.connection_status == syncer::CONNECTION_AUTH_ERROR) {
    status.state = SyncState::kError;
    status.message = l10n_util::GetStringFUTF8(
        token.connection_status == syncer::CONNECTION_AUTH_ERROR
            ? IDS_COMPASS_SYNC_STATUS_KEY_REFUSED_AT
            : IDS_COMPASS_SYNC_STATUS_UNREACHABLE_AT,
        base::TimeFormatShortDateAndTime(token.connection_status_update_time));
    return status;
  }
  if (!seed_ || types_held_ || setup_handle_ ||
      sync_service_->GetTransportState() !=
          syncer::SyncService::TransportState::ACTIVE) {
    // Which step it waits on, and whether that has taken too long (the
    // page then offers a restart).
    const StartingStep step = GetStartingStep();
    const bool stuck =
        starting_step_ == step &&
        base::TimeTicks::Now() - starting_since_ >= kStartingStuckAfter;
    SyncStatus starting = StartingStatus(step, stuck);
    starting.server_url = status.server_url;
    return starting;
  }
  status.state = SyncState::kOn;
  if (GetProfileMapping().needed) {
    status.message = l10n_util::GetStringUTF8(kMapProfilesStatus);
    return status;
  }
  const base::Time last = sync_service_->GetLastSyncedTimeForDebugging();
  status.message =
      last.is_null()
          ? l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_STATUS_SYNCING)
          : l10n_util::GetStringFUTF8(IDS_COMPASS_SYNC_STATUS_LAST_SYNCED,
                                      base::TimeFormatShortDateAndTime(last));
  // Slice 7: a server limit in the way turns this into its message.
  ApplySyncLimit(GetLimit(), status);
  return status;
}

StartingStep CompassSyncService::GetStartingStep() const {
  if (!seed_) {
    return StartingStep::kReadingKey;
  }
  switch (sync_service_->GetTransportState()) {
    case syncer::SyncService::TransportState::DISABLED:
    case syncer::SyncService::TransportState::PAUSED:
    case syncer::SyncService::TransportState::START_DEFERRED:
    case syncer::SyncService::TransportState::INITIALIZING:
      return StartingStep::kConnecting;
    case syncer::SyncService::TransportState::PENDING_DESIRED_CONFIGURATION:
    case syncer::SyncService::TransportState::CONFIGURING:
    case syncer::SyncService::TransportState::ACTIVE:
      break;
  }
  return types_held_ ? StartingStep::kEncryption : StartingStep::kConfiguring;
}

void CompassSyncService::TrackStartingStep() {
  std::optional<StartingStep> step;
  if (GetStatus().state == SyncState::kStarting) {
    step = GetStartingStep();
  }
  if (step == starting_step_) {
    return;
  }
  starting_step_ = step;
  starting_timer_.Stop();
  if (!step) {
    return;
  }
  starting_since_ = base::TimeTicks::Now();
  // Once it has taken that long, the page hears of it (StartingStatus()).
  starting_timer_.Start(FROM_HERE, kStartingStuckAfter,
                        base::BindOnce(&CompassSyncService::NotifyObservers,
                                       weak_factory_.GetWeakPtr()));
}

PairingStatus CompassSyncService::GetPairingStatus() const {
  return pairing_;
}

void CompassSyncService::NotifyObservers() {
  TrackStartingStep();
  if (VLOG_IS_ON(1)) {
    // For the end-to-end helpers (tools/sync_e2e/README.md), which
    // run with --vmodule=compass_sync_service=1.
    const SyncStatus status = GetStatus();
    std::string line = base::StrCat(
        {"state=", base::NumberToString(static_cast<int>(status.state)), " ",
         status.message,
         " pairing=", base::NumberToString(static_cast<int>(pairing_.step)),
         " ", pairing_.message});
    if (sync_service_) {
      const std::optional<syncer::PassphraseType> type =
          sync_service_->GetUserSettings()->GetPassphraseType();
      base::StrAppend(
          &line,
          {" local_sync=", sync_service_->IsLocalSyncEnabled() ? "1" : "0",
           " transport=",
           base::NumberToString(
               static_cast<int>(sync_service_->GetTransportState())),
           " passphrase_type=",
           type ? base::NumberToString(static_cast<int>(*type)) : "none",
           " passphrase_required=",
           sync_service_->GetUserSettings()->IsPassphraseRequired() ? "1" : "0",
           " types_held=", types_held_ ? "1" : "0",
           // Which profile: each has its own account (slice 5).
           " profile=", profile_->GetPath().BaseName().AsUTF8Unsafe(),
           "\n  active: ",
           syncer::DataTypeSetToDebugString(
               sync_service_->GetActiveDataTypes())});
    }
    if (line != last_logged_) {
      last_logged_ = line;
      VLOG(1) << "[compass-sync] " << line;
    }
  }
  for (Observer& observer : observers_) {
    observer.OnSyncControllerChanged();
  }
}

// Turning sync on and off
// ------------------------------------------------------

void CompassSyncService::StartNewChain(const std::string& server_url,
                                       StartCallback callback) {
  if (HasSeed() || left_) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_ALREADY_RESTART),
        {});
    return;
  }
  const GURL url = ParseServerUrl(server_url);
  if (!url.is_valid()) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_BAD_URL), {});
    return;
  }
  if (login_ || setup_client_ || deployer_ || invite_client_) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_IN_PROGRESS),
        {});
    return;
  }
  StartNewChainWithSeed(url, GenerateSeed(), std::move(callback));
}

void CompassSyncService::StartNewChainWithSeed(const GURL& url,
                                               const Seed& seed,
                                               StartCallback callback) {
  // On a server that asks for sign-in, the new chain signs in first: it's
  // saved, and syncs after the restart, only once it has (sync.md, "Company
  // sign-in (OIDC)", "Client").
  CheckServerLogin(
      url, seed,
      base::BindOnce(
          [](base::WeakPtr<CompassSyncService> self, GURL url, Seed seed,
             StartCallback callback, bool needed) {
            if (!self) {
              return;
            }
            DoneCallback save = base::BindOnce(
                [](base::WeakPtr<CompassSyncService> self, GURL url, Seed seed,
                   StartCallback callback, bool ok, std::string error) {
                  if (!self) {
                    return;
                  }
                  if (!ok || self->HasSeed()) {
                    std::move(callback).Run(
                        false,
                        ok ? l10n_util::GetStringUTF8(
                                 IDS_COMPASS_SYNC_SETUP_ALREADY)
                           : error,
                        {});
                    return;
                  }
                  // This profile is the home; the switcher's other profiles
                  // join the chain as its other profiles, with their own
                  // accounts.
                  ProfileMapping mapping;
                  for (const LocalProfile& local :
                       self->GetOtherLocalProfiles()) {
                    mapping.push_back({local.id, std::string()});
                  }
                  self->FinishJoin(
                      url, seed, /*chain=*/{}, std::move(mapping),
                      /*profiles_pending=*/false,
                      base::BindOnce(
                          [](StartCallback callback,
                             std::vector<std::string> words, bool ok,
                             std::string error) {
                            std::move(callback).Run(
                                ok, std::move(error),
                                ok ? std::move(words)
                                   : std::vector<std::string>());
                          },
                          std::move(callback), SeedToRecoveryWords(seed)));
                },
                self, url, seed, std::move(callback));
            if (!needed) {
              std::move(save).Run(true, std::string());
              return;
            }
            self->RunLogin(std::move(self->setup_client_), std::move(save));
          },
          weak_factory_.GetWeakPtr(), url, seed, std::move(callback)));
}

void CompassSyncService::JoinWithRecoveryCode(const std::string& server_url,
                                              const std::string& words,
                                              DoneCallback callback) {
  if (HasSeed() || left_) {
    std::move(callback).Run(false, l10n_util::GetStringUTF8(
                                       IDS_COMPASS_SYNC_SETUP_ALREADY_RESTART));
    return;
  }
  const GURL url = ParseServerUrl(server_url);
  if (!url.is_valid()) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_BAD_URL));
    return;
  }
  std::optional<Seed> seed = RecoveryCodeToSeed(words);
  if (!seed) {
    std::move(callback).Run(
        false,
        l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_BAD_RECOVERY_CODE));
    return;
  }
  if (login_ || setup_client_ || deployer_ || invite_client_) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_IN_PROGRESS));
    return;
  }
  // As StartNewChain(): a chain the server wants signed in (no device of it
  // has) signs in before it's saved.
  CheckServerLogin(
      url, *seed,
      base::BindOnce(
          [](base::WeakPtr<CompassSyncService> self, GURL url, Seed seed,
             DoneCallback callback, bool needed) {
            if (!self) {
              return;
            }
            DoneCallback save = base::BindOnce(
                [](base::WeakPtr<CompassSyncService> self, GURL url, Seed seed,
                   DoneCallback callback, bool ok, std::string error) {
                  if (!self) {
                    return;
                  }
                  if (!ok || self->HasSeed()) {
                    std::move(callback).Run(
                        false, ok ? l10n_util::GetStringUTF8(
                                        IDS_COMPASS_SYNC_SETUP_ALREADY)
                                  : error);
                    return;
                  }
                  // The chain's profiles aren't known before the first
                  // sync: this profile is the home, and the others, if any,
                  // are mapped once the list has come.
                  self->FinishJoin(
                      url, seed, /*chain=*/{}, /*mapping=*/{},
                      /*profiles_pending=*/
                      !self->GetOtherLocalProfiles().empty(),
                      std::move(callback));
                },
                self, url, seed, std::move(callback));
            if (!needed) {
              std::move(save).Run(true, std::string());
              return;
            }
            self->RunLogin(std::move(self->setup_client_), std::move(save));
          },
          weak_factory_.GetWeakPtr(), url, *seed, std::move(callback)));
}

void CompassSyncService::SaveChain(const GURL& server_url,
                                   const Seed& seed,
                                   DoneCallback callback) {
  os_crypt_async_->GetInstance(base::BindOnce(
      &CompassSyncService::OnEncryptorForSave, weak_factory_.GetWeakPtr(),
      server_url, seed, std::move(callback)));
}

void CompassSyncService::OnEncryptorForSave(
    const GURL& server_url,
    const Seed& seed,
    DoneCallback callback,
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  std::optional<std::vector<uint8_t>> encrypted =
      encryptor
          ? encryptor->EncryptString(std::string(seed.begin(), seed.end()))
          : std::nullopt;
  if (!encrypted) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_KEY_NOT_STORED));
    return;
  }
  prefs_->SetString(prefs::kServerUrl, server_url.spec());
  prefs_->SetString(prefs::kSeed, base::Base64Encode(*encrypted));
  // Route 2: the engine runs as local sync, pointed at the server. Chromium
  // reads this when the profile loads.
  prefs_->SetBoolean(syncer::prefs::kEnableLocalSyncBackend, true);
  if (prefs_->GetFilePath(syncer::prefs::kLocalSyncBackendDir).empty()) {
    prefs_->SetFilePath(syncer::prefs::kLocalSyncBackendDir,
                        LocalSyncBackendFolder(profile_->GetPath()));
  }
  prefs_->CommitPendingWrite();
  // A chain joined after leaving in the same run still needs the restart.
  std::move(callback).Run(true, std::string());
  NotifyObservers();
}

void CompassSyncService::Leave() {
  // The whole device leaves: every profile in the chain. Company sign-in
  // isn't signed out: it's the chain's, and the other devices sync with it.
  for (Profile* profile : GetListableProfiles()) {
    CompassSyncService* other =
        CompassSyncServiceFactory::GetForProfileIfExists(profile);
    if (other && other != this && other->HasSeed()) {
      other->LeaveProfile();
    }
  }
  LeaveProfile();
}

void CompassSyncService::LeaveProfile() {
  CancelPairing();
  CancelLogin();
  login_error_.clear();
  account_.reset();
  prefs_->ClearPref(prefs::kLoginLinksPending);
  prefs_->ClearPref(prefs::kSeed);
  prefs_->ClearPref(prefs::kResetPending);
  prefs_->ClearPref(prefs::kProfileAccount);
  prefs_->ClearPref(prefs::kProfilesPending);
  prefs_->ClearPref(prefs::kProfileDirs);
  prefs_->ClearPref(prefs::kProfilesRemoved);
  prefs_->ClearPref(prefs::kProfilesRetired);
  prefs_->ClearPref(prefs::kDeviceRemoved);
  prefs_->ClearPref(prefs::kAccountLinkedServer);
  // This device joins again as a new device, with a new cache GUID: the
  // server refuses this one if the device was removed (sync.md, "Removing a
  // device"). Signing out (the next launch, without local sync) keeps the
  // transport data, so it's cleared here; with no cache GUID the engine
  // makes a new one and drops every type's metadata (as ForgetOldChain()).
  syncer::SyncTransportDataPrefs(prefs_,
                                 signin::GaiaIdHash::FromGaiaId(GaiaId()))
      .ClearForCurrentAccount();
  device_remover_.reset();
  removed_guids_.clear();
  missing_profiles_.reset();
  profile_creator_.reset();
  chain_profiles_.clear();
  removed_profiles_.clear();
  chain_profiles_known_ = false;
  prefs_->SetBoolean(syncer::prefs::kEnableLocalSyncBackend, false);
  prefs_->CommitPendingWrite();
#if BUILDFLAG(IS_ANDROID)
  // While the chain's credentials can still sign the request.
  if (push_) {
    push_->Unregister();
  }
#endif
  credentials_->Clear();
  seed_.reset();
  // Keeps the data types from configuring again; requests already fail
  // without the key. The next launch runs the sync service without local
  // sync, which clears sync's metadata (not the data) as signed out.
  if (sync_service_ && sync_service_->IsLocalSyncEnabled() && !setup_handle_) {
    setup_handle_ = sync_service_->GetSetupInProgressHandle();
  }
  left_ = true;
  UpdateNotifier();
  if (sync_service_) {
    sync_service_->DataTypePreconditionChanged(syncer::COMPASS_SPACES);
  }
  NotifyObservers();
}

void CompassSyncService::Restart() {
  chrome::AttemptRestart();
}

// The chain at startup
// -----------------------------------------------------------

void CompassSyncService::LoadSeed() {
  os_crypt_async_->GetInstance(base::BindOnce(
      &CompassSyncService::OnEncryptorForLoad, weak_factory_.GetWeakPtr()));
}

void CompassSyncService::OnEncryptorForLoad(
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  std::optional<std::vector<uint8_t>> encrypted =
      base::Base64Decode(prefs_->GetString(prefs::kSeed));
  std::optional<std::string> plain = encryptor && encrypted
                                         ? encryptor->DecryptData(*encrypted)
                                         : std::nullopt;
  if (!plain || plain->size() != kSeedSize) {
    LOG(ERROR) << "Compass sync: can't decrypt the chain's seed";
    seed_unreadable_ = true;
    NotifyObservers();
    return;
  }
  Seed seed;
  std::copy(plain->begin(), plain->end(), seed.begin());
  // A profile account not linked on this server yet links itself first, so
  // a private server lets its first request in (sync.md, "Profiles"). The
  // engine waits for the key meanwhile.
  if (IsProfileAccount() &&
      prefs_->GetString(prefs::kAccountLinkedServer) != GetServerUrl().spec()) {
    LinkAccount(seed, base::BindOnce(&CompassSyncService::OnSeedLoaded,
                                     weak_factory_.GetWeakPtr(), seed));
    return;
  }
  OnSeedLoaded(seed);
}

void CompassSyncService::OnSeedLoaded(const Seed& seed) {
  seed_ = seed;
  // The home profile has the chain's own account; the others their own
  // (slice 5).
  const AuthKey key = DeriveAuthKey(seed, AccountUuid());
  credentials_->SetKey(key);
  VLOG(1) << "[compass-sync] chain " << GetChainId(key).substr(0, 16)
          << "… on " << GetServerUrl().spec() << " for "
          << profile_->GetPath().BaseName().AsUTF8Unsafe()
          << (IsHome() ? " (home profile)"
                       : base::StrCat({" (profile ", AccountUuid(), ")"}));
  UpdatePassphrase();
  // Company sign-in: whether the server asks for it, and who the chain is
  // signed in as; the home links its profiles that wait for it.
  RefreshLogin(/*force=*/true);
  if (IsHome() && IsChainRunning()) {
    LinkProfiles(GetServerUrl(), seed, /*all=*/false);
  }
  // The home profile now knows its chain: profiles may join or be created.
  ReconcileProfiles();
  NotifyObservers();
}

void CompassSyncService::LinkAccount(const Seed& seed, base::OnceClosure done) {
  if (!account_linker_) {
    account_linker_ = std::make_unique<AccountLinker>(
        profile_->GetDefaultStoragePartition()
            ->GetURLLoaderFactoryForBrowserProcess(),
        GetServerUrl());
  }
  const base::Time now = base::Time::Now();
  last_link_ = base::TimeTicks::Now();
  account_linker_->Link(
      MakeAccessToken(DeriveAuthKey(seed), now),
      MakeAccessToken(DeriveAuthKey(seed, AccountUuid()), now),
      base::BindOnce(
          [](base::WeakPtr<CompassSyncService> self, base::OnceClosure done,
             AccountLinker::Result result) {
            if (!self) {
              return;
            }
            VLOG(1) << "[compass-sync] linking "
                    << self->profile_->GetPath().BaseName().AsUTF8Unsafe()
                    << "'s account -> " << static_cast<int>(result);
            if (result == AccountLinker::Result::kLinked) {
              self->prefs_->SetString(prefs::kAccountLinkedServer,
                                      self->GetServerUrl().spec());
              self->link_retry_timer_.Stop();
            } else {
              // Again later (the server, or the chain's listing, may
              // change): the next refusal, or this timer.
              self->link_retry_timer_.Start(
                  FROM_HERE, kLinkRetry,
                  base::BindOnce(&CompassSyncService::OnRefusedChanged,
                                 self->weak_factory_.GetWeakPtr()));
            }
            if (done) {
              std::move(done).Run();
            }
          },
          weak_factory_.GetWeakPtr(), std::move(done)));
}

void CompassSyncService::OnRefusedChanged() {
  NotifyObservers();
  if (!credentials_->IsRefused() || !IsProfileAccount() || !seed_ ||
      !IsChainRunning() || (account_linker_ && account_linker_->busy())) {
    return;
  }
  // At most once a minute: a server that refuses the chain itself answers
  // every request with 401.
  if (!last_link_.is_null() &&
      base::TimeTicks::Now() - last_link_ < kMinLinkInterval) {
    link_retry_timer_.Start(
        FROM_HERE, kMinLinkInterval,
        base::BindOnce(&CompassSyncService::OnRefusedChanged,
                       weak_factory_.GetWeakPtr()));
    return;
  }
  LinkAccount(*seed_,
              base::BindOnce(
                  [](base::WeakPtr<CompassSyncService> self) {
                    // Linked or not, ask again now.
                    if (self && self->sync_service_) {
                      self->sync_service_->TriggerRefresh(
                          syncer::SyncService::TriggerRefreshSource::kUnknown,
                          self->sync_service_->GetActiveDataTypes());
                    }
                  },
                  weak_factory_.GetWeakPtr()));
}

void CompassSyncService::HoldTypes() {
  types_held_ = true;
  HoldSelectableTypes(sync_service_->GetUserSettings());
  // COMPASS_SPACES isn't selectable: its controller asks
  // AreDataTypesReleased().
  sync_service_->DataTypePreconditionChanged(syncer::COMPASS_SPACES);
}

void CompassSyncService::SelectTypes() {
  SelectSelectableTypes(sync_service_->GetUserSettings(),
                        GetDisabledSyncDataTypes(switches_prefs()));
  sync_service_->DataTypePreconditionChanged(syncer::COMPASS_SPACES);
}

void CompassSyncService::UpdatePassphrase() {
  if (!seed_ || !IsChainRunning() || !sync_service_->IsEngineInitialized()) {
    return;
  }
  syncer::SyncUserSettings* settings = sync_service_->GetUserSettings();
  const std::string passphrase = DerivePassphrase(*seed_, AccountUuid());
  if (settings->IsPassphraseRequired()) {
    // A device joining, or one whose Nigori was replaced: the server's data
    // is encrypted with the chain's passphrase. Once per time it's asked.
    if (!decryption_tried_) {
      decryption_tried_ = true;
      passphrase_rejected_ = !settings->SetDecryptionPassphrase(passphrase);
      passphrase_set_here_ = !passphrase_rejected_;
      LOG_IF(ERROR, passphrase_rejected_)
          << "Compass sync: the server's passphrase isn't the chain's";
      VLOG(1) << "[compass-sync] SetDecryptionPassphrase -> "
              << (passphrase_rejected_ ? "REJECTED" : "accepted");
    }
    return;
  }
  decryption_tried_ = false;
  const std::optional<syncer::PassphraseType> type =
      settings->GetPassphraseType();
  if (!type) {
    return;
  }
  if (syncer::IsExplicitPassphrase(*type)) {
    passphrase_rejected_ = false;
    if (types_held_ && prefs_->GetBoolean(prefs::kResetPending) &&
        !passphrase_set_here_) {
      // After "Reset sync": the explicit passphrase seen first is the old
      // chain's, cached, until the engine (fresh, see OnChainReset())
      // learns the new chain has none and this device sets it.
      return;
    }
    if (types_held_) {
      prefs_->ClearPref(prefs::kResetPending);
      // Everything is encrypted with the chain's key: let the types start.
      VLOG(1) << "[compass-sync] passphrase in place, data types start ("
              << profile_->GetPath().BaseName().AsUTF8Unsafe() << ")";
      types_held_ = false;
      SelectTypes();
    }
    return;
  }
  // The first device of the chain (or a server that lost the data): encrypt
  // everything with the chain's passphrase before anything is committed.
  if (encryption_requested_) {
    return;
  }
  if (!settings->IsCustomPassphraseAllowed()) {
    LOG(ERROR) << "Compass sync: custom passphrase not allowed";
    return;
  }
  encryption_requested_ = true;
  passphrase_set_here_ = true;
  VLOG(1) << "[compass-sync] SetEncryptionPassphrase (was type "
          << static_cast<int>(*type) << ")";
  settings->SetEncryptionPassphrase(passphrase);
}

void CompassSyncService::TriggerRefresh() {
  if (!IsChainRunning() || !seed_ ||
      sync_service_->GetTransportState() !=
          syncer::SyncService::TransportState::ACTIVE) {
    return;
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  if (!last_refresh_.is_null() && now - last_refresh_ < kMinRefreshInterval) {
    return;
  }
  last_refresh_ = now;
  sync_service_->TriggerRefresh(
      syncer::SyncService::TriggerRefreshSource::kUnknown,
      sync_service_->GetActiveDataTypes());
}

void CompassSyncService::UpdateNotifier() {
  if (!sync_service_ || !IsChainRunning() || !seed_ || IsDeviceRemoved()) {
    notifier_.reset();
#if BUILDFLAG(IS_ANDROID)
    push_.reset();
#endif
    return;
  }
  if (notifier_ || !AreDataTypesReleased() ||
      sync_service_->GetTransportState() !=
          syncer::SyncService::TransportState::ACTIVE) {
    return;
  }
  notifier_ = std::make_unique<CompassSyncNotifier>(
      GetServerUrl(),
      MakeNetworkEventStreamFactory(
          profile_->GetDefaultStoragePartition()
              ->GetURLLoaderFactoryForBrowserProcess()),
      base::BindRepeating(
          [](scoped_refptr<SyncCredentials> credentials) {
            return credentials->MakeToken(base::Time::Now());
          },
          credentials_),
      // The device's cache GUID (its DEVICE_INFO entry's), so the server
      // leaves out this device's own commits.
      base::BindRepeating(
          [](Profile* profile) -> std::string {
            syncer::DeviceInfoSyncService* device_info =
                DeviceInfoSyncServiceFactory::GetForProfile(profile);
            const syncer::DeviceInfo* local =
                device_info ? device_info->GetLocalDeviceInfoProvider()
                                  ->GetLocalDeviceInfo()
                            : nullptr;
            return local ? local->guid() : std::string();
          },
          base::Unretained(profile_.get())),
      // Not TriggerRefresh() above: that one waits kMinRefreshInterval
      // between focus and wake refreshes; a notification is a real change
      // elsewhere and the notifier already merges bursts.
      base::BindRepeating(
          [](base::WeakPtr<CompassSyncService> self,
             syncer::DataTypeSet types) {
            if (!self || !self->sync_service_ ||
                self->sync_service_->GetTransportState() !=
                    syncer::SyncService::TransportState::ACTIVE) {
              return;
            }
            types.RetainAll(self->sync_service_->GetActiveDataTypes());
            if (!types.empty()) {
              self->sync_service_->TriggerRefresh(
                  syncer::SyncService::TriggerRefreshSource::
                      kSyncInvalidationsService,
                  types);
            }
          },
          weak_factory_.GetWeakPtr()),
      content::GetNetworkConnectionTracker());
  notifier_->SetDeviceRemovedCallback(base::BindOnce(
      &CompassSyncService::OnDeviceRemoved, weak_factory_.GetWeakPtr()));
  notifier_->SetAuthErrorCallback(base::BindRepeating(
      &CompassSyncService::OnAuthErrorHint, weak_factory_.GetWeakPtr()));
  notifier_->Start();
#if BUILDFLAG(IS_ANDROID)
  StartPush();
#endif
}

#if BUILDFLAG(IS_ANDROID)
// FCM wakes the app for sent tabs while it's in the background, where the
// notifier's stream is closed (android.md, "Sync and push").
void CompassSyncService::StartPush() {
  gcm::GCMProfileService* gcm = gcm::GCMProfileServiceFactory::GetForProfile(profile_);
  instance_id::InstanceIDProfileService* instance_id =
      instance_id::InstanceIDProfileServiceFactory::GetForProfile(profile_);
  if (!gcm || !gcm->driver() || !instance_id || !instance_id->driver()) {
    return;
  }
  push_ = std::make_unique<CompassPushAndroid>(
      gcm->driver(), instance_id->driver(),
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      GetServerUrl(),
      base::BindRepeating(
          [](scoped_refptr<SyncCredentials> credentials)
              -> std::optional<std::string> {
            return credentials->MakeToken(base::Time::Now());
          },
          credentials_),
      base::BindRepeating(
          [](Profile* profile) -> std::string {
            syncer::DeviceInfoSyncService* device_info =
                DeviceInfoSyncServiceFactory::GetForProfile(profile);
            const syncer::DeviceInfo* local =
                device_info ? device_info->GetLocalDeviceInfoProvider()
                                  ->GetLocalDeviceInfo()
                            : nullptr;
            return local ? local->guid() : std::string();
          },
          base::Unretained(profile_.get())),
      base::BindRepeating(
          [](base::WeakPtr<CompassSyncService> self) {
            if (!self || !self->sync_service_) {
              return;
            }
            self->sync_service_->TriggerRefresh(
                syncer::SyncService::TriggerRefreshSource::
                    kSyncInvalidationsService,
                {syncer::SEND_TAB_TO_SELF});
          },
          weak_factory_.GetWeakPtr()));
  push_->SetDeviceRemovedCallback(base::BindRepeating(
      &CompassSyncService::OnDeviceRemoved, weak_factory_.GetWeakPtr()));
  push_->Start();
}
#endif

// Quota (slice 7) ---------------------------------------------------------------

void CompassSyncService::MaybeCheckQuota() {
  if (!sync_service_ || !IsChainRunning() || !seed_ || IsDeviceRemoved() ||
      sync_service_->GetTransportState() !=
          syncer::SyncService::TransportState::ACTIVE) {
    return;
  }
  // The engine retries a commit refused for quota as a transient error;
  // that's when to look soon.
  const bool commit_failed =
      sync_service_->GetLastCycleSnapshotForDebugging()
          .model_neutral_state()
          .commit_result.type() != syncer::SyncerError::Type::kSuccess;
  const bool limited =
      quota_ && (quota_->IsServerFull() || quota_->history_full);
  const base::TimeTicks now = base::TimeTicks::Now();
  if (!last_quota_check_.is_null() &&
      now - last_quota_check_ < (commit_failed || limited
                                     ? kQuotaRecheckInterval
                                     : kQuotaCheckInterval)) {
    return;
  }
  if (!quota_fetcher_) {
    quota_fetcher_ = std::make_unique<QuotaFetcher>(
        profile_->GetDefaultStoragePartition()
            ->GetURLLoaderFactoryForBrowserProcess(),
        GetServerUrl(),
        base::BindRepeating(
            [](scoped_refptr<SyncCredentials> credentials) {
              return credentials->MakeToken(base::Time::Now());
            },
            credentials_));
    quota_fetcher_->SetDeviceRemovedCallback(base::BindRepeating(
        &CompassSyncService::OnDeviceRemoved, weak_factory_.GetWeakPtr()));
  }
  if (quota_fetcher_->Fetch(base::BindOnce(&CompassSyncService::OnQuotaStatus,
                                           weak_factory_.GetWeakPtr()))) {
    last_quota_check_ = now;
  }
}

void CompassSyncService::OnQuotaStatus(std::optional<QuotaStatus> status) {
  // No answer (an older server, the network): keep what was known.
  if (!status) {
    if (quota_fetcher_ && quota_fetcher_->last_refused()) {
      OnAuthErrorHint();
    }
    return;
  }
  VLOG(1) << "[compass-sync] quota: entities " << status->entities << "/"
          << status->max_entities << ", bytes " << status->bytes << "/"
          << status->max_bytes << ", history " << status->history << "/"
          << status->max_history << " (" << status->history_days
          << " days), full:" << (status->entities_full ? " entities" : "")
          << (status->bytes_full ? " bytes" : "")
          << (status->history_full ? " history" : "");
  quota_ = std::move(status);
  NotifyObservers();
}

SyncLimit CompassSyncService::GetLimit() const {
  bool throttled = false;
  if (sync_service_) {
    syncer::SyncStatus engine_status;
    if (sync_service_->QueryDetailedSyncStatusForDebugging(&engine_status)) {
      throttled = !engine_status.throttled_types.empty();
    }
  }
  return GetSyncLimit(throttled, quota_ && quota_->IsServerFull(),
                      quota_ && quota_->history_full);
}

void CompassSyncService::OnStateChanged(syncer::SyncService* sync) {
  // The engine's posts note the server's answer (engine_components_factory).
  if (credentials_->IsDeviceRemoved() &&
      !prefs_->GetBoolean(prefs::kDeviceRemoved)) {
    OnDeviceRemoved();
  }
  UpdatePassphrase();
  UpdateNotifier();
  if (sync_service_ && seed_ && IsChainRunning()) {
    // The server refusing the chain may mean it must sign in (or, from
    // another device, has signed in since): ask, spaced out.
    const bool refused =
        sync_service_->GetSyncTokenStatusForDebugging().connection_status ==
        syncer::CONNECTION_AUTH_ERROR;
    if (refused || (account_ && account_->login_required)) {
      RefreshLogin(/*force=*/false);
    }
  }
  NotifyObservers();
}

void CompassSyncService::OnSyncCycleCompleted(syncer::SyncService* sync) {
  MaybeCheckQuota();
  NotifyObservers();
}

void CompassSyncService::OnDeviceInfoChange() {
  NotifyObservers();
}

void CompassSyncService::OnSyncShutdown(syncer::SyncService* sync) {
  notifier_.reset();
#if BUILDFLAG(IS_ANDROID)
  push_.reset();
#endif
  quota_fetcher_.reset();
  setup_handle_.reset();
  sync_observation_.Reset();
  sync_service_ = nullptr;
}

#if !BUILDFLAG(IS_ANDROID)
void CompassSyncService::OnBrowserActivated(BrowserWindowInterface* browser) {
  TriggerRefresh();
}
#endif

void CompassSyncService::OnResume() {
  TriggerRefresh();
}

// Pairing --------------------------------------------------------------------

void CompassSyncService::SetPairing(PairingStatus status) {
  pairing_ = std::move(status);
  NotifyObservers();
}

void CompassSyncService::AddDevice() {
  if (host_ || joiner_ || !seed_ || !IsChainRunning() || IsDeviceRemoved()) {
    return;
  }
  const GURL server_url = GetServerUrl();
  if (!server_url.is_valid()) {
    SetPairing({PairingStep::kFailed,
                {},
                {},
                l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_PAIRING_NO_SERVER)});
    return;
  }
  auto transport = std::make_unique<NetworkPairingTransport>(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      server_url,
      base::BindRepeating(
          [](scoped_refptr<SyncCredentials> credentials) {
            return credentials->MakeToken(base::Time::Now())
                .value_or(std::string());
          },
          credentials_));
  host_ = std::make_unique<PairingHost>(
      std::move(transport), std::string(server_url.host()), *seed_, this);
  host_->SetProfiles(GetChainProfilesForPairing());
  SetPairing({PairingStep::kWorking, {}, {}, {}});
  host_->Start();
}

void CompassSyncService::OnPairingCode(const std::string& code,
                                       base::TimeDelta expires_in) {
  SetPairing({PairingStep::kShowingCode,
              code,
              {},
              l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_PAIRING_SHOW_CODE),
              base::Time::Now() + expires_in});
}

void CompassSyncService::OnPairingRequest(const std::string& device_name) {
  SetPairing({PairingStep::kConfirm, pairing_.code, device_name, {}});
}

void CompassSyncService::AnswerPairing(bool allow) {
  if (host_ && pairing_.step == PairingStep::kConfirm) {
    SetPairing({PairingStep::kWorking, {}, {}, {}});
    host_->Answer(allow);
  }
}

void CompassSyncService::OnPairingFinished(PairingHost::Result result) {
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                             std::move(host_));
  SetPairing({result == PairingHost::Result::kAdded ||
                      result == PairingHost::Result::kDenied
                  ? PairingStep::kDone
                  : PairingStep::kFailed,
              {},
              {},
              HostResultMessage(result)});
}

void CompassSyncService::JoinWithPairingCode(const std::string& server_url,
                                             const std::string& code) {
  if (host_ || joiner_ || HasSeed() || left_) {
    return;
  }
  const GURL url = ParseServerUrl(server_url);
  if (!url.is_valid()) {
    SetPairing({PairingStep::kFailed,
                {},
                {},
                l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_BAD_URL)});
    return;
  }
  SetPairing({PairingStep::kWorking, {}, {}, {}});
  // The name A shows ("Add MacBook?") is the computer's name.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&syncer::GetPersonalizableDeviceNameBlocking),
      base::BindOnce(&CompassSyncService::StartJoin, weak_factory_.GetWeakPtr(),
                     url, code));
}

void CompassSyncService::StartJoin(const GURL& server_url,
                                   const std::string& code,
                                   const std::string& device_name) {
  if (pairing_.step != PairingStep::kWorking || joiner_) {
    return;  // Canceled meanwhile.
  }
  joiner_ = std::make_unique<PairingJoiner>(
      std::make_unique<NetworkPairingTransport>(
          profile_->GetDefaultStoragePartition()
              ->GetURLLoaderFactoryForBrowserProcess(),
          server_url, NetworkPairingTransport::TokenGetter()),
      std::string(server_url.host()), device_name);
  joiner_->Start(
      code,
      base::BindOnce(&CompassSyncService::SetPairing,
                     weak_factory_.GetWeakPtr(),
                     PairingStatus{PairingStep::kWaitingForApproval,
                                   {},
                                   {},
                                   l10n_util::GetStringUTF8(
                                       IDS_COMPASS_SYNC_JOIN_WAITING)}),
      base::BindOnce(&CompassSyncService::OnJoinFinished,
                     weak_factory_.GetWeakPtr(), server_url));
}

void CompassSyncService::OnJoinFinished(const GURL& server_url,
                                        PairingJoiner::Result result,
                                        std::optional<Seed> seed) {
  std::vector<ChainProfile> chain;
  if (joiner_) {
    chain = joiner_->profiles();
  }
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(joiner_));
  if (result != PairingJoiner::Result::kJoined || !seed) {
    SetPairing({PairingStep::kFailed, {}, {}, JoinResultMessage(result)});
    return;
  }
  const bool others = !GetOtherLocalProfiles().empty();
  if (others && !chain.empty()) {
    // Nothing is saved until the user has mapped this device's other
    // profiles to the chain's (SetProfileMapping()).
    PendingJoin join;
    join.server_url = server_url;
    join.seed = *seed;
    join.chain = std::move(chain);
    pending_join_ = std::move(join);
    SetPairing({PairingStep::kWorking,
                {},
                {},
                l10n_util::GetStringUTF8(kMapProfilesPairing)});
    return;
  }
  // No other profile here (or a device that sent no list: they're mapped
  // once the first sync brings it).
  FinishJoin(server_url, *seed, chain, /*mapping=*/{},
             /*profiles_pending=*/others,
             base::BindOnce(
                 [](base::WeakPtr<CompassSyncService> self, bool ok,
                    std::string error) {
                   if (self) {
                     self->SetPairing(
                         {ok ? PairingStep::kDone : PairingStep::kFailed,
                          {},
                          {},
                          ok ? JoinResultMessage(
                                   PairingJoiner::Result::kJoined)
                             : error});
                   }
                 },
                 weak_factory_.GetWeakPtr()));
}

void CompassSyncService::CancelPairing() {
  host_.reset();
  joiner_.reset();
  pending_join_.reset();
  SetPairing(PairingStatus());
}

// The page's details ------------------------------------------------------

std::vector<SyncDevice> CompassSyncService::GetDevices() const {
  std::vector<SyncDevice> devices;
  if (!IsChainRunning() || IsDeviceRemoved() || !device_info_ ||
      !device_info_->GetDeviceInfoTracker()) {
    return devices;
  }
  const syncer::DeviceInfoTracker* tracker =
      device_info_->GetDeviceInfoTracker();
  const syncer::DeviceInfo* local =
      device_info_->GetLocalDeviceInfoProvider()
          ? device_info_->GetLocalDeviceInfoProvider()->GetLocalDeviceInfo()
          : nullptr;
  for (const syncer::DeviceInfo* info : tracker->GetAllDeviceInfo()) {
    const bool this_device = local && local->guid() == info->guid();
    if (!this_device && tracker->IsRecentLocalCacheGuid(info->guid())) {
      // This device in an earlier sync setup (before leaving and joining
      // again); it expires on the server.
      continue;
    }
    if (removed_guids_.contains(info->guid())) {
      // Removed: gone from the list until the server's tombstone comes.
      continue;
    }
    SyncDevice device;
    device.guid = info->guid();
    device.name = info->client_name();
    device.kind = GetDeviceKind(info->os_type(), info->form_factor());
    device.last_seen = info->last_updated_timestamp();
    device.this_device = this_device;
    devices.push_back(std::move(device));
  }
  // This device first, then the most recently seen.
  std::ranges::sort(devices, [](const SyncDevice& a, const SyncDevice& b) {
    if (a.this_device != b.this_device) {
      return a.this_device;
    }
    return a.last_seen > b.last_seen;
  });
  return devices;
}

// Removing a device -----------------------------------------------------------

namespace {

std::string RemovalErrorMessage(DeviceRemover::Result result) {
  switch (result) {
    case DeviceRemover::Result::kRemoved:
      return std::string();
    case DeviceRemover::Result::kThisDevice:
      return l10n_util::GetStringUTF8(
          IDS_COMPASS_SYNC_REMOVE_DEVICE_THIS_DEVICE);
    case DeviceRemover::Result::kLoginRequired:
      return l10n_util::GetStringUTF8(
          IDS_COMPASS_SYNC_REMOVE_DEVICE_LOGIN_REQUIRED);
    case DeviceRemover::Result::kUnauthorized:
      return l10n_util::GetStringUTF8(
          IDS_COMPASS_SYNC_REMOVE_DEVICE_UNAUTHORIZED);
    case DeviceRemover::Result::kDeviceRemoved:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_REMOVE_DEVICE_REMOVED);
    case DeviceRemover::Result::kUnsupported:
      return l10n_util::GetStringUTF8(
          IDS_COMPASS_SYNC_REMOVE_DEVICE_UNSUPPORTED);
    case DeviceRemover::Result::kFailed:
      return l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_REMOVE_DEVICE_FAILED);
  }
  return std::string();
}

}  // namespace

std::string CompassSyncService::LocalGuid() const {
  const syncer::DeviceInfo* local =
      device_info_ && device_info_->GetLocalDeviceInfoProvider()
          ? device_info_->GetLocalDeviceInfoProvider()->GetLocalDeviceInfo()
          : nullptr;
  return local ? local->guid() : std::string();
}

std::vector<SignedDevice> CompassSyncService::GetSignedDevices() const {
  std::vector<SignedDevice> devices;
  if (!IsChainRunning() || !device_info_ ||
      !device_info_->GetDeviceInfoTracker()) {
    return devices;
  }
  const syncer::DeviceInfoTracker* tracker =
      device_info_->GetDeviceInfoTracker();
  const std::string local = LocalGuid();
  for (const syncer::DeviceInfo* info : tracker->GetAllDeviceInfo()) {
    if (info->guid() == local || tracker->IsRecentLocalCacheGuid(info->guid()) ||
        removed_guids_.contains(info->guid())) {
      continue;
    }
    devices.push_back({info->guid(), GetDeviceSignature(*info)});
  }
  return devices;
}

bool CompassSyncService::IsDeviceRemoved() const {
  return credentials_->IsDeviceRemoved() ||
         prefs_->GetBoolean(prefs::kDeviceRemoved);
}

void CompassSyncService::OnDeviceRemoved() {
  if (!HasSeed() || left_ || reset_) {
    return;
  }
  const bool known = prefs_->GetBoolean(prefs::kDeviceRemoved);
  credentials_->SetDeviceRemoved();
  prefs_->SetBoolean(prefs::kDeviceRemoved, true);
  if (!known) {
    LOG(WARNING) << "Compass sync: this device was removed from the chain ("
                 << profile_->GetPath().BaseName().AsUTF8Unsafe() << ")";
  }
  CancelPairing();
  UpdateNotifier();
#if BUILDFLAG(IS_ANDROID)
  push_.reset();
#endif
  quota_fetcher_.reset();
  NotifyObservers();
}

void CompassSyncService::RemoveDevice(const std::string& guid,
                                      DoneCallback callback) {
  if (!IsChainRunning() || !seed_ || IsDeviceRemoved()) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_NOT_RUNNING));
    return;
  }
  if (guid.empty() || guid == LocalGuid()) {
    std::move(callback).Run(
        false,
        l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_REMOVE_DEVICE_THIS_DEVICE));
    return;
  }
  // The same device in this device's other profile accounts of the chain,
  // when it can be told apart (FindSameDevice()): it goes from those too, so
  // none of its profiles keeps syncing.
  const std::vector<SignedDevice> mine = GetSignedDevices();
  std::vector<std::pair<base::WeakPtr<CompassSyncService>, std::string>> same;
  for (Profile* profile : GetListableProfiles()) {
    CompassSyncService* other =
        CompassSyncServiceFactory::GetForProfileIfExists(profile);
    if (!other || other == this || !other->IsChainRunning() || !other->seed_ ||
        other->IsDeviceRemoved()) {
      continue;
    }
    std::string other_guid =
        FindSameDevice(guid, mine, other->GetSignedDevices());
    if (!other_guid.empty()) {
      same.emplace_back(other->weak_factory_.GetWeakPtr(),
                        std::move(other_guid));
    }
  }
  RemoveDeviceFromAccount(
      guid,
      base::BindOnce(
          [](std::vector<std::pair<base::WeakPtr<CompassSyncService>,
                                   std::string>> same,
             DoneCallback callback, bool ok, std::string error) {
            if (ok) {
              for (auto& [other, other_guid] : same) {
                if (other) {
                  other->RemoveDeviceFromAccount(
                      other_guid,
                      base::BindOnce([](bool ok, std::string error) {
                        LOG_IF(WARNING, !ok)
                            << "Compass sync: couldn't remove the device "
                               "from another profile: "
                            << error;
                      }));
                }
              }
            }
            std::move(callback).Run(ok, std::move(error));
          },
          std::move(same), std::move(callback)));
}

void CompassSyncService::RemoveDeviceFromAccount(const std::string& guid,
                                                 DoneCallback callback) {
  if (!device_remover_) {
    device_remover_ = std::make_unique<DeviceRemover>(
        profile_->GetDefaultStoragePartition()
            ->GetURLLoaderFactoryForBrowserProcess(),
        GetServerUrl(),
        base::BindRepeating(
            [](scoped_refptr<SyncCredentials> credentials) {
              return credentials->MakeToken(base::Time::Now());
            },
            credentials_));
  }
  VLOG(1) << "[compass-sync] removing device " << guid << " from "
          << profile_->GetPath().BaseName().AsUTF8Unsafe();
  device_remover_->Remove(
      guid, LocalGuid(),
      base::BindOnce(&CompassSyncService::OnDeviceRemovalResult,
                     weak_factory_.GetWeakPtr(), guid, std::move(callback)));
}

void CompassSyncService::OnDeviceRemovalResult(const std::string& guid,
                                               DoneCallback callback,
                                               DeviceRemover::Result result) {
  VLOG(1) << "[compass-sync] remove device " << guid << " -> "
          << static_cast<int>(result);
  if (result == DeviceRemover::Result::kDeviceRemoved) {
    OnDeviceRemoved();
  }
  if (result != DeviceRemover::Result::kRemoved) {
    std::move(callback).Run(false, RemovalErrorMessage(result));
    return;
  }
  removed_guids_.insert(guid);
  // The server's tombstone for its DEVICE_INFO entity: the tracker drops it.
  if (sync_service_ && sync_service_->GetTransportState() ==
                           syncer::SyncService::TransportState::ACTIVE) {
    sync_service_->TriggerRefresh(
        syncer::SyncService::TriggerRefreshSource::kUnknown,
        {syncer::DEVICE_INFO});
  }
  std::move(callback).Run(true, std::string());
  NotifyObservers();
}

std::vector<SyncDataTypeState> CompassSyncService::GetDataTypes() const {
  const SyncDataTypeSet disabled = GetDisabledSyncDataTypes(switches_prefs());
  std::vector<SyncDataTypeState> types;
  for (SyncDataType type : kAllSyncDataTypes) {
    types.push_back({type, !disabled.contains(type)});
  }
  return types;
}

void CompassSyncService::SetDataTypeEnabled(SyncDataType type, bool enabled) {
  // The device's switch: every profile's service follows the pref
  // (OnSwitchesChanged()), this one included.
  SetSyncDataTypeEnabled(switches_prefs(), type, enabled);
  if (!local_state_) {
    OnSwitchesChanged();
  }
}

PrefService *CompassSyncService::switches_prefs() const {
  return local_state_ ? local_state_.get() : prefs_.get();
}

void CompassSyncService::MigrateSwitches() {
  if (!local_state_ || !prefs_->HasPrefPath(prefs::kDisabledTypes)) {
    return;
  }
  // The first profile to load with switches of its own gives them to the
  // device; later ones' are dropped (docs/design/sync.md, "Per profile or
  // device-wide").
  if (!local_state_->HasPrefPath(prefs::kDisabledTypes)) {
    local_state_->SetList(prefs::kDisabledTypes,
                          prefs_->GetList(prefs::kDisabledTypes).Clone());
  }
  prefs_->ClearPref(prefs::kDisabledTypes);
}

void CompassSyncService::OnSwitchesChanged() {
  // While the types are held (no passphrase yet), the choice only waits in
  // the pref: SelectTypes() reads it when they're released.
  if (sync_service_ && IsChainRunning()) {
    sync_service_->DataTypePreconditionChanged(syncer::COMPASS_SPACES);
    if (AreTypesSelected()) {
      SelectTypes();
    }
  }
  NotifyObservers();
}

std::vector<std::string> CompassSyncService::GetRecoveryCode() const {
  if (!seed_ || left_ || reset_) {
    return {};
  }
  return SeedToRecoveryWords(*seed_);
}

void CompassSyncService::ResetChain(StartCallback callback) {
  if (!seed_ || !IsChainRunning()) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_NOT_RUNNING), {});
    return;
  }
  // The pref's URL, or --sync-url's.
  GURL server_url = ParseServerUrl(prefs_->GetString(prefs::kServerUrl));
  if (!server_url.is_valid()) {
    server_url = GetServerUrl();
  }
  const Seed seed = GenerateSeed();
  // A private server (an access list, or the Go server's allowed chains)
  // serves the chains it knows and those they link: the old chain links the
  // new one first, so the new chain is let in as the old one was, an owner
  // as an owner, a friend as a friend (server/cloudflare/README.md, "Who
  // may use it"; sync.md, "Profiles"). A server without links answers 404,
  // which is fine; one that can't be reached cancels the reset, which could
  // otherwise lock this device out.
  reset_linker_ = std::make_unique<AccountLinker>(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      server_url);
  const base::Time now = base::Time::Now();
  reset_linker_->Link(
      MakeAccessToken(DeriveAuthKey(*seed_), now),
      MakeAccessToken(DeriveAuthKey(seed), now),
      base::BindOnce(
          [](base::WeakPtr<CompassSyncService> self, GURL server_url, Seed seed,
             StartCallback callback, AccountLinker::Result result) {
            if (!self) {
              return;
            }
            base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
                FROM_HERE, std::move(self->reset_linker_));
            if (result == AccountLinker::Result::kFailed) {
              std::move(callback).Run(
                  false,
                  l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_RESET_UNREACHABLE),
                  {});
              return;
            }
            if (!self->seed_ || !self->IsChainRunning()) {
              std::move(callback).Run(
                  false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_NOT_RUNNING),
                  {});
              return;
            }
            self->ResetChainWithSeed(server_url, seed, std::move(callback));
          },
          weak_factory_.GetWeakPtr(), server_url, seed, std::move(callback)));
}

void CompassSyncService::ResetChainWithSeed(const GURL& server_url,
                                            const Seed& seed,
                                            StartCallback callback) {
  // Shared items (rooms) move to the new chain's accounts first, each
  // profile's with its own (docs/design/sync.md, "Rooms: clients"); the
  // rooms keep their own keys, so the stops below don't cut them off.
  for (Profile* profile : GetListableProfiles()) {
    CompassSyncService* other =
        CompassSyncServiceFactory::GetForProfileIfExists(profile);
    if (other && other->HasSeed() && !other->left_ && !other->reset_) {
      if (::compass::rooms::RoomService* rooms =
              ::compass::rooms::RoomService::GetIfExists(profile)) {
        rooms->MoveToNewChain(seed, base::DoNothing());
      }
    }
  }
  // The whole device moves to the new chain, as it leaves: every profile in
  // the chain, each keeping its UUID and so its place (home or not) in the
  // new chain (slice 5).
  for (Profile* profile : GetListableProfiles()) {
    CompassSyncService* other =
        CompassSyncServiceFactory::GetForProfileIfExists(profile);
    if (other && other != this && other->HasSeed() && !other->left_ &&
        !other->reset_) {
      other->StopForReset();
    }
  }
  StopForReset();
  // SaveChain() replaces the seed; the server URL stays.
  SaveChain(server_url, seed,
            base::BindOnce(&CompassSyncService::OnChainReset,
                           weak_factory_.GetWeakPtr(), std::move(callback),
                           SeedToRecoveryWords(seed)));
}

void CompassSyncService::StopForReset() {
  CancelPairing();
  // This run's engine stops talking to the old chain (its requests fail
  // without a key) and configuring; the new chain starts after a restart.
  credentials_->Clear();
  if (sync_service_ && !setup_handle_) {
    setup_handle_ = sync_service_->GetSetupInProgressHandle();
  }
  reset_ = true;
  seed_.reset();
  UpdateNotifier();
  if (sync_service_) {
    sync_service_->DataTypePreconditionChanged(syncer::COMPASS_SPACES);
  }
  NotifyObservers();
}

void CompassSyncService::ForgetOldChain() {
  // Forget this device's place in the old chain: at the next launch the
  // engine finds no cache GUID, makes a new one and starts afresh (every
  // type's metadata, Nigori's included, is dropped on the GUID mismatch),
  // so this device's data goes up to the new chain as a first sync. Local
  // sync has no account, so its transport data is keyed to the empty Gaia
  // ID.
  syncer::SyncTransportDataPrefs(prefs_,
                                 signin::GaiaIdHash::FromGaiaId(GaiaId()))
      .ClearForCurrentAccount();
  prefs_->SetBoolean(prefs::kResetPending, true);
  prefs_->CommitPendingWrite();
}

void CompassSyncService::OnChainReset(StartCallback callback,
                                      std::vector<std::string> words,
                                      bool ok,
                                      std::string error) {
  if (!ok) {
    // The old seed is still in every profile's pref: the old chain resumes
    // at the next launch.
    std::move(callback).Run(false, std::move(error), {});
    return;
  }
  ForgetOldChain();
  // The device's other profiles of the chain take the new seed (as this
  // profile stores it: os_crypt's key is the same for every profile), and
  // forget the old chain too.
  for (Profile* profile : GetListableProfiles()) {
    CompassSyncService* other =
        CompassSyncServiceFactory::GetForProfileIfExists(profile);
    if (!other || other == this || !other->reset_ || !other->HasSeed()) {
      continue;
    }
    PrefService* other_prefs = other->prefs_;
    other_prefs->SetString(prefs::kSeed, prefs_->GetString(prefs::kSeed));
    other_prefs->SetString(prefs::kServerUrl,
                           prefs_->GetString(prefs::kServerUrl));
    other->ForgetOldChain();
    other->NotifyObservers();
  }
  VLOG(1) << "[compass-sync] chain reset; restart to start the new one";
  std::move(callback).Run(true, std::string(), std::move(words));
  NotifyObservers();
}

// Profiles (slice 5) ---------------------------------------------------------

std::string CompassSyncService::GetProfileUuid() const {
  return prefs_->GetString(prefs::kProfileUuid);
}

bool CompassSyncService::IsProfileAccount() const {
  return prefs_->GetBoolean(prefs::kProfileAccount);
}

bool CompassSyncService::IsHome() const {
  return HasSeed() && !IsProfileAccount();
}

std::string CompassSyncService::AccountUuid() const {
  return IsProfileAccount() ? GetProfileUuid() : std::string();
}

std::vector<LocalProfile> CompassSyncService::GetOtherLocalProfiles() const {
  std::vector<LocalProfile> profiles;
  SpaceDirectory* directory = SpaceDirectory::GetIfExists();
  if (!directory) {
    return profiles;
  }
  for (Profile* profile : GetListableProfiles()) {
    if (profile == profile_.get() || !directory->IsListed(profile)) {
      continue;
    }
    LocalProfile local;
    local.id = profile->GetPath().BaseName().AsUTF8Unsafe();
    local.uuid = profile->GetPrefs()->GetString(prefs::kProfileUuid);
    local.name = base::UTF16ToUTF8(SpaceDirectory::GetProfileName(profile));
    local.avatar_index = GetAvatarIndex(profile);
    profiles.push_back(std::move(local));
  }
  std::ranges::sort(profiles, {}, &LocalProfile::id);
  return profiles;
}

// static
CompassSyncService* CompassSyncService::FindHome() {
  for (Profile* profile : GetListableProfiles()) {
    CompassSyncService* service =
        CompassSyncServiceFactory::GetForProfileIfExists(profile);
    if (service && service->IsHome() && !service->left_) {
      return service;
    }
  }
  return nullptr;
}

std::optional<std::vector<sync_pb::CompassProfile>>
CompassSyncService::GetLocalChainProfiles() const {
  if (!IsHome() || !seed_ || !IsChainRunning()) {
    return std::nullopt;
  }
  std::vector<sync_pb::CompassProfile> profiles;
  auto add = [&profiles](const Profile* profile, const std::string& uuid,
                         bool home) {
    sync_pb::CompassProfile entity;
    entity.set_uuid(uuid);
    entity.set_name(base::UTF16ToUTF8(SpaceDirectory::GetProfileName(profile)));
    const int avatar = GetAvatarIndex(profile);
    if (avatar >= 0) {
      entity.set_avatar(avatar + 1);
    }
    if (home) {
      entity.set_home(true);
    }
    profiles.push_back(std::move(entity));
  };
  add(profile_, GetProfileUuid(), /*home=*/true);
  const std::set<std::string> retired = GetRetiredProfiles();
  for (Profile* profile : GetListableProfiles()) {
    PrefService* profile_prefs = profile->GetPrefs();
    const std::string& uuid = profile_prefs->GetString(prefs::kProfileUuid);
    if (profile != profile_.get() &&
        !profile_prefs->GetString(prefs::kSeed).empty() &&
        profile_prefs->GetBoolean(prefs::kProfileAccount) &&
        !retired.contains(uuid)) {
      add(profile, uuid, /*home=*/false);
    }
  }
  // Those this device removed from every device: tombstones, which the
  // bridge never clears (issue #47).
  for (const std::string& uuid : retired) {
    if (uuid == GetProfileUuid()) {
      continue;
    }
    sync_pb::CompassProfile entity;
    entity.set_uuid(uuid);
    for (const ChainProfile& known : removed_profiles_) {
      if (known.uuid == uuid) {
        entity.set_name(known.name);
      }
    }
    entity.set_removed(true);
    profiles.push_back(std::move(entity));
  }
  return profiles;
}

std::set<std::string> CompassSyncService::GetRetiredProfiles() const {
  std::set<std::string> retired;
  for (const base::Value& uuid : prefs_->GetList(prefs::kProfilesRetired)) {
    if (uuid.is_string()) {
      retired.insert(uuid.GetString());
    }
  }
  return retired;
}

// static
CompassSyncService* CompassSyncService::GetHome() {
  return FindHome();
}

std::map<std::string, std::string> CompassSyncService::GetProfileDirs() const {
  std::map<std::string, std::string> dirs;
  for (const auto [uuid, dir] : prefs_->GetDict(prefs::kProfileDirs)) {
    if (dir.is_string()) {
      dirs[uuid] = dir.GetString();
    }
  }
  return dirs;
}

std::vector<ChainProfile> CompassSyncService::GetChainProfiles() const {
  return chain_profiles_known_ ? chain_profiles_ : std::vector<ChainProfile>();
}

bool CompassSyncService::RemoveProfileEverywhere(const std::string& uuid) {
  if (!IsHome() || left_ || !seed_ || uuid == GetProfileUuid() ||
      !base::Uuid::ParseLowercase(uuid).is_valid()) {
    return false;
  }
  auto it = std::ranges::find(chain_profiles_, uuid, &ChainProfile::uuid);
  if (it == chain_profiles_.end() || it->home) {
    return false;
  }
  VLOG(1) << "[compass-sync] profile " << uuid << " is removed everywhere";
  ChainProfile removed = *it;
  removed.removed = true;
  chain_profiles_.erase(it);
  removed_profiles_.push_back(std::move(removed));
  if (!GetRetiredProfiles().contains(uuid)) {
    ScopedListPrefUpdate retired(prefs_, prefs::kProfilesRetired);
    retired->Append(uuid);
  }
  ApplyRemovedProfiles();
  NotifySpacesSyncOfLocalChange(profile_);
  NotifyObservers();
  return true;
}

void CompassSyncService::ApplyRemovedProfiles() {
  ProfileManager* profile_manager = GetProfileManager();
  for (const ChainProfile& removed : removed_profiles_) {
    // Never created again here, as one deleted here.
    bool known = false;
    for (const base::Value& uuid : prefs_->GetList(prefs::kProfilesRemoved)) {
      known = known || (uuid.is_string() && uuid.GetString() == removed.uuid);
    }
    if (!known) {
      ScopedListPrefUpdate list(prefs_, prefs::kProfilesRemoved);
      list->Append(removed.uuid);
    }
    if (!profile_manager) {
      continue;
    }
    // Its copy here goes.
    const std::string* dir =
        prefs_->GetDict(prefs::kProfileDirs).FindString(removed.uuid);
    for (Profile* profile : GetListableProfiles()) {
      if (profile == profile_.get() ||
          profile->GetPrefs()->GetString(prefs::kProfileUuid) !=
              removed.uuid) {
        continue;
      }
#if BUILDFLAG(IS_ANDROID)
      // Android can't delete a profile: it leaves the switcher and the
      // chain, and stays on disk.
      if (CompassSyncService* other =
              CompassSyncServiceFactory::GetForProfileIfExists(profile);
          other && other != this && other->HasSeed()) {
        other->LeaveProfile();
      }
      if (SpaceDirectory* directory = SpaceDirectory::GetIfExists()) {
        directory->Unlist(profile);
      }
#else
      dir = nullptr;
      if (deleting_profiles_.insert(removed.uuid).second) {
        profile_manager->GetDeleteProfileHelper()
            .MaybeScheduleProfileForDeletion(
                profile->GetPath(), base::DoNothing(),
                ProfileMetrics::DELETE_PROFILE_SETTINGS);
      }
#endif
    }
#if !BUILDFLAG(IS_ANDROID)
    // Not loaded: deleted from its directory.
    if (dir) {
      const base::FilePath path =
          profile_manager->user_data_dir().AppendASCII(*dir);
      if (profile_manager->GetProfileAttributesStorage()
              .GetProfileAttributesWithPath(path) &&
          deleting_profiles_.insert(removed.uuid).second) {
        profile_manager->GetDeleteProfileHelper()
            .MaybeScheduleProfileForDeletion(
                path, base::DoNothing(),
                ProfileMetrics::DELETE_PROFILE_SETTINGS);
      }
    }
#else
    (void)dir;
#endif
  }
}

void CompassSyncService::OnChainProfiles(
    const std::vector<sync_pb::CompassProfile>& profiles) {
  if (!IsHome() || left_) {
    return;
  }
  std::vector<ChainProfile> chain;
  std::vector<ChainProfile> removed;
  const std::set<std::string> retired = GetRetiredProfiles();
  for (const sync_pb::CompassProfile& entity : profiles) {
    ChainProfile profile = ToChainProfile(entity);
    // Removed from every device (issue #47), here or elsewhere.
    if (profile.removed || (!profile.home && retired.contains(profile.uuid))) {
      profile.removed = true;
      removed.push_back(std::move(profile));
    } else {
      chain.push_back(std::move(profile));
    }
  }
  removed_profiles_ = std::move(removed);
  // One home UUID. A device that joined (by recovery code, or from a device
  // that sent no list) takes the chain's; two devices that each published
  // their own keep the smallest, so both end the same.
  const std::string own = GetProfileUuid();
  const bool published = std::ranges::any_of(
      chain, [&own](const ChainProfile& p) { return p.home && p.uuid == own; });
  std::string home = own;
  for (const ChainProfile& profile : chain) {
    if (profile.home && (home == own ? !published || profile.uuid < own
                                     : profile.uuid < home)) {
      home = profile.uuid;
    }
  }
  if (home != GetProfileUuid()) {
    VLOG(1) << "[compass-sync] home profile takes the chain's UUID " << home;
    prefs_->SetString(prefs::kProfileUuid, home);
  }
  std::erase_if(chain, [&home](const ChainProfile& profile) {
    return profile.home && profile.uuid != home;
  });
  chain_profiles_ = std::move(chain);
  chain_profiles_known_ = true;
  VLOG(1) << "[compass-sync] the chain has " << chain_profiles_.size()
          << " profile(s)";
  ApplyChainNames();
  ApplyRemovedProfiles();
  if (prefs_->GetBoolean(prefs::kProfilesPending) &&
      GetOtherLocalProfiles().empty()) {
    prefs_->ClearPref(prefs::kProfilesPending);
  }
  ReconcileProfiles();
  NotifyObservers();
}

void CompassSyncService::ApplyChainNames() {
  for (const ChainProfile& chain_profile : chain_profiles_) {
    Profile* local = nullptr;
    for (Profile* profile : GetListableProfiles()) {
      PrefService* profile_prefs = profile->GetPrefs();
      if (!profile_prefs->GetString(prefs::kSeed).empty() &&
          profile_prefs->GetString(prefs::kProfileUuid) == chain_profile.uuid) {
        local = profile;
        break;
      }
    }
    ProfileAttributesEntry* entry = local ? GetAttributes(local) : nullptr;
    if (!entry) {
      continue;
    }
    const std::u16string name = base::UTF8ToUTF16(chain_profile.name);
    // Another device's placeholder isn't a name: this one keeps its own,
    // and publishes it.
    if (!name.empty() && !IsPlaceholderProfileName(name) &&
        entry->GetLocalProfileName() != name) {
      entry->SetLocalProfileName(name, /*is_default_name=*/false);
    }
    if (chain_profile.avatar_index >= 0 &&
        profiles::IsDefaultAvatarIconIndex(chain_profile.avatar_index) &&
        entry->GetAvatarIconIndex() !=
            static_cast<size_t>(chain_profile.avatar_index)) {
      entry->SetAvatarIconIndex(chain_profile.avatar_index);
    }
  }
}

std::vector<ChainProfile> CompassSyncService::GetChainProfilesForPairing()
    const {
  const CompassSyncService* home = IsHome() ? this : FindHome();
  std::vector<ChainProfile> list;
  if (!home) {
    return list;
  }
  if (std::optional<std::vector<sync_pb::CompassProfile>> local =
          home->GetLocalChainProfiles()) {
    for (const sync_pb::CompassProfile& entity : *local) {
      list.push_back(ToChainProfile(entity));
    }
  }
  for (const ChainProfile& profile : home->chain_profiles_) {
    if (!profile.home &&
        !std::ranges::contains(list, profile.uuid, &ChainProfile::uuid)) {
      list.push_back(profile);
    }
  }
  return list;
}

void CompassSyncService::FinishJoin(const GURL& server_url,
                                    const Seed& seed,
                                    const std::vector<ChainProfile>& chain,
                                    ProfileMapping mapping,
                                    bool profiles_pending,
                                    DoneCallback callback) {
  // This profile is the chain's home here, under the chain's home UUID.
  prefs_->ClearPref(prefs::kProfileAccount);
  prefs_->SetBoolean(prefs::kProfilesPending, profiles_pending);
  for (const ChainProfile& profile : chain) {
    if (profile.home) {
      prefs_->SetString(prefs::kProfileUuid, profile.uuid);
    }
  }
  SaveChain(server_url, seed,
            base::BindOnce(
                [](base::WeakPtr<CompassSyncService> self, GURL server_url,
                   Seed seed, ProfileMapping mapping, DoneCallback callback,
                   bool ok, std::string error) {
                  if (self && ok) {
                    self->ApplyMapping(mapping);
                    // Company sign-in: the profiles that joined take the
                    // chain's (best effort; again at the next start).
                    self->LinkProfiles(server_url, seed, /*all=*/false);
                  }
                  std::move(callback).Run(ok, std::move(error));
                },
                weak_factory_.GetWeakPtr(), server_url, seed,
                std::move(mapping), std::move(callback)));
}

void CompassSyncService::ApplyMapping(const ProfileMapping& mapping) {
  for (const ProfileMappingEntry& entry : mapping) {
    Profile* profile = FindLoadedProfile(entry.local_id);
    if (!profile || profile == profile_.get()) {
      continue;
    }
    // Taking a chain profile over means taking its UUID, and so its account.
    EnrollProfile(profile,
                  entry.chain_uuid.empty()
                      ? profile->GetPrefs()->GetString(prefs::kProfileUuid)
                      : entry.chain_uuid);
  }
}

void CompassSyncService::EnrollProfile(Profile* profile,
                                       const std::string& uuid) {
  if (uuid.empty() || !HasSeed()) {
    return;
  }
  PrefService* profile_prefs = profile->GetPrefs();
  // The seed as this profile stores it: os_crypt's key is the same for every
  // profile.
  profile_prefs->SetString(prefs::kSeed, prefs_->GetString(prefs::kSeed));
  profile_prefs->SetString(prefs::kServerUrl,
                           prefs_->GetString(prefs::kServerUrl));
  profile_prefs->SetString(prefs::kProfileUuid, uuid);
  profile_prefs->SetBoolean(prefs::kProfileAccount, true);
  profile_prefs->ClearPref(prefs::kProfilesPending);
  // Its account (maybe another UUID) links itself at the next launch.
  profile_prefs->ClearPref(prefs::kAccountLinkedServer);
  profile_prefs->SetBoolean(syncer::prefs::kEnableLocalSyncBackend, true);
  if (profile_prefs->GetFilePath(syncer::prefs::kLocalSyncBackendDir).empty()) {
    profile_prefs->SetFilePath(syncer::prefs::kLocalSyncBackendDir,
                       LocalSyncBackendFolder(profile->GetPath()));
  }
  profile_prefs->CommitPendingWrite();
  {
    ScopedDictPrefUpdate dirs(prefs_, prefs::kProfileDirs);
    dirs->Set(uuid, profile->GetPath().BaseName().AsUTF8Unsafe());
  }
  // Company sign-in: its account takes the chain's sign-in on the server.
  {
    ScopedListPrefUpdate pending(prefs_, prefs::kLoginLinksPending);
    if (!pending->contains(uuid)) {
      pending->Append(uuid);
    }
  }
  if (seed_ && IsChainRunning()) {
    LinkProfiles(GetServerUrl(), *seed_, /*all=*/false);
  }
  VLOG(1) << "[compass-sync] profile "
          << profile->GetPath().BaseName().AsUTF8Unsafe()
          << " joins the chain as " << uuid << " (after a restart)";
  if (CompassSyncService* service =
          CompassSyncServiceFactory::GetForProfileIfExists(profile)) {
    // Its page says to restart.
    service->NotifyObservers();
  }
  NotifySpacesSyncOfLocalChange(profile_);
}

void CompassSyncService::ReconcileProfiles() {
  if (!IsHome() || left_ || !seed_ || !IsChainRunning() ||
      prefs_->GetBoolean(prefs::kProfilesPending)) {
    return;
  }
  // 1. The switcher's profiles that aren't in the chain yet join it, as new
  // profiles of the chain; they sync from the next launch on.
  for (const LocalProfile& local : GetOtherLocalProfiles()) {
    Profile* profile = FindLoadedProfile(local.id);
    if (profile && profile->GetPrefs()->GetString(prefs::kSeed).empty()) {
      EnrollProfile(profile, local.uuid);
    }
  }
#if BUILDFLAG(IS_ANDROID)
  // 1b. Android lists every profile of the chain it has (there's no removing
  // one from the switcher there): one made here whose listing didn't reach
  // the directory's file (the app was killed first) is loaded and listed
  // again. A second profile needs the ProfileImpl patch
  // (docs/design/android.md, "Profiles").
  ListChainProfiles();
#endif
  // 2. The chain's profiles this device doesn't have are created, already
  // syncing (CompassProfileCreator).
  if (!chain_profiles_known_) {
    return;
  }
  // Not before every profile directory here has been looked at: a profile
  // that isn't loaded, and that compass.sync.profile_dirs doesn't have (it
  // was cleared, or a crash came before the creation was recorded), would
  // be created again, each launch.
  if (!dirs_scanned_) {
    ScanProfileDirs();
    return;
  }
  std::set<std::string> local_uuids = {GetProfileUuid()};
  for (Profile* profile : GetListableProfiles()) {
    local_uuids.insert(profile->GetPrefs()->GetString(prefs::kProfileUuid));
  }
  // Those deleted here stay deleted here.
  for (const base::Value& uuid : prefs_->GetList(prefs::kProfilesRemoved)) {
    if (uuid.is_string()) {
      local_uuids.insert(uuid.GetString());
    }
  }
  // And those that aren't loaded but still exist.
  if (ProfileManager* profile_manager = GetProfileManager()) {
    ProfileAttributesStorage& storage =
        profile_manager->GetProfileAttributesStorage();
    for (const auto [uuid, dir] : prefs_->GetDict(prefs::kProfileDirs)) {
      if (dir.is_string() &&
          storage.GetProfileAttributesWithPath(
              profile_manager->user_data_dir().AppendASCII(
                  dir.GetString()))) {
        local_uuids.insert(uuid);
      }
    }
  }
  if (!missing_profiles_) {
    profile_creator_ = std::make_unique<CompassProfileCreator>(
        prefs_->GetString(prefs::kSeed), prefs_->GetString(prefs::kServerUrl),
        base::BindRepeating(&CompassSyncService::OnChainProfileCreated,
                            weak_factory_.GetWeakPtr()));
    missing_profiles_ =
        std::make_unique<MissingProfiles>(profile_creator_.get());
  }
  missing_profiles_->Update(chain_profiles_, local_uuids);
}

void CompassSyncService::OnChainProfileCreated(const std::string& uuid,
                                               Profile* profile) {
  if (profile->GetPrefs()->GetString(prefs::kProfileUuid) != uuid) {
    // Its first prefs didn't take: it joins as the chain's profile, from the
    // next launch on.
    LOG(ERROR) << "Compass sync: a new profile missed its chain";
    EnrollProfile(profile, uuid);
    return;
  }
  {
    ScopedDictPrefUpdate dirs(prefs_, prefs::kProfileDirs);
    dirs->Set(uuid, profile->GetPath().BaseName().AsUTF8Unsafe());
  }
  // Company sign-in: usually linked already by the device that made it;
  // linking again is harmless.
  LinkProfileFromHome(uuid);
  NotifySpacesSyncOfLocalChange(profile_);
}

CompassSyncService::SpaceProfileCreation::SpaceProfileCreation() = default;
CompassSyncService::SpaceProfileCreation::SpaceProfileCreation(
    SpaceProfileCreation&&) = default;
CompassSyncService::SpaceProfileCreation&
CompassSyncService::SpaceProfileCreation::operator=(SpaceProfileCreation&&) =
    default;
CompassSyncService::SpaceProfileCreation::~SpaceProfileCreation() = default;

// static
bool CompassSyncService::CreateProfileInChain(
    base::OnceCallback<void(Profile*)>& loaded) {
  CompassSyncService* home = FindHome();
  if (!home || !home->seed_ || !home->IsChainRunning() ||
      home->prefs_->GetBoolean(prefs::kProfilesPending)) {
    return false;
  }
  const std::string uuid = base::Uuid::GenerateRandomV4().AsLowercaseString();
  SpaceProfileCreation& creation = home->space_profiles_[uuid];
  creation.loaded = std::move(loaded);
  creation.creator = std::make_unique<CompassProfileCreator>(
      home->prefs_->GetString(prefs::kSeed),
      home->prefs_->GetString(prefs::kServerUrl),
      base::BindRepeating(
          [](base::WeakPtr<CompassSyncService> self, const std::string& uuid,
             Profile* profile) {
            if (!self) {
              return;
            }
            self->OnChainProfileCreated(uuid, profile);
            auto it = self->space_profiles_.find(uuid);
            if (it != self->space_profiles_.end()) {
              it->second.profile = profile;
            }
          },
          home->weak_factory_.GetWeakPtr()));
  VLOG(1) << "[compass-sync] a new profile for a space joins the chain as "
          << uuid << " (syncing at once)";
  // No name or avatar: the creator picks them as for any new profile.
  creation.creator->CreateProfile(
      ChainProfile{.uuid = uuid},
      base::BindOnce(
          [](base::WeakPtr<CompassSyncService> self, const std::string& uuid,
             bool created) {
            if (!self) {
              return;
            }
            auto it = self->space_profiles_.find(uuid);
            if (it == self->space_profiles_.end()) {
              return;
            }
            SpaceProfileCreation creation = std::move(it->second);
            self->space_profiles_.erase(it);
            std::move(creation.loaded)
                .Run(created ? creation.profile.get() : nullptr);
            // The creator is done; it goes after its callback returns.
            base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
                FROM_HERE, std::move(creation.creator));
          },
          home->weak_factory_.GetWeakPtr(), uuid));
  return true;
}

#if BUILDFLAG(IS_ANDROID)
void CompassSyncService::ListChainProfiles() {
  ProfileManager* profile_manager = GetProfileManager();
  SpaceDirectory* directory = SpaceDirectory::GetIfExists();
  if (!profile_manager || !directory || !directory->IsFileLoaded()) {
    return;
  }
  std::set<std::string> removed;
  for (const base::Value& uuid : prefs_->GetList(prefs::kProfilesRemoved)) {
    if (uuid.is_string()) {
      removed.insert(uuid.GetString());
    }
  }
  ProfileAttributesStorage& storage =
      profile_manager->GetProfileAttributesStorage();
  for (const auto [uuid, dir] : prefs_->GetDict(prefs::kProfileDirs)) {
    if (!dir.is_string() || removed.contains(uuid)) {
      continue;
    }
    const base::FilePath path =
        profile_manager->user_data_dir().AppendASCII(dir.GetString());
    if (directory->IsListedPath(path) ||
        !storage.GetProfileAttributesWithPath(path)) {
      continue;
    }
    profile_manager->LoadProfileByPath(
        path, /*incognito=*/false, base::BindOnce([](Profile* profile) {
          SpaceDirectory* directory = SpaceDirectory::GetIfExists();
          if (profile && directory) {
            directory->List(profile);
            directory->Flush();
          }
        }));
  }
}
#endif

void CompassSyncService::ScanProfileDirs() {
  ProfileManager* profile_manager = GetProfileManager();
  SpaceDirectory* directory = SpaceDirectory::GetIfExists();
  // The switcher's file says which directories are listed; it notifies
  // (and so reconciles again) once it's in.
  if (scanning_dirs_ || !profile_manager || !directory ||
      !directory->IsFileLoaded()) {
    return;
  }
  scanning_dirs_ = true;
  std::vector<ProfileDir> dirs;
  for (ProfileAttributesEntry* entry :
       profile_manager->GetProfileAttributesStorage()
           .GetAllProfilesAttributes()) {
    const base::FilePath& path = entry->GetPath();
    ProfileDir dir;
    dir.id = path.BaseName().AsUTF8Unsafe();
    dir.listed = directory->IsListedPath(path);
    // A loaded profile's prefs may not be on disk yet.
    if (Profile* profile = profile_manager->GetProfileByPath(path)) {
      const PrefService* profile_prefs = profile->GetPrefs();
      dir.loaded = true;
      dir.uuid = profile_prefs->GetString(prefs::kProfileUuid);
      dir.seed = profile_prefs->GetString(prefs::kSeed);
      dir.server_url = profile_prefs->GetString(prefs::kServerUrl);
      dir.account = profile_prefs->GetBoolean(prefs::kProfileAccount);
    }
    dirs.push_back(std::move(dir));
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&ReadProfileDirs, profile_manager->user_data_dir(),
                     std::move(dirs)),
      base::BindOnce(&CompassSyncService::OnProfileDirsScanned,
                     weak_factory_.GetWeakPtr()));
}

void CompassSyncService::OnProfileDirsScanned(std::vector<ProfileDir> dirs) {
  scanning_dirs_ = false;
  ProfileManager* profile_manager = GetProfileManager();
  if (!IsHome() || left_ || !profile_manager) {
    return;
  }
  std::map<std::string, std::string> recorded;
  for (const auto [uuid, dir] : prefs_->GetDict(prefs::kProfileDirs)) {
    if (dir.is_string()) {
      recorded[uuid] = dir.GetString();
    }
  }
  const ProfileDirPlan plan = PlanProfileDirs(
      dirs, GetProfileUuid(), prefs_->GetString(prefs::kSeed),
      prefs_->GetString(prefs::kServerUrl), recorded);
  {
    ScopedDictPrefUpdate update(prefs_, prefs::kProfileDirs);
    for (const auto& [uuid, dir] : plan.keep) {
      if (recorded[uuid] != dir) {
        VLOG(1) << "[compass-sync] profile " << uuid << " is " << dir;
        update->Set(uuid, dir);
      }
    }
  }
  // The copies go without being loaded (loading one starts its sync engine
  // on a chain it may no longer be in): hidden now, and deleted from disk as
  // the next launch starts (DeleteProfileHelper::CleanUpEphemeralProfiles()).
  ProfileAttributesStorage& storage =
      profile_manager->GetProfileAttributesStorage();
  for (const std::string& id : plan.retire) {
    const base::FilePath path = profile_manager->user_data_dir().Append(
        base::FilePath::FromUTF8Unsafe(id));
    ProfileAttributesEntry* entry = storage.GetProfileAttributesWithPath(path);
    if (!entry || profile_manager->GetProfileByPath(path)) {
      continue;
    }
    LOG(WARNING) << "Compass sync: " << id
                 << " is a copy of a synced profile; deleting it";
    entry->SetIsEphemeral(true);
    entry->SetIsOmitted(true);
  }
  // Copies Local State lost (a crash before it was written) are no profile
  // to Chromium, which never deletes them: they go now.
  for (const std::string& id : plan.remove) {
    const base::FilePath path = profile_manager->user_data_dir().Append(
        base::FilePath::FromUTF8Unsafe(id));
    if (storage.GetProfileAttributesWithPath(path) ||
        profile_manager->GetProfileByPath(path)) {
      continue;
    }
    LOG(WARNING) << "Compass sync: " << id
                 << " is an unregistered copy of a synced profile; deleting it";
    base::ThreadPool::PostTask(
        FROM_HERE,
        {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
         base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
        base::GetDeletePathRecursivelyCallback(path));
  }
  prefs_->CommitPendingWrite();
  dirs_scanned_ = true;
  ReconcileProfiles();
}

ProfileMappingStatus CompassSyncService::GetProfileMapping() const {
  ProfileMappingStatus status;
  if (pending_join_) {
    status.chain = pending_join_->chain;
  } else if (IsHome() && !left_ && chain_profiles_known_ &&
             prefs_->GetBoolean(prefs::kProfilesPending)) {
    status.chain = chain_profiles_;
  } else {
    return status;
  }
  status.needed = true;
  status.local = GetOtherLocalProfiles();
  status.proposed = DefaultProfileMapping(status.chain, status.local);
  return status;
}

void CompassSyncService::SetProfileMapping(const ProfileMapping& mapping,
                                           DoneCallback callback) {
  const ProfileMappingStatus status = GetProfileMapping();
  if (!status.needed) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_MAPPING_NOT_NEEDED));
    return;
  }
  if (!IsValidProfileMapping(mapping, status.chain, status.local)) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_MAPPING_INVALID));
    return;
  }
  if (pending_join_) {
    // Joining by pairing: the chain is saved now, and syncs after a restart.
    PendingJoin join = std::move(*pending_join_);
    pending_join_.reset();
    FinishJoin(join.server_url, join.seed, join.chain, mapping,
               /*profiles_pending=*/false,
               base::BindOnce(
                   [](base::WeakPtr<CompassSyncService> self,
                      DoneCallback callback, bool ok, std::string error) {
                     if (self) {
                       self->SetPairing(
                           {ok ? PairingStep::kDone : PairingStep::kFailed,
                            {},
                            {},
                            ok ? JoinResultMessage(
                                     PairingJoiner::Result::kJoined)
                               : error});
                     }
                     std::move(callback).Run(ok, std::move(error));
                   },
                   weak_factory_.GetWeakPtr(), std::move(callback)));
    return;
  }
  // Joined by recovery code, and the first sync brought the list.
  ApplyMapping(mapping);
  prefs_->ClearPref(prefs::kProfilesPending);
  prefs_->CommitPendingWrite();
  ReconcileProfiles();
  std::move(callback).Run(true, std::string());
  NotifyObservers();
}

CompassSyncService::DirectoryObserver::DirectoryObserver(
    CompassSyncService* service)
    : service_(service) {}

CompassSyncService::DirectoryObserver::~DirectoryObserver() = default;

void CompassSyncService::DirectoryObserver::OnDirectoryChanged() {
  service_->OnSpaceDirectoryChanged();
}

void CompassSyncService::OnSpaceDirectoryChanged() {
  // A profile listed (a space assigned to it, a window of it opened) joins
  // the chain. Posted: the directory changes from inside SpaceList
  // notifications (a space moved into a new profile), and enrolling or
  // creating profiles there is too much; ReconcileProfiles is idempotent.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&CompassSyncService::ReconcileProfiles,
                                weak_factory_.GetWeakPtr()));
}

void CompassSyncService::OnProfileNameChanged(
    const base::FilePath& profile_path,
    const std::u16string& old_profile_name) {
  if (IsHome()) {
    NotifySpacesSyncOfLocalChange(profile_);
  }
}

void CompassSyncService::OnProfileAvatarChanged(
    const base::FilePath& profile_path) {
  if (IsHome()) {
    NotifySpacesSyncOfLocalChange(profile_);
  }
}

void CompassSyncService::OnProfileWillBeRemoved(
    const base::FilePath& profile_path) {
  if (!IsHome()) {
    return;
  }
  // A profile of the chain deleted here isn't created again here. (It stays
  // in the chain: other devices keep theirs.)
  const std::string dir = profile_path.BaseName().AsUTF8Unsafe();
  std::vector<std::string> uuids;
  for (const auto [uuid, value] : prefs_->GetDict(prefs::kProfileDirs)) {
    if (value.is_string() && value.GetString() == dir) {
      uuids.push_back(uuid);
    }
  }
  ScopedListPrefUpdate removed(prefs_, prefs::kProfilesRemoved);
  for (const std::string& uuid : uuids) {
    removed->Append(uuid);
  }
}

// Company sign-in ---------------------------------------------------------
//
// docs/design/sync.md, "Company sign-in (OIDC)", "Client".

CompassSyncService::LoginFlow::LoginFlow() = default;
CompassSyncService::LoginFlow::~LoginFlow() = default;

std::unique_ptr<LoginClient> CompassSyncService::MakeLoginClient(
    const GURL& server_url,
    const AuthKey& key) {
  return std::make_unique<LoginClient>(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      server_url,
      base::BindRepeating(
          [](const AuthKey& key) -> std::optional<std::string> {
            return MakeAccessToken(key, base::Time::Now());
          },
          key));
}

LoginClient* CompassSyncService::GetLoginClient() {
  const GURL server_url = GetServerUrl();
  if (!login_client_ || login_client_->server_url() != server_url) {
    login_client_ = std::make_unique<LoginClient>(
        profile_->GetDefaultStoragePartition()
            ->GetURLLoaderFactoryForBrowserProcess(),
        server_url,
        base::BindRepeating(
            [](scoped_refptr<SyncCredentials> credentials) {
              return credentials->MakeToken(base::Time::Now());
            },
            credentials_));
  }
  return login_client_.get();
}

std::string CompassSyncService::SignInToSyncPhrase() const {
  return server_login_ && !server_login_->name.empty()
             ? l10n_util::GetStringFUTF8(
                   IDS_COMPASS_SYNC_LOGIN_SIGN_IN_TO_SYNC_WITH,
                   base::UTF8ToUTF16(server_login_->name))
             : l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_LOGIN_SIGN_IN_TO_SYNC);
}

void CompassSyncService::RefreshLogin(bool force) {
  if (!seed_ || !IsChainRunning() || fetching_login_) {
    return;
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  if (!force && !last_login_check_.is_null() &&
      now - last_login_check_ < kLoginCheckInterval) {
    return;
  }
  last_login_check_ = now;
  fetching_login_ = true;
  if (server_login_ && server_login_url_ == GetServerUrl()) {
    OnServerLoginInfo(server_login_, LoginError::kNone);
    return;
  }
  GetLoginClient()->GetInfo(base::BindOnce(
      &CompassSyncService::OnServerLoginInfo, weak_factory_.GetWeakPtr()));
}

void CompassSyncService::OnServerLoginInfo(
    std::optional<ServerLoginInfo> info,
    LoginError error) {
  if (!info) {
    // No answer: asked again at the next refusal or start.
    fetching_login_ = false;
    return;
  }
  server_login_ = info;
  server_login_url_ = GetServerUrl();
  if (!info->login) {
    fetching_login_ = false;
    if (account_) {
      account_.reset();
      NotifyObservers();
    }
    return;
  }
  GetLoginClient()->GetAccount(base::BindOnce(
      &CompassSyncService::OnAccountStatus, weak_factory_.GetWeakPtr()));
}

void CompassSyncService::OnAccountStatus(std::optional<AccountStatus> account,
                                         LoginError error) {
  fetching_login_ = false;
  if (!account) {
    // A 401 here is the key itself refused, not a sign-in to ask for; no
    // answer keeps what was known.
    if (error == LoginError::kUnauthorized && account_) {
      account_.reset();
      NotifyObservers();
    }
    return;
  }
  const bool was_required = account_ && account_->login_required;
  account_ = std::move(account);
  VLOG(1) << "[compass-sync] login: "
          << (account_->login_required
                  ? std::string("required")
                  : base::StrCat({"signed in as ",
                                  account_->user ? account_->user->email
                                                 : std::string("?")}));
  if (account_->login_required) {
    // A profile account whose home is signed in only needs its link (it
    // failed, or the server forgot it).
    if (IsProfileAccount() && !link_requested_) {
      CompassSyncService* home = FindHome();
      if (home && home->account_ && !home->account_->login_required) {
        link_requested_ = true;
        home->LinkProfileFromHome(GetProfileUuid());
      }
    }
  } else if (was_required) {
    // Signed in meanwhile (on another device of the chain).
    OnChainSignedIn();
  }
  NotifyObservers();
}

void CompassSyncService::OnAuthErrorHint() {
  RefreshLogin(/*force=*/false);
}

namespace {

// The server Compass uploads, and its version (resources/sidebar/BUILD.gn,
// build_sync_worker_grdp, and resources/easel/BUILD.gn's on Android;
// server/cloudflare/src/version.ts).
constexpr std::string_view kSyncWorkerPath = "sync_worker/compass-sync.js";
constexpr std::string_view kSyncWorkerVersionPath =
    "sync_worker/compass-sync.version";

std::string LoadSyncWorkerResource(std::string_view path) {
#if BUILDFLAG(IS_ANDROID)
  const auto& resources = kCompassEaselResources;
#else
  const auto& resources = kCompassSidebarResources;
#endif
  for (const webui::ResourcePath& resource : resources) {
    if (resource.path == path) {
      return ui::ResourceBundle::GetSharedInstance().LoadDataResourceString(
          resource.id);
    }
  }
  return std::string();
}

std::string LoadSyncWorkerScript() {
  return LoadSyncWorkerResource(kSyncWorkerPath);
}

// 0 if the build has none.
int LoadSyncWorkerVersion() {
  int version = 0;
  if (!base::StringToInt(base::TrimWhitespaceASCII(
                             LoadSyncWorkerResource(kSyncWorkerVersionPath),
                             base::TRIM_ALL),
                         &version)) {
    return 0;
  }
  return version;
}

}  // namespace

void CompassSyncService::StartOnCloudflareSignIn(bool push_relay,
                                                 StartCallback callback) {
  if (HasSeed() || left_) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_ALREADY_RESTART),
        {});
    return;
  }
  if (login_ || setup_client_ || deployer_ || invite_client_ ||
      cloudflare_sign_in_) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_IN_PROGRESS),
        {});
    return;
  }
  cloudflare_sign_in_ = std::make_unique<CloudflareSignIn>(
      profile_, profile_->GetDefaultStoragePartition()
                    ->GetURLLoaderFactoryForBrowserProcess());
  server_setup_ = l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_CLOUDFLARE_SIGN_IN);
  NotifyObservers();
  cloudflare_sign_in_->Start(base::BindOnce(
      [](base::WeakPtr<CompassSyncService> self, bool push_relay,
         StartCallback callback, std::optional<std::string> token,
         std::string error) {
        if (!self) {
          return;
        }
        base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
            FROM_HERE, std::move(self->cloudflare_sign_in_));
        self->server_setup_.clear();
        if (!token) {
          self->NotifyObservers();
          std::move(callback).Run(false, std::move(error), {});
          return;
        }
        self->StartOnCloudflare(*token, push_relay, std::move(callback));
      },
      weak_factory_.GetWeakPtr(), push_relay, std::move(callback)));
}

void CompassSyncService::StartOnCloudflare(const std::string& access_token,
                                           bool push_relay,
                                           StartCallback callback) {
  if (HasSeed() || left_) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_ALREADY_RESTART),
        {});
    return;
  }
  const std::string token(
      base::TrimWhitespaceASCII(access_token, base::TRIM_ALL));
  if (token.empty()) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_CLOUDFLARE_NO_TOKEN),
        {});
    return;
  }
  if (login_ || setup_client_ || deployer_ || invite_client_) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_IN_PROGRESS),
        {});
    return;
  }
  std::string script = LoadSyncWorkerScript();
  if (script.empty()) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_CLOUDFLARE_NO_SCRIPT),
        {});
    return;
  }
  // The chain comes first: the server is deployed with it as its owner, so
  // from its first request it serves only this chain, its profiles and the
  // friends it invites.
  const Seed seed = GenerateSeed();
  const std::string owner = GetChainId(DeriveAuthKey(seed));
  deployer_ = std::make_unique<CloudflareDeployer>(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      token, std::move(script));
  server_setup_ =
      l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_CLOUDFLARE_CONNECTING);
  NotifyObservers();
  deployer_->Deploy(
      owner, push_relay,
      base::BindRepeating(
          [](base::WeakPtr<CompassSyncService> self, const std::string& line) {
            if (self) {
              self->server_setup_ = line;
              self->NotifyObservers();
            }
          },
          weak_factory_.GetWeakPtr()),
      base::BindOnce(
          [](base::WeakPtr<CompassSyncService> self, Seed seed,
             StartCallback callback, CloudflareDeployer::Result result) {
            if (!self) {
              return;
            }
            base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
                FROM_HERE, std::move(self->deployer_));
            if (result.error != CloudflareDeployer::Error::kNone ||
                !result.deployment) {
              self->server_setup_.clear();
              self->NotifyObservers();
              std::move(callback).Run(
                  false, CloudflareDeployer::Describe(result), {});
              return;
            }
            const CloudflareDeployment& d = *result.deployment;
            self->prefs_->SetDict(prefs::kCloudflare,
                                  base::DictValue()
                                      .Set("account_id", d.account_id)
                                      .Set("script", d.script_name)
                                      .Set("subdomain", d.subdomain));
            self->server_setup_ =
                l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_CLOUDFLARE_STARTING);
            self->NotifyObservers();
            self->StartNewChainWithSeed(
                d.server_url, seed,
                base::BindOnce(
                    [](base::WeakPtr<CompassSyncService> self,
                       StartCallback callback, bool ok, std::string error,
                       std::vector<std::string> words) {
                      if (self) {
                        self->server_setup_.clear();
                        self->NotifyObservers();
                      }
                      std::move(callback).Run(ok, std::move(error),
                                              std::move(words));
                    },
                    self, std::move(callback)));
          },
          weak_factory_.GetWeakPtr(), seed, std::move(callback)));
}
void CompassSyncService::GetServerUpdate(ServerUpdateCallback callback) {
  const GURL url = GetServerUrl();
  const int latest = LoadSyncWorkerVersion();
  AccessClient* client = GetAccessClient();
  // Only servers at the address Compass gives the ones it sets up.
  if (!client || latest <= 0 || !CloudflareServerNameOf(url)) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  client->GetServerInfo(base::BindOnce(
      [](ServerUpdateCallback callback, int latest,
         std::optional<ServerInfo> info) {
        // Another kind of server at such an address: not Compass's to
        // update. One from before versions has no kind, and is 1.
        if (!info || (!info->kind.empty() && info->kind != "cloudflare")) {
          std::move(callback).Run(std::nullopt);
          return;
        }
        const int current = info->kind.empty() ? 1 : info->version;
        if (current >= latest) {
          std::move(callback).Run(std::nullopt);
          return;
        }
        std::move(callback).Run(ServerUpdate{current, latest});
      },
      std::move(callback), latest));
}

void CompassSyncService::UpdateServer(const std::string& access_token,
                                      DoneCallback callback) {
  if (!seed_ || !IsChainRunning()) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_NOT_RUNNING));
    return;
  }
  if (deployer_ || cloudflare_sign_in_) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_CLOUDFLARE_BUSY));
    return;
  }
  const std::string token(
      base::TrimWhitespaceASCII(access_token, base::TRIM_ALL));
  if (!token.empty()) {
    UpdateServerWithToken(token, std::move(callback));
    return;
  }
  cloudflare_sign_in_ = std::make_unique<CloudflareSignIn>(
      profile_, profile_->GetDefaultStoragePartition()
                    ->GetURLLoaderFactoryForBrowserProcess());
  server_setup_ = l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_CLOUDFLARE_SIGN_IN);
  NotifyObservers();
  cloudflare_sign_in_->Start(base::BindOnce(
      [](base::WeakPtr<CompassSyncService> self, DoneCallback callback,
         std::optional<std::string> token, std::string error) {
        if (!self) {
          return;
        }
        base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
            FROM_HERE, std::move(self->cloudflare_sign_in_));
        self->server_setup_.clear();
        if (!token) {
          self->NotifyObservers();
          std::move(callback).Run(false, std::move(error));
          return;
        }
        self->UpdateServerWithToken(*token, std::move(callback));
      },
      weak_factory_.GetWeakPtr(), std::move(callback)));
}

void CompassSyncService::UpdateServerWithToken(const std::string& access_token,
                                               DoneCallback callback) {
  const std::optional<CloudflareServerName> name =
      CloudflareServerNameOf(GetServerUrl());
  std::string script = LoadSyncWorkerScript();
  const int latest = LoadSyncWorkerVersion();
  if (!name || script.empty() || latest <= 0) {
    std::move(callback).Run(
        false,
        l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_CLOUDFLARE_CANT_UPDATE));
    return;
  }
  deployer_ = std::make_unique<CloudflareDeployer>(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      access_token, std::move(script));
  server_setup_ =
      l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_CLOUDFLARE_CONNECTING);
  NotifyObservers();
  deployer_->Update(
      name->script, name->subdomain, latest,
      base::BindRepeating(
          [](base::WeakPtr<CompassSyncService> self, const std::string& line) {
            if (self) {
              self->server_setup_ = line;
              self->NotifyObservers();
            }
          },
          weak_factory_.GetWeakPtr()),
      base::BindOnce(
          [](base::WeakPtr<CompassSyncService> self, DoneCallback callback,
             CloudflareDeployer::Result result) {
            if (!self) {
              return;
            }
            base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
                FROM_HERE, std::move(self->deployer_));
            self->server_setup_.clear();
            self->NotifyObservers();
            if (result.error != CloudflareDeployer::Error::kNone) {
              std::move(callback).Run(false,
                                      CloudflareDeployer::Describe(result));
              return;
            }
            // Where it is, for a device that didn't set it up.
            if (result.deployment) {
              self->prefs_->SetDict(
                  prefs::kCloudflare,
                  base::DictValue()
                      .Set("account_id", result.deployment->account_id)
                      .Set("script", result.deployment->script_name)
                      .Set("subdomain", result.deployment->subdomain));
            }
            std::move(callback).Run(true, std::string());
          },
          weak_factory_.GetWeakPtr(), std::move(callback)));
}

void CompassSyncService::JoinWithInvite(const std::string& invite_link,
                                        StartCallback callback) {
  if (HasSeed() || left_) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_ALREADY_RESTART),
        {});
    return;
  }
  const std::optional<InviteLink> link = ParseInviteLink(invite_link);
  if (!link) {
    std::move(callback).Run(
        false,
        l10n_util::GetStringFUTF8(
            IDS_COMPASS_SYNC_INVITE_LINK_INVALID,
            u"https://compass-sync.example.workers.dev/invite#\u2026"),
        {});
    return;
  }
  if (login_ || setup_client_ || deployer_ || invite_client_) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SETUP_IN_PROGRESS),
        {});
    return;
  }
  // The new chain joins the server's list with the code first, so its
  // first sync request is let in.
  const Seed seed = GenerateSeed();
  invite_client_ = std::make_unique<AccessClient>(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      link->server_url);
  invite_client_->Join(
      MakeAccessToken(DeriveAuthKey(seed), base::Time::Now()), link->code,
      base::BindOnce(
          [](base::WeakPtr<CompassSyncService> self, GURL url, Seed seed,
             StartCallback callback, AccessClient::Error error) {
            if (!self) {
              return;
            }
            base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
                FROM_HERE, std::move(self->invite_client_));
            if (error != AccessClient::Error::kNone) {
              std::move(callback).Run(false, AccessClient::Describe(error),
                                      {});
              return;
            }
            self->StartNewChainWithSeed(url, seed, std::move(callback));
          },
          weak_factory_.GetWeakPtr(), link->server_url, seed,
          std::move(callback)));
}

AccessClient* CompassSyncService::GetAccessClient() {
  if (!seed_ || !IsChainRunning()) {
    return nullptr;
  }
  const GURL url = GetServerUrl();
  if (!access_client_ || access_client_->server_url() != url) {
    access_client_ = std::make_unique<AccessClient>(
        profile_->GetDefaultStoragePartition()
            ->GetURLLoaderFactoryForBrowserProcess(),
        url);
  }
  return access_client_.get();
}

void CompassSyncService::GetServerPeople(PeopleCallback callback) {
  AccessClient* client = GetAccessClient();
  const std::optional<std::string> token =
      client ? credentials_->MakeToken(base::Time::Now()) : std::nullopt;
  if (!token) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  client->List(*token, base::BindOnce(
                           [](PeopleCallback callback,
                              std::optional<ServerPeople> people,
                              AccessClient::Error error) {
                             // A server without a list, a friend's chain,
                             // or no answer: nothing to show.
                             std::move(callback).Run(std::move(people));
                           },
                           std::move(callback)));
}

void CompassSyncService::InviteFriend(const std::string& name,
                                      InviteCallback callback) {
  AccessClient* client = GetAccessClient();
  const std::optional<std::string> token =
      client ? credentials_->MakeToken(base::Time::Now()) : std::nullopt;
  if (!token) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_NOT_RUNNING),
        std::string());
    return;
  }
  std::string trimmed(base::TrimWhitespaceASCII(name, base::TRIM_ALL));
  client->CreateInvite(
      *token, trimmed,
      base::BindOnce(
          [](InviteCallback callback, std::optional<std::string> link,
             AccessClient::Error error) {
            if (!link) {
              std::move(callback).Run(false, AccessClient::Describe(error),
                                      std::string());
              return;
            }
            std::move(callback).Run(true, std::string(), *link);
          },
          std::move(callback)));
}

void CompassSyncService::SetServerPushRelay(bool on, DoneCallback callback) {
  AccessClient* client = GetAccessClient();
  const std::optional<std::string> token =
      client ? credentials_->MakeToken(base::Time::Now()) : std::nullopt;
  if (!token) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_NOT_RUNNING));
    return;
  }
  client->SetPushRelay(
      *token, on,
      base::BindOnce(
          [](DoneCallback callback, AccessClient::Error error) {
            std::move(callback).Run(error == AccessClient::Error::kNone,
                                    AccessClient::Describe(error));
          },
          std::move(callback)));
}

void CompassSyncService::RemoveFromServer(const std::string& target,
                                          DoneCallback callback) {
  AccessClient* client = GetAccessClient();
  const std::optional<std::string> token =
      client ? credentials_->MakeToken(base::Time::Now()) : std::nullopt;
  if (!token || target.empty()) {
    std::move(callback).Run(
        false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_NOT_RUNNING));
    return;
  }
  client->Remove(*token, target,
                 base::BindOnce(
                     [](DoneCallback callback, AccessClient::Error error) {
                       std::move(callback).Run(error == AccessClient::Error::kNone,
                                               AccessClient::Describe(error));
                     },
                     std::move(callback)));
}

void CompassSyncService::CheckServerLogin(
    const GURL& server_url,
    const Seed& seed,
    base::OnceCallback<void(bool needed)> callback) {
  setup_client_ = MakeLoginClient(server_url, DeriveAuthKey(seed));
  setup_client_->GetInfo(base::BindOnce(
      [](base::WeakPtr<CompassSyncService> self, GURL server_url,
         base::OnceCallback<void(bool needed)> callback,
         std::optional<ServerLoginInfo> info, LoginError error) {
        if (!self || !self->setup_client_) {
          return;
        }
        if (info) {
          self->server_login_ = info;
          self->server_login_url_ = server_url;
        }
        if (!info || !info->login) {
          // No sign-in, or no answer (the chain is saved as before; the
          // engine's first request tells).
          base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
              FROM_HERE, std::move(self->setup_client_));
          std::move(callback).Run(false);
          return;
        }
        self->setup_client_->GetAccount(base::BindOnce(
            [](base::WeakPtr<CompassSyncService> self,
               base::OnceCallback<void(bool needed)> callback,
               std::optional<AccountStatus> account, LoginError error) {
              if (!self || !self->setup_client_) {
                return;
              }
              const bool needed = !account || account->login_required;
              if (!needed) {
                // A chain already signed in (its other devices did).
                base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
                    FROM_HERE, std::move(self->setup_client_));
              }
              std::move(callback).Run(needed);
            },
            self, std::move(callback)));
      },
      weak_factory_.GetWeakPtr(), server_url, std::move(callback)));
}

void CompassSyncService::RunLogin(std::unique_ptr<LoginClient> client,
                                  DoneCallback done) {
  CHECK(client);
  login_error_.clear();
  login_ = std::make_unique<LoginFlow>();
  login_->client = std::move(client);
  login_->done = std::move(done);
  NotifyObservers();
  // The server's consent page names the device, as DEVICE_INFO does.
  const syncer::DeviceInfo* local =
      device_info_ && device_info_->GetLocalDeviceInfoProvider()
          ? device_info_->GetLocalDeviceInfoProvider()->GetLocalDeviceInfo()
          : nullptr;
  if (local && !local->client_name().empty()) {
    OnLoginDeviceName(local->client_name());
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&syncer::GetPersonalizableDeviceNameBlocking),
      base::BindOnce(&CompassSyncService::OnLoginDeviceName,
                     weak_factory_.GetWeakPtr()));
}

void CompassSyncService::OnLoginDeviceName(std::string device_name) {
  if (!login_ || login_->started || login_->requested) {
    return;
  }
  login_->requested = true;
  login_->client->StartLogin(
      device_name, base::BindOnce(&CompassSyncService::OnLoginStarted,
                                  weak_factory_.GetWeakPtr()));
}

void CompassSyncService::OnLoginStarted(std::optional<LoginRequest> request,
                                        LoginError error) {
  if (!login_) {
    return;
  }
  if (!request) {
    switch (error) {
      case LoginError::kLoginDisabled:
        // The server stopped asking for sign-in: nothing to do.
        FinishLogin(true, std::string());
        return;
      case LoginError::kNetwork:
        FinishLogin(false, l10n_util::GetStringUTF8(
                               IDS_COMPASS_SYNC_SERVER_UNREACHABLE));
        return;
      case LoginError::kLoginUnavailable:
        FinishLogin(
            false,
            server_login_ && !server_login_->name.empty()
                ? l10n_util::GetStringFUTF8(
                      IDS_COMPASS_SYNC_LOGIN_PROVIDER_UNAVAILABLE,
                      base::UTF8ToUTF16(server_login_->name))
                : l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_LOGIN_UNAVAILABLE));
        return;
      case LoginError::kRateLimited:
        FinishLogin(false, l10n_util::GetStringUTF8(
                               IDS_COMPASS_SYNC_LOGIN_RATE_LIMITED));
        return;
      default:
        FinishLogin(false, l10n_util::GetStringUTF8(
                               IDS_COMPASS_SYNC_LOGIN_START_FAILED));
        return;
    }
  }
  login_->request = std::move(*request);
  login_->started = true;
  VLOG(1) << "[compass-sync] login: waiting for the user (code "
          << login_->request.user_code << ")";
  OpenLoginPage(login_->request.url);
  login_->client->WaitForLogin(
      login_->request.id, login_->request.expires,
      base::BindOnce(&CompassSyncService::OnLoginResult,
                     weak_factory_.GetWeakPtr()));
  NotifyObservers();
}

void CompassSyncService::OnLoginResult(LoginResult result) {
  if (!login_) {
    return;
  }
  switch (result.state) {
    case LoginState::kDone:
      if (seed_ && IsChainRunning()) {
        // The running chain: "Signed in as" at once.
        AccountStatus account;
        account.user = result.user;
        account_ = std::move(account);
      }
      FinishLogin(true, std::string());
      return;
    case LoginState::kDenied:
      FinishLogin(false,
                  l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_LOGIN_DENIED));
      return;
    case LoginState::kExpired:
      FinishLogin(false,
                  l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_LOGIN_EXPIRED));
      return;
    case LoginState::kPending:
    case LoginState::kFailed:
      FinishLogin(
          false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_SERVER_UNREACHABLE));
      return;
  }
}

void CompassSyncService::FinishLogin(bool ok, std::string error) {
  if (!login_) {
    return;
  }
  std::unique_ptr<LoginFlow> flow = std::move(login_);
  VLOG(1) << "[compass-sync] login: "
          << (ok ? std::string("done") : base::StrCat({"failed: ", error}));
  CloseLoginPage(flow->request.url);
  login_error_ = ok ? std::string() : error;
  DoneCallback done = std::move(flow->done);
  // This may run inside the client's callback.
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                             std::move(flow));
  std::move(done).Run(ok, std::move(error));
  NotifyObservers();
}

void CompassSyncService::StartLogin() {
  if (login_) {
    // Again while it runs: the page again (its tab was closed).
    if (login_->started) {
      OpenLoginPage(login_->request.url);
    }
    return;
  }
  if (IsProfileAccount()) {
    // A profile account takes its home's sign-in.
    CompassSyncService* home = FindHome();
    if (home && home != this) {
      home->StartLogin();
      return;
    }
  }
  if (!seed_ || !IsChainRunning()) {
    return;
  }
  if (account_ && !account_->login_required) {
    // Signed in already (a profile account asked): the links.
    if (IsHome()) {
      LinkProfiles(GetServerUrl(), *seed_, /*all=*/true);
    }
    return;
  }
  RunLogin(MakeLoginClient(GetServerUrl(), DeriveAuthKey(*seed_, AccountUuid())),
           base::BindOnce(
               [](base::WeakPtr<CompassSyncService> self, bool ok,
                  std::string error) {
                 if (self && ok) {
                   self->OnChainSignedIn();
                 }
               },
               weak_factory_.GetWeakPtr()));
}

void CompassSyncService::CancelLogin() {
  if (!login_) {
    CompassSyncService* home = IsProfileAccount() ? FindHome() : nullptr;
    if (home && home != this && home->login_) {
      home->CancelLogin();
    }
    return;
  }
  FinishLogin(false, l10n_util::GetStringUTF8(IDS_COMPASS_SYNC_LOGIN_CANCELED));
  // Not an error to show.
  login_error_.clear();
  NotifyObservers();
}

void CompassSyncService::OnChainSignedIn() {
  RefreshLogin(/*force=*/true);
  // The engine backs off after the server's 401s: it tries again now.
  credentials_->RetryNow();
  last_refresh_ = base::TimeTicks();
  TriggerRefresh();
  // The notifier and the quota were refused too.
  notifier_.reset();
  UpdateNotifier();
  last_quota_check_ = base::TimeTicks();
  // The profile accounts take the chain's sign-in (the server may have
  // forgotten their links with it, as revoking does).
  if (IsHome() && seed_) {
    LinkProfiles(GetServerUrl(), *seed_, /*all=*/true);
  }
}

void CompassSyncService::OnLinked() {
  link_requested_ = false;
  if (!account_ || account_->login_required) {
    account_.reset();
    RefreshLogin(/*force=*/true);
  }
  credentials_->RetryNow();
  last_refresh_ = base::TimeTicks();
  TriggerRefresh();
  notifier_.reset();
  UpdateNotifier();
  NotifyObservers();
}

void CompassSyncService::LinkProfileFromHome(const std::string& uuid) {
  if (uuid.empty() || !IsHome()) {
    return;
  }
  {
    ScopedListPrefUpdate pending(prefs_, prefs::kLoginLinksPending);
    if (!pending->contains(uuid)) {
      pending->Append(uuid);
    }
  }
  if (seed_ && IsChainRunning()) {
    LinkProfiles(GetServerUrl(), *seed_, /*all=*/false);
  }
}

void CompassSyncService::LinkProfiles(const GURL& server_url,
                                      const Seed& seed,
                                      bool all) {
  std::set<std::string> uuids;
  for (const base::Value& uuid : prefs_->GetList(prefs::kLoginLinksPending)) {
    if (uuid.is_string() && !uuid.GetString().empty()) {
      uuids.insert(uuid.GetString());
    }
  }
  if (all) {
    for (Profile* profile : GetListableProfiles()) {
      const PrefService* profile_prefs = profile->GetPrefs();
      if (profile != profile_.get() &&
          !profile_prefs->GetString(prefs::kSeed).empty() &&
          profile_prefs->GetBoolean(prefs::kProfileAccount)) {
        uuids.insert(profile_prefs->GetString(prefs::kProfileUuid));
      }
    }
    for (const auto [uuid, dir] : prefs_->GetDict(prefs::kProfileDirs)) {
      uuids.insert(uuid);
    }
    uuids.erase(GetProfileUuid());
  }
  if (uuids.empty() || !server_url.is_valid()) {
    return;
  }
  if (!server_login_ || server_login_url_ != server_url) {
    // Whether the server has sign-in at all, first.
    const int id = next_client_id_++;
    std::unique_ptr<LoginClient> client =
        MakeLoginClient(server_url, DeriveAuthKey(seed));
    LoginClient* raw = client.get();
    oneshot_clients_[id] = std::move(client);
    raw->GetInfo(base::BindOnce(
        [](base::WeakPtr<CompassSyncService> self, int id, GURL server_url,
           Seed seed, bool all, std::optional<ServerLoginInfo> info,
           LoginError error) {
          if (!self) {
            return;
          }
          if (auto it = self->oneshot_clients_.find(id);
              it != self->oneshot_clients_.end()) {
            base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
                FROM_HERE, std::move(it->second));
            self->oneshot_clients_.erase(it);
          }
          if (!info) {
            return;  // No answer: they stay pending.
          }
          self->server_login_ = info;
          self->server_login_url_ = server_url;
          self->LinkProfiles(server_url, seed, all);
        },
        weak_factory_.GetWeakPtr(), id, server_url, seed, all));
    return;
  }
  if (!server_login_->login) {
    // Nothing to link on this server.
    prefs_->ClearPref(prefs::kLoginLinksPending);
    return;
  }
  for (const std::string& uuid : uuids) {
    const int id = next_client_id_++;
    std::unique_ptr<LoginClient> client =
        MakeLoginClient(server_url, DeriveAuthKey(seed));
    LoginClient* raw = client.get();
    oneshot_clients_[id] = std::move(client);
    raw->Link(MakeAccessToken(DeriveAuthKey(seed, uuid), base::Time::Now()),
              base::BindOnce(&CompassSyncService::OnProfileLinked,
                             weak_factory_.GetWeakPtr(), id, uuid));
  }
}

void CompassSyncService::OnProfileLinked(int client_id,
                                         std::string uuid,
                                         LoginError error) {
  if (auto it = oneshot_clients_.find(client_id);
      it != oneshot_clients_.end()) {
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(it->second));
    oneshot_clients_.erase(it);
  }
  VLOG(1) << "[compass-sync] login: link " << uuid << " -> "
          << static_cast<int>(error);
  if (error == LoginError::kNetwork || error == LoginError::kUnauthorized) {
    // Again at the next start, or once the chain has signed in.
    return;
  }
  {
    ScopedListPrefUpdate pending(prefs_, prefs::kLoginLinksPending);
    pending->EraseValue(base::Value(uuid));
  }
  if (error != LoginError::kNone) {
    return;
  }
  for (Profile* profile : GetListableProfiles()) {
    if (profile->GetPrefs()->GetString(prefs::kProfileUuid) != uuid) {
      continue;
    }
    if (CompassSyncService* service =
            CompassSyncServiceFactory::GetForProfileIfExists(profile);
        service && service != this && service->IsProfileAccount()) {
      service->OnLinked();
    }
  }
}

#if BUILDFLAG(IS_ANDROID)
// SyncBridge opens the page from GetStatus().login.url, in the window
// whose sync screen started the sign-in, and closes it.
void CompassSyncService::OpenLoginPage(const GURL& url) {}
void CompassSyncService::CloseLoginPage(const GURL& page_url) {}
#else
void CompassSyncService::OpenLoginPage(const GURL& url) {
  // This profile's window, else any: the page needs no cookies of the
  // profile (the login's id ties it to the chain).
  BrowserWindowInterface* window = nullptr;
  BrowserWindowInterface* any = nullptr;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
          return true;
        }
        if (!any) {
          any = browser;
        }
        if (browser->GetProfile() == profile_.get()) {
          window = browser;
          return false;
        }
        return true;
      });
  if (!window) {
    window = any;
  }
  if (!window) {
    LOG(WARNING) << "Compass sync: no window for the sign-in page";
    return;
  }
  NavigateParams params(window, url, ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
  if (params.navigated_or_inserted_contents) {
    login_tab_ = params.navigated_or_inserted_contents->GetWeakPtr();
  }
}

void CompassSyncService::CloseLoginPage(const GURL& page_url) {
  content::WebContents* contents = login_tab_.get();
  login_tab_.reset();
  if (!contents) {
    return;
  }
  // Only while it still shows the server's pages ("You can return to
  // Compass"): not a tab the user has gone on with.
  const GURL& shown = contents->GetLastCommittedURL();
  if (shown.is_valid() && !url::IsSameOriginWith(shown, page_url)) {
    return;
  }
  if (tabs::TabInterface* tab =
          tabs::TabInterface::MaybeGetFromContents(contents)) {
    tab->Close();
  }
}
#endif

GURL ParseServerUrl(std::string_view text) {
  GURL url(base::TrimWhitespaceASCII(text, base::TRIM_ALL));
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || !url.has_host()) {
    return GURL();
  }
  return url;
}

}  // namespace compass::sync
