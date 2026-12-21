// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/whats_new/whats_new.h"

#include <algorithm>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/no_destructor.h"
#include "chrome/browser/browser_process.h"
#include "compass/browser/updates/update_hooks.h"
#include "components/prefs/pref_service.h"
#include "net/base/load_flags.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"

namespace compass::whats_new {
namespace {

// Out of startup's way.
constexpr base::TimeDelta kFirstFetchDelay = base::Seconds(20);
// The notes are written after a release ships.
constexpr base::TimeDelta kRetryDelay = base::Hours(1);
// The file keeps the latest 40 releases (about 45 KB).
constexpr size_t kMaxNotesSize = 512 * 1024;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("compass_whats_new", R"(
        semantics {
          sender: "Compass What's new"
          description:
            "After Compass updates, it downloads the release notes of its "
            "platform, to say what's new in the sidebar and on "
            "compass://whats-new."
          trigger:
            "Twenty seconds after the first launch of a new version, then "
            "every hour until the new version's notes are out; and when "
            "compass://whats-new opens without them."
          data: "None: a plain GET of the platform's notes."
          destination: OTHER
          destination_other: "compassbrowser.org, Compass's website."
        }
        policy {
          cookies_allowed: NO
          setting:
            "Settings > About > Show updates in the sidebar turns the card "
            "off; the notes are still fetched after an update."
          policy_exception_justification: "Not implemented."
        })");

// Dev builds have no version: runs as this one, to try the card
// (docs/design/whats-new.md, "Trying it").
constexpr char kVersionSwitch[] = "compass-whats-new-version";

WhatsNew* g_for_testing = nullptr;

bool HasRelease(const std::vector<Release>& releases,
                const std::string& version) {
  return std::ranges::contains(releases, version, &Release::version);
}

}  // namespace

WhatsNew::Notes::Notes() = default;
WhatsNew::Notes::Notes(Notes&&) = default;
WhatsNew::Notes& WhatsNew::Notes::operator=(Notes&&) = default;
WhatsNew::Notes::~Notes() = default;

// static
WhatsNew& WhatsNew::Get() {
  if (g_for_testing) {
    return *g_for_testing;
  }
  static base::NoDestructor<WhatsNew> whats_new(
      updates::CompassVersion().empty()
          ? base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                kVersionSwitch)
          : updates::CompassVersion(),
      nullptr);
  return *whats_new;
}

// static
void WhatsNew::SetForTesting(WhatsNew* whats_new) {
  g_for_testing = whats_new;
}

WhatsNew::WhatsNew(
    std::string version,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory)
    : version_(std::move(version)),
      url_loader_factory_(std::move(url_loader_factory)) {
  PrefService* local_state = g_browser_process->local_state();
  if (!local_state || !IsCompassVersion(version_)) {
    return;
  }
  // A run of a newer version than the last run's (none recorded: an
  // install from before the pref, which goes by the version seen below).
  const std::string last_run = local_state->GetString(updates::kLastRunVersionPref);
  local_state->SetString(updates::kLastRunVersionPref, version_);
  const std::string seen =
      local_state->GetString(updates::kWhatsNewSeenVersionPref);
  // A first run, the same version, or an older one (a channel never goes
  // back, but a copy from a backup can): only remember this one.
  if (!IsCompassVersion(seen) || seen >= version_) {
    if (seen != version_) {
      local_state->SetString(updates::kWhatsNewSeenVersionPref, version_);
    }
    return;
  }
  since_ = seen;
  updated_this_run_ =
      IsCompassVersion(last_run) ? last_run < version_ : true;
  fetch_timer_.Start(FROM_HERE, kFirstFetchDelay,
                     base::BindOnce(&WhatsNew::Fetch, base::Unretained(this)));
}

WhatsNew::~WhatsNew() = default;

