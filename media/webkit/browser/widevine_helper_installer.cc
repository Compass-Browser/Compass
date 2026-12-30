// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/widevine_helper_installer.h"

#include <algorithm>
#include <array>
#include <utility>

#include "base/command_line.h"
#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "base/version.h"
#include "chrome/browser/browser_process.h"
#include "chrome/common/chrome_paths.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/media/webkit/widevine_helper_json.h"
#include "components/prefs/pref_service.h"
#include "crypto/hash.h"
#include "net/base/load_flags.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "third_party/zlib/google/zip.h"

namespace compass::webkit {

namespace {

constexpr base::FilePath::CharType kFolder[] =
    FILE_PATH_LITERAL("Compass Audio Player");
constexpr base::FilePath::CharType kProgram[] =
    FILE_PATH_LITERAL("compass_widevine_helper.exe");
// Not a version, so never taken for an installed one.
constexpr base::FilePath::CharType kStaging[] = FILE_PATH_LITERAL("staging");

// Development: another server for the same file (the hash stays).
constexpr char kServerSwitch[] = "compass-widevine-helper-url";

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("compass_widevine_helper", R"(
        semantics {
          sender: "Compass audio player"
          description:
            "Downloads the separate player for protected audio on sites that "
            "refuse the browser's own Widevine (Windows)."
          trigger:
            "The user agrees to the download on such a site; afterwards, a "
            "newer version when the player is used."
          data: "None: a plain GET of the player's archive."
          destination: OTHER
          destination_other: "Compass's server, assets.compassbrowser.org."
        }
        policy {
          cookies_allowed: NO
          setting: "Asked before the first download; the site's information "
                   "popup turns the player off."
          policy_exception_justification: "Not implemented."
        })");

constexpr base::TaskTraits kFileTraits = {
    base::MayBlock(), base::TaskPriority::USER_VISIBLE,
    base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN};

bool PrepareFolder(const base::FilePath& staging) {
  return base::DeletePathRecursively(staging) &&
         base::CreateDirectory(staging.DirName());
}

bool Matches(const base::FilePath& path, const WidevineHelperPackage& package) {
  base::File file(path, base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (!file.IsValid() || file.GetLength() != package.size) {
    return false;
  }
  std::array<uint8_t, crypto::hash::kSha256Size> digest;
  if (!crypto::hash::HashFile(crypto::hash::HashKind::kSha256, &file, digest)) {
    return false;
  }
  return base::ToLowerASCII(base::HexEncode(digest)) == package.sha256;
}

// Every version but `keep`. One still running can't be deleted on Windows:
// it goes the next time.
void DeleteOtherVersions(const base::FilePath& folder,
                         const std::string& keep) {
  base::FileEnumerator versions(folder, /*recursive=*/false,
                                base::FileEnumerator::DIRECTORIES);
  for (base::FilePath path = versions.Next(); !path.empty();
       path = versions.Next()) {
    if (path.BaseName() != base::FilePath::FromASCII(keep)) {
      base::DeletePathRecursively(path);
    }
  }
}

// Checks the download, unpacks it beside the installed versions, and only
// then gives it its name: a version's folder is always whole.
bool CheckAndInstall(const base::FilePath& download,
                     const WidevineHelperPackage& package,
                     const base::FilePath& folder) {
  const base::FilePath staging = folder.Append(kStaging);
  const base::FilePath destination = folder.AppendASCII(package.version);
  bool ok = Matches(download, package);
  if (!ok) {
    LOG(ERROR) << "Widevine helper: the download isn't this Compass's";
  } else if (!base::CreateDirectory(staging) ||
             !zip::Unzip(download, staging) ||
             !base::PathExists(staging.Append(kProgram)) ||
             !base::DeletePathRecursively(destination) ||
             !base::Move(staging, destination)) {
    PLOG(ERROR) << "Widevine helper: can't install it";
    ok = false;
  }
  base::DeleteFile(download);
  base::DeletePathRecursively(staging);
  if (ok) {
    DeleteOtherVersions(folder, package.version);
  }
  return ok;
}

}  // namespace

std::optional<WidevineHelperPackage> ParseWidevineHelperPackage(
    std::string_view json) {
  std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!dict) {
    return std::nullopt;
  }
  const std::string* version = dict->FindString("version");
  const std::string* min_version = dict->FindString("min_version");
  const std::string* url = dict->FindString("url");
  const std::string* sha256 = dict->FindString("sha256");
  const std::optional<double> size = dict->FindDouble("size");
  if (!version || !min_version || !url || !sha256 || !size || *size <= 0 ||
      sha256->size() != 64 || !base::Version(*version).IsValid() ||
      !base::Version(*min_version).IsValid()) {
    return std::nullopt;
  }
  WidevineHelperPackage package;
  package.version = *version;
  package.min_version = *min_version;
  package.url = GURL(*url);
  package.size = static_cast<int64_t>(*size);
  package.sha256 = base::ToLowerASCII(*sha256);
  if (!package.url.SchemeIs(url::kHttpsScheme)) {
    return std::nullopt;
  }
  return package;
}

struct WidevineHelperInstaller::Job {
  std::vector<ResultCallback> done;
  std::vector<ProgressCallback> progress;
  std::unique_ptr<network::SimpleURLLoader> loader;
};

// static
WidevineHelperInstaller& WidevineHelperInstaller::Get() {
  static base::NoDestructor<WidevineHelperInstaller> installer(
      g_browser_process->local_state(),
      g_browser_process->shared_url_loader_factory(),
      [] {
        std::optional<WidevineHelperPackage> package =
            ParseWidevineHelperPackage(kWidevineHelperJson);
        CHECK(package) << "browser/widevine_helper.json doesn't parse";
        const GURL server(
            base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                kServerSwitch));
        if (server.is_valid()) {
          package->url = server;
        }
        return std::move(*package);
      }(),
      [] {
        base::FilePath user_data;
        base::PathService::Get(chrome::DIR_USER_DATA, &user_data);
        return user_data.Append(kFolder);
      }());
  return *installer;
}

