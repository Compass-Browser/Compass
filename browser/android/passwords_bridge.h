// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_ANDROID_PASSWORDS_BRIDGE_H_
#define COMPASS_BROWSER_ANDROID_PASSWORDS_BRIDGE_H_

#include <jni.h>

#include <string>
#include <vector>

#include "base/android/scoped_java_ref.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "components/password_manager/core/browser/password_store/password_store_consumer.h"

class Profile;

namespace compass {

// The native half of it.cipi1965.compass.autofill.PasswordsBridge: the
// profile's saved passwords for the autofill picker (docs/design/android.md,
// "Passwords in other apps") and the Passwords screen ("Passwords"). Java gets
// each one's site and username; a password crosses only for the one the user
// picks, or shows.
class PasswordsBridge : public password_manager::PasswordStoreConsumer {
 public:
  PasswordsBridge(JNIEnv* env,
                  const base::android::JavaRef<jobject>& java_object,
                  Profile* profile);
  PasswordsBridge(const PasswordsBridge&) = delete;
  PasswordsBridge& operator=(const PasswordsBridge&) = delete;
  ~PasswordsBridge() override;

  void Destroy(JNIEnv* env);
  // Reads the saved passwords; onLoaded(json) follows, with a list of
  // {"site", "url", "username"} in the order of PasswordAt().
  void Load(JNIEnv* env);
  std::u16string PasswordAt(JNIEnv* env, int32_t index);
  // Saves a login from another app (CompassAutofillService's save request):
  // |signon_realm| is "https://<domain>/" for a web view's form, or
  // "android://<certificate hash>@<package>/" for an app's. Replaces the one
  // with the same site and username, if any.
  void Save(JNIEnv* env,
            const std::string& signon_realm,
            const std::u16string& username,
            const std::u16string& password);
  // The Passwords screen's: delete the login at |index|, or change its
  // password. onLoaded() follows, with the list as it is then.
  void Remove(JNIEnv* env, int32_t index);
  void UpdatePassword(JNIEnv* env,
                      int32_t index,
                      const std::u16string& password);
  // The screen's switches: "Offer to save passwords" and "Sign in
  // automatically", the profile's prefs.
  bool GetOfferToSave(JNIEnv* env);
  void SetOfferToSave(JNIEnv* env, bool enabled);
  bool GetAutoSignIn(JNIEnv* env);
  void SetAutoSignIn(JNIEnv* env, bool enabled);

  // password_manager::PasswordStoreConsumer:
  void OnGetPasswordStoreResultsOrErrorFrom(
      password_manager::PasswordStoreInterface* store,
      base::expected<std::vector<password_manager::StoredCredential>,
                     password_manager::PasswordStoreBackendError>
          results_or_error) override;

 private:
  base::android::ScopedJavaGlobalRef<jobject> java_object_;
  raw_ptr<Profile> profile_;
  std::vector<password_manager::StoredCredential> credentials_;
  base::WeakPtrFactory<PasswordsBridge> weak_factory_{this};
};

}  // namespace compass

#endif  // COMPASS_BROWSER_ANDROID_PASSWORDS_BRIDGE_H_
