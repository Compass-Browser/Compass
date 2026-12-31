// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_MEDIA_WEBKIT_BROWSER_WIDEVINE_HELPER_INSTALLER_H_
#define COMPASS_MEDIA_WEBKIT_BROWSER_WIDEVINE_HELPER_INSTALLER_H_

#include <stdint.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "url/gurl.h"

class PrefService;

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace compass::webkit {

// The helper a Compass build goes with: browser/widevine_helper.json, built
// in, written by tools/widevine_helper.py. The hash makes the server and the
// connection irrelevant: only that exact file is ever installed.
struct WidevineHelperPackage {
  std::string version;  // "1", "2"...
  // The oldest version this Compass can still talk to.
  std::string min_version;
  GURL url;  // A zip of the helper's folder.
  int64_t size = 0;
  std::string sha256;  // Lowercase hex.
};

std::optional<WidevineHelperPackage> ParseWidevineHelperPackage(
    std::string_view json);

// Downloads, checks and installs the Widevine helper (docs/design/
// widevine-helper.md, "Installing it"), in <user data>/Compass Audio
// Player/<version>. Nothing is downloaded until the user agreed once
// (prefs::kWidevineHelperAllowed); then newer versions come by themselves,
// when the helper is used. UI thread only.
class WidevineHelperInstaller {
 public:
  enum class Result { kInstalled, kFailed, kCancelled };
  using ResultCallback = base::OnceCallback<void(Result)>;
  // Bytes downloaded, and in all.
  using ProgressCallback = base::RepeatingCallback<void(int64_t, int64_t)>;

  static WidevineHelperInstaller& Get();

  WidevineHelperInstaller(PrefService* local_state,
                          scoped_refptr<network::SharedURLLoaderFactory> loader,
                          WidevineHelperPackage package,
                          base::FilePath folder);
  ~WidevineHelperInstaller();
  WidevineHelperInstaller(const WidevineHelperInstaller&) = delete;
  WidevineHelperInstaller& operator=(const WidevineHelperInstaller&) = delete;

  // The helper's program, or empty without one this Compass can use.
  base::FilePath InstalledProgram() const;

  int64_t download_size() const { return package_.size; }

  // Whether the user agreed to the download.
  bool IsAllowed() const;
  void Allow();

  // Installs this Compass's version; one download however many ask. Fails
  // at once if it isn't allowed. `progress` can be null.
  void Install(ResultCallback done, ProgressCallback progress);
  // Everyone waiting gets kCancelled.
  void Cancel();
  bool IsInstalling() const { return job_ != nullptr; }

  // The helper is being used: gets this Compass's version if an older one is
  // installed, for the helper's next start.
  void UpdateIfOlder();

  // The program didn't start: forgets it if its file is gone, so that it's
  // installed again.
  void CheckInstalled();

 private:
  struct Job;

  std::string InstalledVersion() const;
  void Download(bool prepared);
  void OnProgress(uint64_t bytes);
  void OnDownloaded(base::FilePath download);
  void OnInstalled(bool ok);
  void Finish(Result result);

  const raw_ptr<PrefService> local_state_;
  const scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  const WidevineHelperPackage package_;
  const base::FilePath folder_;
  std::unique_ptr<Job> job_;
  // An update is tried once per run of Compass.
  bool tried_update_ = false;
  // The job's steps; invalidated as it ends.
  base::WeakPtrFactory<WidevineHelperInstaller> job_factory_{this};
  base::WeakPtrFactory<WidevineHelperInstaller> weak_factory_{this};
};

}  // namespace compass::webkit

#endif  // COMPASS_MEDIA_WEBKIT_BROWSER_WIDEVINE_HELPER_INSTALLER_H_
