// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/renderer/widevine_watch.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "compass/media/webkit/public/mojom/webkit_player.mojom.h"
#include "media/base/cdm_context.h"
#include "media/base/cdm_key_information.h"
#include "media/base/cdm_promise.h"

namespace compass::webkit {
namespace {

// A promise passed on to `inner`, telling `watch` when it's rejected.
class WatchedPromise : public media::SimpleCdmPromise {
 public:
  WatchedPromise(std::unique_ptr<media::SimpleCdmPromise> inner,
                 scoped_refptr<WidevineWatch> watch)
      : inner_(std::move(inner)), watch_(std::move(watch)) {}
  ~WatchedPromise() override {
    if (!IsPromiseSettled()) {
      // `inner_` rejects itself as it goes.
      MarkPromiseSettled();
    }
  }

  void resolve() override {
    MarkPromiseSettled();
    inner_->resolve();
  }
  void reject(Exception exception_code,
              uint32_t system_code,
              const std::string& error_message) override {
    MarkPromiseSettled();
    watch_->OnUpdateRejected();
    inner_->reject(exception_code, system_code, error_message);
  }

 private:
  std::unique_ptr<media::SimpleCdmPromise> inner_;
  scoped_refptr<WidevineWatch> watch_;
};

// The page's Widevine CDM with its UpdateSession() watched; everything else
// goes straight to it, its CdmContext too, so players use it as before.
class WatchedCdm : public media::ContentDecryptionModule {
 public:
  WatchedCdm(scoped_refptr<media::ContentDecryptionModule> cdm,
             scoped_refptr<WidevineWatch> watch)
      : cdm_(std::move(cdm)), watch_(std::move(watch)) {}

  void SetServerCertificate(
      const std::vector<uint8_t>& certificate,
      std::unique_ptr<media::SimpleCdmPromise> promise) override {
    cdm_->SetServerCertificate(certificate, std::move(promise));
  }
  void GetStatusForPolicy(
      media::HdcpVersion min_hdcp_version,
      std::unique_ptr<media::KeyStatusCdmPromise> promise) override {
    cdm_->GetStatusForPolicy(min_hdcp_version, std::move(promise));
  }
  void CreateSessionAndGenerateRequest(
      media::CdmSessionType session_type,
      media::EmeInitDataType init_data_type,
      const std::vector<uint8_t>& init_data,
      std::unique_ptr<media::NewSessionCdmPromise> promise) override {
    cdm_->CreateSessionAndGenerateRequest(session_type, init_data_type,
                                          init_data, std::move(promise));
  }
  void LoadSession(
      media::CdmSessionType session_type,
      const std::string& session_id,
      std::unique_ptr<media::NewSessionCdmPromise> promise) override {
    cdm_->LoadSession(session_type, session_id, std::move(promise));
  }
  void UpdateSession(
      const std::string& session_id,
      const std::vector<uint8_t>& response,
      std::unique_ptr<media::SimpleCdmPromise> promise) override {
    cdm_->UpdateSession(
        session_id, response,
        std::make_unique<WatchedPromise>(std::move(promise), watch_));
  }
  void CloseSession(const std::string& session_id,
                    std::unique_ptr<media::SimpleCdmPromise> promise) override {
    cdm_->CloseSession(session_id, std::move(promise));
  }
  void RemoveSession(
      const std::string& session_id,
      std::unique_ptr<media::SimpleCdmPromise> promise) override {
    cdm_->RemoveSession(session_id, std::move(promise));
  }
  media::CdmContext* GetCdmContext() override { return cdm_->GetCdmContext(); }

 private:
  ~WatchedCdm() override = default;

