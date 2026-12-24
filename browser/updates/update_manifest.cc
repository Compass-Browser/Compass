// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/updates/update_manifest.h"

#include <vector>

#include "base/base64.h"
#include "base/json/json_reader.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "base/version.h"
#include "crypto/hash.h"
#include "third_party/boringssl/src/include/openssl/curve25519.h"

namespace compass::updates {

GURL ChannelManifestUrl(std::string_view channel) {
  return GURL(std::string(kUpdateServer) + "/" + std::string(channel) +
              ".json");
}

std::optional<ManifestEntry> ParseChannelManifest(std::string_view json,
                                                  std::string_view platform) {
  std::optional<base::Value> root = base::JSONReader::Read(
      json, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  if (!root || !root->is_dict()) {
    return std::nullopt;
  }
  const base::DictValue* entry = root->GetDict().FindDict(platform);
  if (!entry) {
    return std::nullopt;
  }
  const std::string* version = entry->FindString("version");
  const std::string* chromium = entry->FindString("chromium");
  const std::string* url = entry->FindString("url");
  const std::string* sha256 = entry->FindString("sha256");
  const std::string* signature = entry->FindString("ed_signature");
  std::optional<double> size = entry->FindDouble("size");
  if (!version || !url || !sha256 || !signature || !size || *size <= 0) {
    return std::nullopt;
  }
  ManifestEntry out;
  out.version = *version;
  out.chromium = chromium ? *chromium : std::string();
  out.url = GURL(*url);
  if (!out.url.is_valid()) {
    return std::nullopt;
  }
  out.size = static_cast<int64_t>(*size);
  out.sha256 = base::ToLowerASCII(*sha256);
  out.ed_signature = *signature;
  // Installers come from the update server or Compass's GitHub releases only.
  // (Either way they must match the signature, checked before running.)
  const bool from_server =
      out.url.DeprecatedGetOriginAsURL() == GURL(kUpdateServer);
  // GURL has resolved any "..", so the prefix holds for the whole path.
  const bool from_github =
      out.url.spec().starts_with(kGitHubReleaseDownloads);
  if (!out.url.SchemeIs("https") || !(from_server || from_github)) {
    return std::nullopt;
  }
  if (!base::Version(out.version).IsValid() || out.sha256.size() != 64) {
    return std::nullopt;
  }
  return out;
}

bool IsNewerVersion(std::string_view candidate, std::string_view running) {
  base::Version next(candidate);
  base::Version current(running);
  return next.IsValid() && current.IsValid() && next.CompareTo(current) > 0;
}

std::optional<ManifestEntry> PickWindowsUpdate(std::string_view json,
                                               std::string_view running,
                                               WindowsCpu cpu) {
  std::vector<std::string_view> platforms;
  if (cpu != WindowsCpu::kX64) {
    platforms.push_back("win-arm64");
  }
  if (cpu != WindowsCpu::kArm64) {
    platforms.push_back("win");
  }
  for (std::string_view platform : platforms) {
    std::optional<ManifestEntry> entry = ParseChannelManifest(json, platform);
    if (entry && IsNewerVersion(entry->version, running)) {
      return entry;
    }
  }
  return std::nullopt;
}

bool VerifyDownload(base::span<const uint8_t> data,
                    const ManifestEntry& entry,
                    std::string_view public_key_base64) {
  if (static_cast<int64_t>(data.size()) != entry.size) {
    return false;
  }
  std::array<uint8_t, crypto::hash::kSha256Size> digest =
      crypto::hash::Sha256(data);
  if (base::ToLowerASCII(base::HexEncode(digest)) != entry.sha256) {
    return false;
  }
  std::optional<std::vector<uint8_t>> key =
      base::Base64Decode(public_key_base64);
  std::optional<std::vector<uint8_t>> signature =
      base::Base64Decode(entry.ed_signature);
  if (!key || key->size() != 32 || !signature || signature->size() != 64) {
    return false;
  }
  return ED25519_verify(data.data(), data.size(), signature->data(),
                        key->data()) == 1;
}

}  // namespace compass::updates
