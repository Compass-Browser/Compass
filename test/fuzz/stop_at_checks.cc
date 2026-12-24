// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// base's test suite ends the process quietly at a failed CHECK or DCHECK, so
// the fuzzer never gets to save the input that did it. Here they abort, which
// it treats as any other crash.

#include <cstdlib>
#include <memory>
#include <string_view>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/logging.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass {
namespace {

class StopAtChecks : public testing::Environment {
 public:
  // After the test suite set its own handler.
  void SetUp() override {
    handler_ =
        std::make_unique<logging::ScopedLogAssertHandler>(base::BindRepeating(
            [](const char* file, int line, std::string_view message,
               std::string_view stack) { std::abort(); }));
  }
  void TearDown() override { handler_.reset(); }

 private:
  std::unique_ptr<logging::ScopedLogAssertHandler> handler_;
};

[[maybe_unused]] testing::Environment* const g_stop_at_checks =
    testing::AddGlobalTestEnvironment(new StopAtChecks);

}  // namespace
}  // namespace compass
