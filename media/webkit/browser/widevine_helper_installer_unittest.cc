// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/widevine_helper_installer.h"

#include <optional>
#include <string>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/media/webkit/widevine_helper_json.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "crypto/hash.h"
#include "net/http/http_status_code.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/zlib/google/zip.h"

namespace compass::webkit {
namespace {

using Result = WidevineHelperInstaller::Result;

constexpr char kUrl[] = "https://assets.example/helper.zip";

class WidevineHelperInstallerTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.CreateUniqueTempDir());
    folder_ = dir_.GetPath().AppendASCII("installed");
    prefs_.registry()->RegisterBooleanPref(prefs::kWidevineHelperAllowed,
                                           false);
    prefs_.registry()->RegisterStringPref(prefs::kWidevineHelperVersion, "");
    zip_ = MakeZip("compass_widevine_helper.exe");
    installer_ = MakeInstaller("2");
  }

  std::string MakeZip(const std::string& program) {
    const base::FilePath source = dir_.GetPath().AppendASCII("source");
    const base::FilePath zip = dir_.GetPath().AppendASCII("source.zip");
    base::DeletePathRecursively(source);
    base::CreateDirectory(source.AppendASCII("resources"));
    base::WriteFile(source.AppendASCII(program), "program");
    base::WriteFile(source.AppendASCII("resources").AppendASCII("a"), "a");
    EXPECT_TRUE(zip::Zip(source, zip, /*include_hidden_files=*/true));
    std::string bytes;
    EXPECT_TRUE(base::ReadFileToString(zip, &bytes));
    return bytes;
  }

  std::unique_ptr<WidevineHelperInstaller> MakeInstaller(
      const std::string& version,
      const std::string& min_version = "1") {
    WidevineHelperPackage package;
    package.version = version;
    package.min_version = min_version;
    package.url = GURL(kUrl);
    package.size = zip_.size();
    package.sha256 =
        base::ToLowerASCII(base::HexEncode(crypto::hash::Sha256(zip_)));
    return std::make_unique<WidevineHelperInstaller>(
        &prefs_,
        base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
            &factory_),
        std::move(package), folder_);
  }

  Result Install() {
    base::test::TestFuture<Result> result;
    installer_->Install(result.GetCallback(), {});
    return result.Get();
  }

  base::test::TaskEnvironment task_environment_;
  base::ScopedTempDir dir_;
  base::FilePath folder_;
  TestingPrefServiceSimple prefs_;
  network::TestURLLoaderFactory factory_;
  std::string zip_;
  std::unique_ptr<WidevineHelperInstaller> installer_;
};

TEST_F(WidevineHelperInstallerTest, ThePackageBuiltIn) {
  EXPECT_TRUE(ParseWidevineHelperPackage(kWidevineHelperJson));
  EXPECT_FALSE(ParseWidevineHelperPackage("{}"));
  // Only https, though the hash is what's trusted.
  EXPECT_FALSE(ParseWidevineHelperPackage(
      R"({"version": "1", "min_version": "1", "url": "http://a.example/",
          "size": 1, "sha256": ")" +
      std::string(64, 'a') + R"("})"));
}

TEST_F(WidevineHelperInstallerTest, NothingWithoutTheUsersYes) {
  EXPECT_EQ(Install(), Result::kFailed);
  installer_->UpdateIfOlder();
  EXPECT_EQ(factory_.total_requests(), 0u);
  EXPECT_TRUE(installer_->InstalledProgram().empty());
}

TEST_F(WidevineHelperInstallerTest, Installs) {
  factory_.AddResponse(kUrl, zip_);
  installer_->Allow();
  // Two sites asking are one download.
  base::test::TestFuture<Result> other;
  installer_->Install(other.GetCallback(), {});
  EXPECT_EQ(Install(), Result::kInstalled);
  EXPECT_EQ(other.Get(), Result::kInstalled);
  EXPECT_EQ(factory_.total_requests(), 1u);

  const base::FilePath program = installer_->InstalledProgram();
  EXPECT_EQ(program.DirName(), folder_.AppendASCII("2"));
  EXPECT_TRUE(base::PathExists(program));
  EXPECT_TRUE(base::PathExists(
      program.DirName().AppendASCII("resources").AppendASCII("a")));
  EXPECT_FALSE(base::PathExists(folder_.AppendASCII("staging")));
}

