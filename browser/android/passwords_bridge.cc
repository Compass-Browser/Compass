// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/android/passwords_bridge.h"

#include <utility>

#include "base/android/jni_string.h"
#include "base/json/json_writer.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/password_manager/factories/profile_password_store_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/password_manager/core/browser/password_store/password_form_converters.h"
#include "components/password_manager/core/browser/password_store/password_store_interface.h"
#include "components/password_manager/core/browser/password_store/stored_credential.h"
#include "components/password_manager/core/browser/password_string.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

// Must come after the class declaration.
#include "compass/android/jni_headers/PasswordsBridge_jni.h"

namespace compass {

PasswordsBridge::PasswordsBridge(
    JNIEnv* env,
    const base::android::JavaRef<jobject>& java_object,
    Profile* profile)
    : java_object_(env, java_object), profile_(profile) {}

PasswordsBridge::~PasswordsBridge() = default;

void PasswordsBridge::Destroy(JNIEnv* env) {
  delete this;
}

void PasswordsBridge::Load(JNIEnv* env) {
  scoped_refptr<password_manager::PasswordStoreInterface> store =
      ProfilePasswordStoreFactory::GetForProfile(
          profile_, ServiceAccessType::EXPLICIT_ACCESS);
  if (!store) {
    Java_PasswordsBridge_onLoaded(env, java_object_, std::string("[]"));
    return;
  }
  store->GetAutofillableLogins(weak_factory_.GetWeakPtr());
}

std::u16string PasswordsBridge::PasswordAt(JNIEnv* env, int32_t index) {
  if (index < 0 || static_cast<size_t>(index) >= credentials_.size()) {
    return std::u16string();
  }
  return credentials_[index].password_value.value();
}

void PasswordsBridge::Save(JNIEnv* env,
                           const std::string& signon_realm,
                           const std::u16string& username,
                           const std::u16string& password) {
  scoped_refptr<password_manager::PasswordStoreInterface> store =
      ProfilePasswordStoreFactory::GetForProfile(
          profile_, ServiceAccessType::EXPLICIT_ACCESS);
  GURL url(signon_realm);
  if (!store || password.empty() || !url.is_valid()) {
    return;
  }
  password_manager::StoredCredential credential;
  credential.scheme = password_manager::PasswordForm::Scheme::kHtml;
  credential.signon_realm = signon_realm;
  credential.url = url;
  credential.username_value = username;
  credential.password_value =
      password_manager::PasswordString(std::u16string(password));
  credential.type = password_manager::PasswordForm::Type::kFormSubmission;
  credential.in_store = password_manager::PasswordForm::Store::kProfileStore;
  base::Time now = base::Time::Now();
  credential.date_created = now;
  credential.date_password_modified = now;
  credential.date_last_used = now;
  // The store replaces a login with the same primary key (site and username).
  store->AddLogin(std::move(credential));
}

void PasswordsBridge::Remove(JNIEnv* env, int32_t index) {
  scoped_refptr<password_manager::PasswordStoreInterface> store =
      ProfilePasswordStoreFactory::GetForProfile(
          profile_, ServiceAccessType::EXPLICIT_ACCESS);
  if (!store || index < 0 || static_cast<size_t>(index) >= credentials_.size()) {
    return;
  }
  store->RemoveLogin(FROM_HERE, credentials_[index]);
  // After the removal, on the store's sequence.
  Load(env);
}

void PasswordsBridge::UpdatePassword(JNIEnv* env,
                                     int32_t index,
                                     const std::u16string& password) {
  scoped_refptr<password_manager::PasswordStoreInterface> store =
      ProfilePasswordStoreFactory::GetForProfile(
          profile_, ServiceAccessType::EXPLICIT_ACCESS);
  if (!store || password.empty() || index < 0 ||
      static_cast<size_t>(index) >= credentials_.size()) {
    return;
  }
  password_manager::StoredCredential credential =
      password_manager::CloneStoredCredential(credentials_[index]);
  credential.password_value =
      password_manager::PasswordString(std::u16string(password));
  credential.date_password_modified = base::Time::Now();
  // Same site and username: the store updates that login.
  store->UpdateLogin(std::move(credential));
  Load(env);
}

bool PasswordsBridge::GetOfferToSave(JNIEnv* env) {
  return profile_->GetPrefs()->GetBoolean(
      password_manager::prefs::kCredentialsEnableService);
}

void PasswordsBridge::SetOfferToSave(JNIEnv* env, bool enabled) {
  profile_->GetPrefs()->SetBoolean(
      password_manager::prefs::kCredentialsEnableService, enabled);
}

bool PasswordsBridge::GetAutoSignIn(JNIEnv* env) {
  return profile_->GetPrefs()->GetBoolean(
      password_manager::prefs::kCredentialsEnableAutosignin);
}

void PasswordsBridge::SetAutoSignIn(JNIEnv* env, bool enabled) {
  profile_->GetPrefs()->SetBoolean(
      password_manager::prefs::kCredentialsEnableAutosignin, enabled);
}

void PasswordsBridge::OnGetPasswordStoreResultsOrErrorFrom(
    password_manager::PasswordStoreInterface* store,
    base::expected<std::vector<password_manager::StoredCredential>,
                   password_manager::PasswordStoreBackendError>
        results_or_error) {
  credentials_.clear();
  base::ListValue list;
  if (results_or_error.has_value()) {
    for (password_manager::StoredCredential& credential :
         *results_or_error) {
      // Federated sign-ins have no password to fill.
      if (credential.password_value.empty()) {
        continue;
      }
      list.Append(base::DictValue()
                      .Set("site", credential.signon_realm)
                      .Set("url", credential.url.spec())
                      .Set("username",
                           base::UTF16ToUTF8(credential.username_value)));
      credentials_.push_back(std::move(credential));
    }
  }
  Java_PasswordsBridge_onLoaded(jni_zero::AttachCurrentThread(), java_object_,
                                base::WriteJson(list).value_or("[]"));
}

static int64_t JNI_PasswordsBridge_Init(
    JNIEnv* env,
    const base::android::JavaRef<jobject>& caller,
    Profile* profile) {
  return reinterpret_cast<int64_t>(new PasswordsBridge(env, caller, profile));
}

}  // namespace compass

DEFINE_JNI(PasswordsBridge)
