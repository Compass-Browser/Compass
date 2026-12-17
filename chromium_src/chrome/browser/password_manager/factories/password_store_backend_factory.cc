// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Android's passwords are in the login database, as on the desktop
// (docs/design/android.md, "Passwords"). Chromium 159 keeps them only in
// Google Play services, through a part of it that only Google's Chrome can
// use: every other build gets an empty store, which neither saves nor fills.
// The desktop's backend is upstream's.

#include "build/build_config.h"

#if !BUILDFLAG(IS_ANDROID)
#include "src/chrome/browser/password_manager/factories/password_store_backend_factory.cc"
#else  // !BUILDFLAG(IS_ANDROID)

#include "chrome/browser/password_manager/factories/password_store_backend_factory.h"

#include <memory>
#include <utility>

#include "base/check.h"
#include "base/files/file_path.h"
#include "base/trace_event/trace_event.h"
#include "components/affiliations/core/browser/affiliation_service.h"
#include "components/password_manager/core/browser/affiliation/affiliated_match_helper.h"
#include "components/password_manager/core/browser/password_store/login_database.h"
#include "components/password_manager/core/browser/password_store/password_store_backend.h"
#include "components/password_manager/core/browser/password_store/password_store_built_in_backend.h"
#include "components/sync/model/wipe_model_upon_sync_disabled_behavior.h"

std::unique_ptr<password_manager::PasswordStoreBackend>
CreatePasswordStoreBackend(
    password_manager::IsAccountStore is_account_store,
    const base::FilePath& login_db_directory,
    PrefService* prefs,
    os_crypt_async::OSCryptAsync* os_crypt_async,
    affiliations::AffiliationService* affiliation_service) {
  TRACE_EVENT0("passwords", is_account_store
                                ? "AccountPasswordStoreBackendCreation"
                                : "ProfilePasswordStoreBackendCreation");
  // As CreateLoginDatabase() (password_store_factory_util.cc, desktop only),
  // except that a password it can't decrypt stays: the key is the POSIX
  // provider's constant, so that would be a bug, not a lost key.
  auto login_db = std::make_unique<password_manager::LoginDatabase>(
      // password_manager_constants.cc's names, which it declares only off
      // Android.
      login_db_directory.Append(is_account_store
                                    ? FILE_PATH_LITERAL("Login Data For Account")
                                    : FILE_PATH_LITERAL("Login Data")),
      is_account_store,
      password_manager::LoginDatabase::DeletingUndecryptablePasswordsEnabled(
          false));
  auto behavior = is_account_store
                      ? syncer::WipeModelUponSyncDisabledBehavior::kAlways
                      : syncer::WipeModelUponSyncDisabledBehavior::kNever;
  CHECK(affiliation_service);
  return std::make_unique<password_manager::PasswordStoreBuiltInBackend>(
      std::move(login_db), behavior, prefs, os_crypt_async,
      std::make_unique<password_manager::AffiliatedMatchHelper>(
          affiliation_service));
}

#endif  // !BUILDFLAG(IS_ANDROID)
