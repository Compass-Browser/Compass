// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/updates/update_manifest.h"

#include <string>

#include "base/containers/span.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::updates {
namespace {

// The release key's public half (config/args/release.gn) and a file that
// Sparkle 2.10's sign_update signed with the private half: the Windows
// updater checks the same signatures as Sparkle.
constexpr char kPublicKey[] = "FS3QT5Iu8sEmUjdndH5xmg4neztioz9CxvRmARgzbb0=";
constexpr char kSigned[] = "Compass update test\n";
constexpr char kSignature[] =
    "MoU/zkNiryvBGuj8d+NBEPybC/KmStwnNrQcgOkAxH596nP8ootQaAae6Yrhq05JhOxY4bGGA"
    "pCoOOlNptrbAA==";
constexpr char kSha256[] =
    "3744bb5784dc8ce83045a2a7c6144270bb6616e15c12423c24e5b88e7216dd72";

constexpr char kManifest[] = R"({
  "schema": 1,
  "channel": "beta",
  "win": {
    "version": "20261103.0215",
    "chromium": "156.0.8078.48",
    "commit": "abc1234",
    "date": "2026-11-03T01:15:00Z",
    "url": "https://updates.compassbrowser.org/win/CompassSetup-20261103.0215.exe",
    "size": 20,
    "sha256": "3744BB5784DC8CE83045A2A7C6144270BB6616E15C12423C24E5B88E7216DD72",
    "ed_signature": "sig"
  }
})";

ManifestEntry SignedEntry() {
  ManifestEntry entry;
  entry.version = "20261103.0215";
  entry.size = 20;
  entry.sha256 = kSha256;
  entry.ed_signature = kSignature;
  return entry;
}

base::span<const uint8_t> Bytes(std::string_view text) {
  return base::as_byte_span(text);
}

TEST(UpdateManifestTest, ChannelUrls) {
  EXPECT_EQ("https://updates.compassbrowser.org/beta.json",
            ChannelManifestUrl("beta").spec());
}

TEST(UpdateManifestTest, ParsesThePlatformsEntry) {
  std::optional<ManifestEntry> entry = ParseChannelManifest(kManifest, "win");
  ASSERT_TRUE(entry);
  EXPECT_EQ("20261103.0215", entry->version);
  EXPECT_EQ("156.0.8078.48", entry->chromium);
  EXPECT_EQ(20, entry->size);
  EXPECT_EQ(kSha256, entry->sha256);  // Lowercased.
  EXPECT_FALSE(ParseChannelManifest(kManifest, "mac"));
  EXPECT_FALSE(ParseChannelManifest("not json", "win"));
}

TEST(UpdateManifestTest, InstallersComeOnlyFromTheUpdateServer) {
  std::string json(kManifest);
  std::string other = json;
  other.replace(other.find("https://updates.compassbrowser.org"),
                strlen("https://updates.compassbrowser.org"),
                "https://example.com");
  EXPECT_FALSE(ParseChannelManifest(other, "win"));
  std::string http = json;
  http.replace(http.find("https://"), strlen("https://"), "http://");
  EXPECT_FALSE(ParseChannelManifest(http, "win"));
}

TEST(UpdateManifestTest, InstallersFromCompassGitHubReleases) {
  const std::string server = "https://updates.compassbrowser.org/win/";
  auto with_url_prefix = [&](const std::string& prefix) {
    std::string json(kManifest);
    json.replace(json.find(server), server.size(), prefix);
    return ParseChannelManifest(json, "win");
  };
  std::optional<ManifestEntry> entry = with_url_prefix(
      "https://github.com/Compass-Browser/Compass/releases/download/"
      "v20261103.0215/");
  ASSERT_TRUE(entry);
  EXPECT_EQ(
      "https://github.com/Compass-Browser/Compass/releases/download/"
      "v20261103.0215/CompassSetup-20261103.0215.exe",
      entry->url.spec());
  // Another repository's releases, or anything else on github.com, isn't.
  EXPECT_FALSE(with_url_prefix(
      "https://github.com/someone/Compass/releases/download/v1/"));
  EXPECT_FALSE(with_url_prefix(
      "https://github.com/Compass-Browser/Compass/archive/"));
  EXPECT_FALSE(with_url_prefix(
      "https://github.com/Compass-Browser/Compass/releases/download/../../"
      "../someone/x/releases/download/v1/"));
  EXPECT_FALSE(with_url_prefix(
      "http://github.com/Compass-Browser/Compass/releases/download/v1/"));
}