  const scoped_refptr<media::ContentDecryptionModule> cdm_;
  const scoped_refptr<WidevineWatch> watch_;
};

void OnCreated(scoped_refptr<WidevineWatch> watch,
               media::CdmCreatedCB cb,
               const scoped_refptr<media::ContentDecryptionModule>& cdm,
               media::CreateCdmStatus status) {
  std::move(cb).Run(cdm ? watch->WrapCdm(cdm) : nullptr, status);
}

}  // namespace

bool IsWidevineKeySystem(const std::string& key_system) {
  return key_system == kWidevineKeySystem ||
         key_system.starts_with(std::string(kWidevineKeySystem) + ".");
}

WidevineFrame::WidevineFrame(ReportCallback report)
    : report_(std::move(report)) {}

WidevineFrame::~WidevineFrame() = default;

void WidevineFrame::Report(mojom::WidevineFailure failure) {
  if (!report_) {
    return;
  }
  VLOG(1) << "Widevine failed: " << failure;
  std::move(report_).Run(failure);
}

void WidevineFrame::OnAbandoned() {
  if (++abandoned_ >= kAbandonedToReport) {
    Report(mojom::WidevineFailure::kLicenceRefused);
  }
}

WidevineWatch::WidevineWatch(scoped_refptr<WidevineFrame> frame)
    : frame_(std::move(frame)) {}

WidevineWatch::~WidevineWatch() = default;

bool WidevineWatch::reported() const {
  return frame_->reported();
}

media::SessionMessageCB WidevineWatch::WatchMessages(
    media::SessionMessageCB cb) {
  return base::BindRepeating(
      [](scoped_refptr<WidevineWatch> watch, media::SessionMessageCB cb,
         const std::string& session_id, media::CdmMessageType type,
         const std::vector<uint8_t>& message) {
        if (type == media::CdmMessageType::LICENSE_REQUEST) {
          watch->OnLicenceRequest(session_id);
        }
        cb.Run(session_id, type, message);
      },
      base::WrapRefCounted(this), std::move(cb));
}

media::SessionKeysChangeCB WidevineWatch::WatchKeys(
    media::SessionKeysChangeCB cb) {
  return base::BindRepeating(
      [](scoped_refptr<WidevineWatch> watch, media::SessionKeysChangeCB cb,
         const std::string& session_id, bool has_additional_usable_key,
         media::CdmKeysInfo keys) {
        watch->OnKeysChange(session_id, keys);
        cb.Run(session_id, has_additional_usable_key, std::move(keys));
      },
      base::WrapRefCounted(this), std::move(cb));
}

media::SessionClosedCB WidevineWatch::WatchClosed(media::SessionClosedCB cb) {
  return base::BindRepeating(
      [](scoped_refptr<WidevineWatch> watch, media::SessionClosedCB cb,
         const std::string& session_id, media::CdmSessionClosedReason reason) {
        watch->OnClosed(session_id);
        cb.Run(session_id, reason);
      },
      base::WrapRefCounted(this), std::move(cb));
}

scoped_refptr<media::ContentDecryptionModule> WidevineWatch::WrapCdm(
    scoped_refptr<media::ContentDecryptionModule> cdm) {
  return base::MakeRefCounted<WatchedCdm>(std::move(cdm),
                                          base::WrapRefCounted(this));
}

media::CdmCreatedCB WidevineWatch::WrapCreated(media::CdmCreatedCB cb) {
  return base::BindOnce(&OnCreated, base::WrapRefCounted(this), std::move(cb));
}

void WidevineWatch::OnLicenceRequest(const std::string& session_id) {
  if (reported() || waiting_.contains(session_id)) {
    return;
  }
  auto timer = std::make_unique<base::OneShotTimer>();
  // The timers belong to `this`, which they reach through a weak pointer.
  timer->Start(FROM_HERE, kLicenceTimeout,
               base::BindOnce(&WidevineWatch::Report,
                              weak_factory_.GetWeakPtr(),
                              mojom::WidevineFailure::kNoLicence));
  waiting_[session_id] = std::move(timer);
}

void WidevineWatch::OnKeysChange(const std::string& session_id,
                                 const media::CdmKeysInfo& keys) {
  bool usable = false;
  for (const auto& key : keys) {
    switch (key->status) {
      case media::CdmKeyInformation::OUTPUT_RESTRICTED:
      case media::CdmKeyInformation::INTERNAL_ERROR:
        Report(mojom::WidevineFailure::kKeysRestricted);
        return;
      case media::CdmKeyInformation::USABLE:
      case media::CdmKeyInformation::OUTPUT_DOWNSCALED:
        usable = true;
        break;
      default:
        break;
    }
  }
  if (usable) {
    waiting_.erase(session_id);
  }
}

void WidevineWatch::OnClosed(const std::string& session_id) {
  // Closed by the page after a licence request and before any usable key:
  // its licence server refused (Netflix closes and starts over, never
  // calling update()).
  if (waiting_.erase(session_id) && !reported()) {
    frame_->OnAbandoned();
  }
}

void WidevineWatch::OnUpdateRejected() {
  Report(mojom::WidevineFailure::kLicenceRefused);
}

void WidevineWatch::Report(mojom::WidevineFailure failure) {
  waiting_.clear();
  frame_->Report(failure);
}

}  // namespace compass::webkit
