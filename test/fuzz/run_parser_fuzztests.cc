// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Runs the fuzz tests of the parsers without a browser. They only want text
// for their messages, not which.

#include <string>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/test/launcher/unit_test_launcher.h"
#include "base/test/test_suite.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "ui/base/resource/mock_resource_bundle_delegate.h"
#include "ui/base/resource/resource_bundle.h"

namespace {

class Messages : public testing::NiceMock<ui::MockResourceBundleDelegate> {
 public:
  bool GetLocalizedString(int message_id,
                          std::u16string* value) const override {
    *value = u"message";
    return true;
  }
};

class FuzzTestSuite : public base::TestSuite {
 public:
  using base::TestSuite::TestSuite;

 protected:
  void Initialize() override {
    base::TestSuite::Initialize();
    static base::NoDestructor<Messages> messages;
    ui::ResourceBundle::InitSharedInstanceWithLocale(
        "en-US", messages.get(),
        ui::ResourceBundle::DO_NOT_LOAD_COMMON_RESOURCES);
  }
  void Shutdown() override {
    ui::ResourceBundle::CleanupSharedInstance();
    base::TestSuite::Shutdown();
  }
};

}  // namespace

int main(int argc, char** argv) {
  FuzzTestSuite suite(argc, argv);
  return base::LaunchUnitTests(
      argc, argv,
      base::BindOnce(&base::TestSuite::Run, base::Unretained(&suite)));
}