// Addresses that only look like the two places installers come from.
TEST(UpdateManifestTest, LookalikeAddressesAreRefused) {
  const std::string server = "https://updates.compassbrowser.org/win/";
  for (const char* prefix : {
           "https://updates.compassbrowser.org.example.com/win/",
           "https://updates.compassbrowser.org@example.com/win/",
           "https://updates.compassbrowser.org:pw@example.com/win/",
           "https://updates.compassbrowser.org:8443/win/",
           "https://example.com/updates.compassbrowser.org/win/",
           "https://example.com\\\\@updates.compassbrowser.org/win/",
           "https://xn--updates-compassbrowser.org/win/",
           "//updates.compassbrowser.org/win/",
           "file:///win/",
           "javascript://updates.compassbrowser.org/win/",
           "https://github.com.example.com/Compass-Browser/Compass/releases/"
           "download/v1/",
           "https://github.com@example.com/Compass-Browser/Compass/releases/"
           "download/v1/",
           "https://github.com:8443/Compass-Browser/Compass/releases/download/"
           "v1/",
           "https://raw.githubusercontent.com/Compass-Browser/Compass/releases/"
           "download/v1/",
           "https://github.com/Compass-Browser/Compass-evil/releases/download/"
           "v1/",
           "https://github.com/Compass-Browser/Compass/releases/download/"
           "%2e%2e/"
           "%2e%2e/%2e%2e/%2e%2e/someone/x/releases/download/v1/",
           "https://github.com/Compass-Browser/Compass/releases/download/..\\\\"
           "..\\\\..\\\\..\\\\someone/x/releases/download/v1/",
       }) {
    std::string json(kManifest);
    json.replace(json.find(server), server.size(), prefix);
    ASSERT_NE(json, kManifest);
    EXPECT_FALSE(ParseChannelManifest(json, "win")) << prefix;
  }
}

// Without a signature, or with one of another shape, nothing verifies: a
// manifest alone (which isn't signed) can't get a file run.
TEST(UpdateManifestTest, NothingVerifiesWithoutASignature) {
  for (const char* signature :
       {"", "sig", "AAAA", "MoU/zkNiryvBGuj8d+NBEPyb"}) {
    ManifestEntry entry = SignedEntry();
    entry.ed_signature = signature;
    EXPECT_FALSE(VerifyDownload(Bytes(kSigned), entry, kPublicKey))
        << signature;
  }
  EXPECT_FALSE(VerifyDownload(Bytes(kSigned), SignedEntry(), ""));
  std::string unsigned_json(kManifest);
  unsigned_json.replace(unsigned_json.find("ed_signature"),
                        strlen("ed_signature"), "no_signature");
  EXPECT_FALSE(ParseChannelManifest(unsigned_json, "win"));
}

TEST(UpdateManifestTest, NewerVersions) {
  EXPECT_TRUE(IsNewerVersion("20261103.0215", "20261102.2359"));
  EXPECT_TRUE(IsNewerVersion("20261103.1000", "20261103.0215"));
  EXPECT_FALSE(IsNewerVersion("20261103.0215", "20261103.0215"));
  EXPECT_FALSE(IsNewerVersion("20261102.0000", "20261103.0215"));
  // A dev build has no Compass version: nothing is newer.
  EXPECT_FALSE(IsNewerVersion("20261103.0215", ""));
  EXPECT_FALSE(IsNewerVersion("bad", "20261103.0215"));
}