WidevineHelperInstaller::WidevineHelperInstaller(
    PrefService* local_state,
    scoped_refptr<network::SharedURLLoaderFactory> loader,
    WidevineHelperPackage package,
    base::FilePath folder)
    : local_state_(local_state),
      url_loader_factory_(std::move(loader)),
      package_(std::move(package)),
      folder_(std::move(folder)) {}

WidevineHelperInstaller::~WidevineHelperInstaller() = default;

std::string WidevineHelperInstaller::InstalledVersion() const {
  return local_state_->GetString(prefs::kWidevineHelperVersion);
}

base::FilePath WidevineHelperInstaller::InstalledProgram() const {
  // From Local State, which could say anything: a version is only digits and
  // dots, so it stays in the folder.
  const base::Version installed(InstalledVersion());
  if (!installed.IsValid() ||
      installed.CompareTo(base::Version(package_.min_version)) < 0) {
    return base::FilePath();
  }
  return folder_.AppendASCII(installed.GetString()).Append(kProgram);
}

bool WidevineHelperInstaller::IsAllowed() const {
  return local_state_->GetBoolean(prefs::kWidevineHelperAllowed);
}

void WidevineHelperInstaller::Allow() {
  local_state_->SetBoolean(prefs::kWidevineHelperAllowed, true);
}

void WidevineHelperInstaller::Install(ResultCallback done,
                                      ProgressCallback progress) {
  if (!IsAllowed()) {
    std::move(done).Run(Result::kFailed);
    return;
  }
  const bool start = !job_;
  if (start) {
    job_ = std::make_unique<Job>();
  }
  job_->done.push_back(std::move(done));
  if (progress) {
    job_->progress.push_back(std::move(progress));
  }
  if (start) {
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, kFileTraits,
        base::BindOnce(&PrepareFolder, folder_.Append(kStaging)),
        base::BindOnce(&WidevineHelperInstaller::Download,
                       job_factory_.GetWeakPtr()));
  }
}