std::optional<std::string> WhatsNew::CardLead() const {
  if (since_.empty() || !notes_ || IsSeen()) {
    return std::nullopt;
  }
  PrefService* local_state = g_browser_process->local_state();
  if (!local_state ||
      !local_state->GetBoolean(updates::kUpdateSidebarNoticePref)) {
    return std::nullopt;
  }
  // Not before this version's own notes are out: the page would miss them.
  if (!HasRelease(*notes_, version_)) {
    return std::nullopt;
  }
  const std::vector<Release> releases =
      ReleasesBetween(*notes_, since_, version_);
  const Release* release = NewestWithLead(releases);
  if (!release) {
    return std::nullopt;
  }
  return release->lead;
}

void WhatsNew::MarkSeen() {
  PrefService* local_state = g_browser_process->local_state();
  if (!local_state || !IsCompassVersion(version_) || IsSeen()) {
    return;
  }
  local_state->SetString(updates::kWhatsNewSeenVersionPref, version_);
  fetch_timer_.Stop();
  NotifyChanged();
}

void WhatsNew::GetNotes(NotesCallback callback) {
  if (notes_) {
    std::move(callback).Run(BuildNotes());
    return;
  }
  pending_callbacks_.push_back(std::move(callback));
  Fetch();
}

void WhatsNew::FetchNow() {
  fetch_timer_.Stop();
  Fetch();
}

void WhatsNew::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void WhatsNew::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

bool WhatsNew::IsSeen() const {
  PrefService* local_state = g_browser_process->local_state();
  return !local_state ||
         local_state->GetString(updates::kWhatsNewSeenVersionPref) ==
             version_;
}

void WhatsNew::Fetch() {
  if (loader_) {
    return;  // OnDownloaded() answers everyone.
  }
  scoped_refptr<network::SharedURLLoaderFactory> factory =
      url_loader_factory_ ? url_loader_factory_
                          : g_browser_process->shared_url_loader_factory();
  if (!factory) {
    OnDownloaded(std::nullopt);
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = NotesUrl();
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->load_flags = net::LOAD_BYPASS_CACHE | net::LOAD_DISABLE_CACHE;
  loader_ = network::SimpleURLLoader::Create(std::move(request),
                                             kTrafficAnnotation);
  loader_->SetRetryOptions(
      2, network::SimpleURLLoader::RETRY_ON_NETWORK_CHANGE);
  loader_->DownloadToString(
      factory.get(),
      base::BindOnce(
          [](base::WeakPtr<WhatsNew> self,
             std::optional<std::string> body) {
            if (self) {
              self->OnDownloaded(std::move(body));
            }
          },
          weak_factory_.GetWeakPtr()),
      kMaxNotesSize);
}

void WhatsNew::OnDownloaded(std::optional<std::string> body) {
  loader_.reset();
  if (body) {
    if (std::optional<base::Value> json =
            base::JSONReader::Read(*body, base::JSON_PARSE_RFC)) {
      if (std::optional<std::vector<Release>> notes = ParseNotes(*json)) {
        notes_ = std::move(*notes);
      }
    }
  }
  // Again later while the card could still come but this version's notes
  // aren't out (or couldn't be read).
  if (!since_.empty() && !IsSeen() &&
      (!notes_ || !HasRelease(*notes_, version_))) {
    fetch_timer_.Start(FROM_HERE, kRetryDelay,
                       base::BindOnce(&WhatsNew::Fetch,
                                      base::Unretained(this)));
  }
  std::vector<NotesCallback> callbacks = std::move(pending_callbacks_);
  for (NotesCallback& callback : callbacks) {
    std::move(callback).Run(notes_ ? std::optional<Notes>(BuildNotes())
                                   : std::nullopt);
  }
  NotifyChanged();
}

WhatsNew::Notes WhatsNew::BuildNotes() const {
  Notes notes;
  notes.to_version = version_;
  if (!since_.empty()) {
    notes.releases = ReleasesBetween(*notes_, since_, version_);
  }
  if (!notes.releases.empty()) {
    notes.from_version = since_;
  } else {
    // Nothing newer than the version seen: the running release (dev builds:
    // the newest).
    notes.releases = ReleasesBetween(*notes_, "", version_);
  }
  return notes;
}

void WhatsNew::NotifyChanged() {
  for (Observer& observer : observers_) {
    observer.OnWhatsNewChanged();
  }
}

}  // namespace compass::whats_new