// A manifest with an x64 entry at |win| and an arm64 one at |arm64|, each
// left out when empty.
std::string WindowsManifest(std::string_view win, std::string_view arm64) {
  auto entry = [](std::string_view version, std::string_view file) {
    return std::string(R"({"version": ")") + std::string(version) +
           R"(", "url": "https://updates.compassbrowser.org/win/)" +
           std::string(file) +
           R"(", "size": 20, "sha256": ")" + kSha256 +
           R"(", "ed_signature": "sig"})";
  };
  std::string json = R"({"schema": 1, "channel": "canary")";
  if (!win.empty()) {
    json += R"(, "win": )" + entry(win, "CompassSetup.exe");
  }
  if (!arm64.empty()) {
    json += R"(, "win-arm64": )" + entry(arm64, "CompassSetup-arm64.exe");
  }
  return json + "}";
}

std::string PickedFile(std::string_view json, std::string_view running,
                       WindowsCpu cpu) {
  std::optional<ManifestEntry> entry = PickWindowsUpdate(json, running, cpu);
  return entry ? entry->url.ExtractFileName() : "none";
}

TEST(UpdateManifestTest, X64BuildsReadTheX64Entry) {
  const std::string json = WindowsManifest("20261210.0900", "20261210.0900");
  EXPECT_EQ("CompassSetup.exe",
            PickedFile(json, "20261209.0030", WindowsCpu::kX64));
  EXPECT_EQ("none", PickedFile(json, "20261210.0900", WindowsCpu::kX64));
  EXPECT_EQ("none", PickedFile(WindowsManifest("", "20261210.0900"),
                               "20261209.0030", WindowsCpu::kX64));
}

TEST(UpdateManifestTest, Arm64BuildsReadOnlyTheArm64Entry) {
  EXPECT_EQ("CompassSetup-arm64.exe",
            PickedFile(WindowsManifest("20261210.0900", "20261210.0900"),
                       "20261209.0030", WindowsCpu::kArm64));
  // Never back to x64 (emulated) when arm64 has nothing newer.
  EXPECT_EQ("none",
            PickedFile(WindowsManifest("20261211.0900", "20261209.0030"),
                       "20261209.0030", WindowsCpu::kArm64));
  EXPECT_EQ("none", PickedFile(WindowsManifest("20261210.0900", ""),
                               "20261209.0030", WindowsCpu::kArm64));
}

TEST(UpdateManifestTest, X64OnArmMovesToArm64) {
  EXPECT_EQ("CompassSetup-arm64.exe",
            PickedFile(WindowsManifest("20261210.0900", "20261210.0900"),
                       "20261209.0030", WindowsCpu::kX64OnArm64));
  // Releases before arm64 builds: x64 updates as before.
  EXPECT_EQ("CompassSetup.exe",
            PickedFile(WindowsManifest("20261210.0900", ""), "20261209.0030",
                       WindowsCpu::kX64OnArm64));
  // An arm64 entry that isn't newer doesn't hold back x64's.
  EXPECT_EQ("CompassSetup.exe",
            PickedFile(WindowsManifest("20261210.0900", "20261208.0900"),
                       "20261209.0030", WindowsCpu::kX64OnArm64));
  EXPECT_EQ("none",
            PickedFile(WindowsManifest("20261209.0030", "20261209.0030"),
                       "20261209.0030", WindowsCpu::kX64OnArm64));
}

TEST(UpdateManifestTest, VerifiesSparkleSignatures) {
  EXPECT_TRUE(VerifyDownload(Bytes(kSigned), SignedEntry(), kPublicKey));
}

TEST(UpdateManifestTest, RejectsTamperedDownloads) {
  // Same size, one byte changed: the hash catches it.
  EXPECT_FALSE(VerifyDownload(Bytes("Compass update tesT\n"), SignedEntry(),
                              kPublicKey));
  // Wrong size.
  EXPECT_FALSE(VerifyDownload(Bytes("Compass"), SignedEntry(), kPublicKey));
  // A hash that matches but a signature that doesn't.
  ManifestEntry forged = SignedEntry();
  forged.ed_signature = std::string(kSignature).replace(0, 4, "AAAA");
  EXPECT_FALSE(VerifyDownload(Bytes(kSigned), forged, kPublicKey));
  // Another key.
  EXPECT_FALSE(VerifyDownload(Bytes(kSigned), SignedEntry(),
                              "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="));
}

}  // namespace
}  // namespace compass::updates