void WidevineHelperInstaller::Cancel() {
  if (job_) {
    Finish(Result::kCancelled);
  }
}

void WidevineHelperInstaller::UpdateIfOlder() {
  const base::Version installed(InstalledVersion());
  if (tried_update_ || job_ || !IsAllowed() || !installed.IsValid() ||
      installed.CompareTo(base::Version(package_.version)) >= 0) {
    return;
  }
  tried_update_ = true;
  VLOG(1) << "Widevine helper: updating " << installed << " to "
          << package_.version;
  Install(base::DoNothing(), ProgressCallback());
}

void WidevineHelperInstaller::CheckInstalled() {
  const base::FilePath program = InstalledProgram();
  if (program.empty()) {
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kFileTraits, base::BindOnce(&base::PathExists, program),
      base::BindOnce(
          [](base::WeakPtr<WidevineHelperInstaller> self,
             const base::FilePath& program, bool exists) {
            if (self && !exists && self->InstalledProgram() == program) {
              self->local_state_->ClearPref(prefs::kWidevineHelperVersion);
            }
          },
          weak_factory_.GetWeakPtr(), program));
}

void WidevineHelperInstaller::Download(bool prepared) {
  if (!prepared) {
    Finish(Result::kFailed);
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = package_.url;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  // It's kept unpacked, not in the cache too.
  request->load_flags = net::LOAD_DISABLE_CACHE;
  job_->loader = network::SimpleURLLoader::Create(std::move(request),
                                                  kTrafficAnnotation);
  job_->loader->SetRetryOptions(
      2, network::SimpleURLLoader::RETRY_ON_NETWORK_CHANGE);
  job_->loader->SetOnDownloadProgressCallback(
      base::BindRepeating(&WidevineHelperInstaller::OnProgress,
                          job_factory_.GetWeakPtr()));
  job_->loader->DownloadToTempFile(
      url_loader_factory_.get(),
      base::BindOnce(&WidevineHelperInstaller::OnDownloaded,
                     job_factory_.GetWeakPtr()),
      package_.size);
}

void WidevineHelperInstaller::OnProgress(uint64_t bytes) {
  const int64_t received =
      std::min(static_cast<int64_t>(bytes), package_.size);
  // A copy: a callback can cancel.
  const std::vector<ProgressCallback> callbacks = job_->progress;
  for (const ProgressCallback& callback : callbacks) {
    callback.Run(received, package_.size);
  }
}

void WidevineHelperInstaller::OnDownloaded(base::FilePath download) {
  if (download.empty()) {
    LOG(ERROR) << "Widevine helper: the download failed ("
               << job_->loader->NetError() << ")";
    Finish(Result::kFailed);
    return;
  }
  job_->loader.reset();
  // Past here Cancel() no longer stops the files being written, only what
  // follows: the version isn't recorded, and the next install replaces it.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kFileTraits,
      base::BindOnce(&CheckAndInstall, download, package_, folder_),
      base::BindOnce(&WidevineHelperInstaller::OnInstalled,
                     job_factory_.GetWeakPtr()));
}

void WidevineHelperInstaller::OnInstalled(bool ok) {
  if (ok) {
    local_state_->SetString(prefs::kWidevineHelperVersion, package_.version);
    VLOG(1) << "Widevine helper: installed " << package_.version;
  }
  Finish(ok ? Result::kInstalled : Result::kFailed);
}

void WidevineHelperInstaller::Finish(Result result) {
  job_factory_.InvalidateWeakPtrs();
  // Gone first: a callback can install again.
  std::unique_ptr<Job> job = std::move(job_);
  for (ResultCallback& done : job->done) {
    std::move(done).Run(result);
  }
}

}  // namespace compass::webkit
