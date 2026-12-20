// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/compass_reports/report_uploader.h"

#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/task/thread_pool.h"
#include "compass/components/compass_reports/report_format.h"
#include "net/base/load_flags.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"

namespace compass::reports {
namespace {

constexpr net::NetworkTrafficAnnotationTag kPingAnnotation =
    net::DefineNetworkTrafficAnnotation("compass_analytics_ping", R"(
        semantics {
          sender: "Compass analytics"
          description:
            "Once a day, only while the user turned analytics on (in the "
            "welcome flow or Settings > Privacy), Compass sends anonymous "
            "counts: which platform, OS major version, Compass version, "
            "channel and UI language, how many spaces, profiles and boosts, "
            "how often a few features were opened, whether sync, the ad "
            "blocker and default browser are on, and how many times Compass "
            "crashed. No identifier, URL, host, search term or text."
          trigger: "Once a day at most, a few minutes after launch."
          data: "The counts above, as listed in schema/v1.json."
          destination: OTHER
          destination_other: "metrics.compassbrowser.org (Compass's own)."
        }
        policy {
          cookies_allowed: NO
          setting:
            "Off by default. The welcome flow asks; Settings > Privacy > "
            "Help improve Compass turns it on or off."
          policy_exception_justification: "Not implemented."
        })");

constexpr net::NetworkTrafficAnnotationTag kReportAnnotation =
    net::DefineNetworkTrafficAnnotation("compass_feedback_and_crash_reports",
                                        R"(
        semantics {
          sender: "Compass feedback and crash reports"
          description:
            "A bug report or idea the user wrote in Compass's feedback form, "
            "with a screenshot and system info only if they ticked them; or "
            "one crash report the user chose to send when asked after the "
            "crash. Stored privately; published only by hand, after review."
          trigger: "The user presses Send."
          data:
            "The user's text, the app's platform, OS major version, version, "
            "channel and language; optionally a screenshot, system info, or "
            "the crash's minidump."
          destination: OTHER
          destination_other: "metrics.compassbrowser.org (Compass's own)."
        }
        policy {
          cookies_allowed: NO
          setting: "Nothing is sent unless the user presses Send."
          policy_exception_justification: "Not implemented."
        })");

std::unique_ptr<network::ResourceRequest> Request(const GURL& url,
                                                  std::string_view method) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->method = std::string(method);
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->load_flags = net::LOAD_DISABLE_CACHE;
  return request;
}

bool Ok(const network::SimpleURLLoader* loader) {
  const auto* head = loader->ResponseInfo();
  return head && head->headers && head->headers->response_code() / 100 == 2;
}

}  // namespace

struct ReportUploader::Pending {
  std::string endpoint;
  base::DictValue report;
  std::string file_part;
  std::string file_type;
  std::vector<uint8_t> file;
  DoneCallback done;
};

GURL ReportsServer() {
  auto* command_line = base::CommandLine::ForCurrentProcess();
  if (command_line->HasSwitch(kReportsServerSwitch)) {
    GURL url(command_line->GetSwitchValueASCII(kReportsServerSwitch));
    if (url.is_valid()) {
      return url;
    }
  }
  return GURL(kDefaultReportsServer);
}

ReportUploader::ReportUploader(
    scoped_refptr<network::SharedURLLoaderFactory> factory,
    GURL server)
    : factory_(std::move(factory)), server_(std::move(server)) {}

ReportUploader::~ReportUploader() = default;

network::SimpleURLLoader* ReportUploader::Start(
    std::unique_ptr<network::SimpleURLLoader> loader) {
  loaders_.push_back(std::move(loader));
  return loaders_.back().get();
}

void ReportUploader::Finish(network::SimpleURLLoader* loader) {
  std::erase_if(loaders_, [loader](const auto& l) { return l.get() == loader; });
}

void ReportUploader::SendPing(const base::DictValue& ping, DoneCallback done) {
  auto* loader = Start(network::SimpleURLLoader::Create(
      Request(server_.Resolve("/v1/ping"), "POST"), kPingAnnotation));
  loader->AttachStringForUpload(base::WriteJson(ping).value_or("{}"),
                                "application/json");
  loader->DownloadToString(
      factory_.get(),
      base::BindOnce(&ReportUploader::OnPingDone, weak_factory_.GetWeakPtr(),
                     loader, std::move(done)),
      1024);
}

void ReportUploader::OnPingDone(network::SimpleURLLoader* loader,
                                DoneCallback done,
                                std::optional<std::string> body) {
  const bool ok = Ok(loader);
  Finish(loader);
  std::move(done).Run(ok);
}

void ReportUploader::SendReport(std::string endpoint,
                                base::DictValue report,
                                std::string file_part,
                                std::string file_type,
                                std::vector<uint8_t> file,
                                DoneCallback done) {
  auto pending = std::make_unique<Pending>(
      std::move(endpoint), std::move(report), std::move(file_part),
      std::move(file_type), std::move(file), std::move(done));
  auto* loader = Start(network::SimpleURLLoader::Create(
      Request(server_.Resolve("/v1/challenge"), "GET"), kReportAnnotation));
  loader->DownloadToString(
      factory_.get(),
      base::BindOnce(&ReportUploader::OnChallenge, weak_factory_.GetWeakPtr(),
                     std::move(pending), loader),
      4096);
}

void ReportUploader::OnChallenge(std::unique_ptr<Pending> pending,
                                 network::SimpleURLLoader* loader,
                                 std::optional<std::string> body) {
  const bool ok = Ok(loader);
  Finish(loader);
  std::optional<base::DictValue> answer =
      ok && body ? base::JSONReader::ReadDict(*body,
                                              base::JSON_PARSE_RFC)
                 : std::nullopt;
  const std::string* challenge =
      answer ? answer->FindString("challenge") : nullptr;
  std::optional<int> bits = answer ? answer->FindInt("bits") : std::nullopt;
  // At most 2^24 hashes: more would freeze a slow device for long.
  if (!challenge || !bits || *bits < 0 || *bits > 24) {
    std::move(pending->done).Run(false);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&SolveChallenge, *challenge, *bits),
      base::BindOnce(&ReportUploader::OnSolved, weak_factory_.GetWeakPtr(),
                     std::move(pending), *challenge));
}

void ReportUploader::OnSolved(std::unique_ptr<Pending> pending,
                              std::string challenge,
                              std::string nonce) {
  auto request = Request(server_.Resolve("/v1/" + pending->endpoint), "POST");
  request->headers.SetHeader("Compass-Challenge", challenge);
  request->headers.SetHeader("Compass-Nonce", nonce);
  std::string content_type;
  std::string body =
      BuildMultipart(pending->report, pending->file_part, pending->file_type,
                     pending->file, &content_type);
  auto* loader = Start(
      network::SimpleURLLoader::Create(std::move(request), kReportAnnotation));
  loader->AttachStringForUpload(std::move(body), content_type);
  loader->DownloadToString(
      factory_.get(),
      base::BindOnce(&ReportUploader::OnReportDone,
                     weak_factory_.GetWeakPtr(), loader,
                     std::move(pending->done)),
      4096);
}

void ReportUploader::OnReportDone(network::SimpleURLLoader* loader,
                                  DoneCallback done,
                                  std::optional<std::string> body) {
  const bool ok = Ok(loader);
  Finish(loader);
  std::move(done).Run(ok);
}

}  // namespace compass::reports
