// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_COMPONENTS_COMPASS_REPORTS_REPORT_UPLOADER_H_
#define COMPASS_COMPONENTS_COMPASS_REPORTS_REPORT_UPLOADER_H_

#include <list>
#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "url/gurl.h"

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace compass::reports {

// The reports server (Compass-Browser/compass-reports): production, or
// --compass-reports-server=<origin> for tests and staging.
inline constexpr char kReportsServerSwitch[] = "compass-reports-server";
inline constexpr char kDefaultReportsServer[] =
    "https://metrics.compassbrowser.org";
GURL ReportsServer();

// Sends reports, without cookies, credentials or cache, and nothing but
// the report: no header of Compass's own beyond the proof of work.
class ReportUploader {
 public:
  using DoneCallback = base::OnceCallback<void(bool ok)>;

  ReportUploader(scoped_refptr<network::SharedURLLoaderFactory> factory,
                 GURL server);
  ReportUploader(const ReportUploader&) = delete;
  ReportUploader& operator=(const ReportUploader&) = delete;
  ~ReportUploader();

  // POST /v1/ping. No retries: a ping that fails is that day's.
  void SendPing(const base::DictValue& ping, DoneCallback done);

  // POST /v1/feedback or /v1/crash (|endpoint|), after the server's proof
  // of work (GET /v1/challenge, solved on a worker thread). |file| goes in
  // the |file_part| part when not empty.
  void SendReport(std::string endpoint,
                  base::DictValue report,
                  std::string file_part,
                  std::string file_type,
                  std::vector<uint8_t> file,
                  DoneCallback done);

 private:
  struct Pending;

  network::SimpleURLLoader* Start(std::unique_ptr<network::SimpleURLLoader>);
  void Finish(network::SimpleURLLoader* loader);
  void OnPingDone(network::SimpleURLLoader* loader,
                  DoneCallback done,
                  std::optional<std::string> body);
  void OnChallenge(std::unique_ptr<Pending> pending,
                   network::SimpleURLLoader* loader,
                   std::optional<std::string> body);
  void OnSolved(std::unique_ptr<Pending> pending,
                std::string challenge,
                std::string nonce);
  void OnReportDone(network::SimpleURLLoader* loader,
                    DoneCallback done,
                    std::optional<std::string> body);

  scoped_refptr<network::SharedURLLoaderFactory> factory_;
  const GURL server_;
  std::list<std::unique_ptr<network::SimpleURLLoader>> loaders_;
  base::WeakPtrFactory<ReportUploader> weak_factory_{this};
};

}  // namespace compass::reports

#endif  // COMPASS_COMPONENTS_COMPASS_REPORTS_REPORT_UPLOADER_H_