TEST_F(WidevineHelperInstallerTest, RefusesAnythingElse) {
  installer_->Allow();
  // As long, but changed.
  std::string changed = zip_;
  changed.back() ^= 1;
  factory_.AddResponse(kUrl, changed);
  EXPECT_EQ(Install(), Result::kFailed);
  factory_.AddResponse(kUrl, zip_ + "more");
  EXPECT_EQ(Install(), Result::kFailed);
  factory_.AddResponse(kUrl, "", net::HTTP_NOT_FOUND);
  EXPECT_EQ(Install(), Result::kFailed);
  EXPECT_TRUE(installer_->InstalledProgram().empty());
  EXPECT_FALSE(base::PathExists(folder_.AppendASCII("2")));

  // The right file later is taken.
  factory_.AddResponse(kUrl, zip_);
  EXPECT_EQ(Install(), Result::kInstalled);
}

TEST_F(WidevineHelperInstallerTest, RefusesAZipWithoutTheProgram) {
  zip_ = MakeZip("other.exe");
  installer_ = MakeInstaller("2");
  installer_->Allow();
  factory_.AddResponse(kUrl, zip_);
  EXPECT_EQ(Install(), Result::kFailed);
  EXPECT_TRUE(installer_->InstalledProgram().empty());
}

TEST_F(WidevineHelperInstallerTest, Cancel) {
  installer_->Allow();
  base::test::TestFuture<Result> result;
  installer_->Install(result.GetCallback(), {});
  task_environment_.RunUntilIdle();
  EXPECT_EQ(factory_.NumPending(), 1);
  installer_->Cancel();
  EXPECT_EQ(result.Get(), Result::kCancelled);
  EXPECT_FALSE(installer_->IsInstalling());
  task_environment_.RunUntilIdle();
  EXPECT_TRUE(installer_->InstalledProgram().empty());

  factory_.AddResponse(kUrl, zip_);
  EXPECT_EQ(Install(), Result::kInstalled);
}

TEST_F(WidevineHelperInstallerTest, UpdatesAnOlderOneOnce) {
  factory_.AddResponse(kUrl, zip_);
  installer_->Allow();
  ASSERT_EQ(Install(), Result::kInstalled);
  installer_->UpdateIfOlder();
  EXPECT_FALSE(installer_->IsInstalling());

  // The next Compass: the old one plays until the new one is there.
  installer_ = MakeInstaller("3");
  EXPECT_EQ(installer_->InstalledProgram().DirName(),
            folder_.AppendASCII("2"));
  installer_->UpdateIfOlder();
  EXPECT_TRUE(installer_->IsInstalling());
  task_environment_.RunUntilIdle();
  EXPECT_EQ(installer_->InstalledProgram().DirName(),
            folder_.AppendASCII("3"));
  EXPECT_FALSE(base::PathExists(folder_.AppendASCII("2")));
}

TEST_F(WidevineHelperInstallerTest, OneTooOldIsntUsed) {
  prefs_.SetString(prefs::kWidevineHelperVersion, "2");
  EXPECT_FALSE(MakeInstaller("3")->InstalledProgram().empty());
  EXPECT_TRUE(MakeInstaller("4", "3")->InstalledProgram().empty());
  // Nor one outside its folder.
  prefs_.SetString(prefs::kWidevineHelperVersion, "..\\..\\other");
  EXPECT_TRUE(MakeInstaller("3")->InstalledProgram().empty());
}

TEST_F(WidevineHelperInstallerTest, ForgetsAMissingProgram) {
  factory_.AddResponse(kUrl, zip_);
  installer_->Allow();
  ASSERT_EQ(Install(), Result::kInstalled);
  installer_->CheckInstalled();
  task_environment_.RunUntilIdle();
  EXPECT_FALSE(installer_->InstalledProgram().empty());

  ASSERT_TRUE(base::DeletePathRecursively(folder_));
  installer_->CheckInstalled();
  task_environment_.RunUntilIdle();
  EXPECT_TRUE(installer_->InstalledProgram().empty());
}

}  // namespace
}  // namespace compass::webkit
