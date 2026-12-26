// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Compass's defaults in a real browser: no first run, no profile picker at
// startup, no Google services Compass doesn't keep (docs/design/privacy.md).

#include <atomic>
#include <memory>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/feature_list.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/interstitials/security_interstitial_page_test_utils.h"
#include "chrome/browser/navigation_predictor/search_engine_preconnector.h"
#include "chrome/browser/net/system_network_context_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_avatar_downloader.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/profiles/profile_picker.h"
#include "chrome/browser/ui/startup/first_run_service.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/webui/devtools/devtools_ui_data_source.h"
#include "chrome/common/chrome_features.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/pref_names.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/autofill/core/common/autofill_debug_features.h"
#include "components/embedder_support/pref_names.h"
#include "components/network_time/network_time_tracker.h"
#include "components/omnibox/browser/aim_eligibility_service_features.h"
#include "components/omnibox/browser/omnibox_field_trial.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/signin/public/base/signin_pref_names.h"
#include "components/signin/public/base/signin_switches.h"
#include "components/unified_consent/pref_names.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/ssl_status.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/url_loader_interceptor.h"
#include "net/base/net_errors.h"
#include "net/cert/cert_status_flags.h"
#include "net/cert/test_root_certs.h"
#include "net/cert/x509_certificate.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/cert_test_util.h"
#include "net/socket/stream_socket.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/embedded_test_server_connection_listener.h"
#include "services/network/public/cpp/network_switches.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/image/image.h"
#include "url/gurl.h"

namespace compass {
namespace {

// A first run, as on a new install: the test harness's --no-first-run goes.
class PrivacyDefaultsBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    command_line->RemoveSwitch(switches::kNoFirstRun);
    command_line->AppendSwitch(switches::kForceFirstRun);
  }
};

IN_PROC_BROWSER_TEST_F(PrivacyDefaultsBrowserTest, NoFirstRunExperience) {
  // A window opened, and no first-run picker is pending.
  ASSERT_TRUE(browser());
  EXPECT_FALSE(ProfilePicker::IsOpen());
  EXPECT_FALSE(
      FirstRunServiceFactory::GetForBrowserContext(browser()->GetProfile()));
}

IN_PROC_BROWSER_TEST_F(PrivacyDefaultsBrowserTest, NoProfilePickerAtStartup) {
  EXPECT_EQ(1, g_browser_process->local_state()->GetInteger(
                   prefs::kBrowserProfilePickerAvailabilityOnStartup));
}

IN_PROC_BROWSER_TEST_F(PrivacyDefaultsBrowserTest, GoogleServicesOff) {
  EXPECT_FALSE(
      base::FeatureList::IsEnabled(network_time::kNetworkTimeServiceQuerying));
  EXPECT_FALSE(
      base::FeatureList::IsEnabled(omnibox::kAimServerEligibilityEnabled));
  EXPECT_FALSE(
      base::FeatureList::IsEnabled(omnibox::kAimServerRequestOnStartupEnabled));
  EXPECT_FALSE(base::FeatureList::IsEnabled(
      omnibox::kAimServerRequestOnIdentityChangeEnabled));
  EXPECT_FALSE(base::FeatureList::IsEnabled(
      omnibox::kAimEligibilityServiceIdentityImprovements));
  EXPECT_FALSE(
      base::FeatureList::IsEnabled(omnibox::kAimUrlNavigationFetchEnabled));
  EXPECT_FALSE(base::FeatureList::IsEnabled(
      autofill::features::debug::kAutofillServerCommunication));
  EXPECT_FALSE(base::FeatureList::IsEnabled(features::kGlic));
  EXPECT_TRUE(base::FeatureList::IsEnabled(
      switches::kAvoidAutoTriggerListAccountsOnStale));
  EXPECT_FALSE(base::FeatureList::IsEnabled(features::kPreconnectToSearch));
  EXPECT_FALSE(OmniboxFieldTrial::IsZeroSuggestPrefetchingEnabledInContext(
      metrics::OmniboxEventProto::NTP_ZPS_PREFETCH));

  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  EXPECT_FALSE(
      prefs->GetBoolean(password_manager::prefs::kPasswordLeakDetectionEnabled));
  EXPECT_FALSE(prefs->GetBoolean(embedder_support::kAlternateErrorPagesEnabled));
  EXPECT_FALSE(prefs->GetBoolean(
      unified_consent::prefs::kUrlKeyedAnonymizedDataCollectionEnabled));
  // No browser sign-in without Google's OAuth client.
  EXPECT_FALSE(prefs->GetBoolean(prefs::kSigninAllowed));
}

// Sees what the browser asks accounts.google.com from its start.
class GoogleAccountListBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    interceptor_ = std::make_unique<content::URLLoaderInterceptor>(
        base::BindLambdaForTesting(
            [this](content::URLLoaderInterceptor::RequestParams* params) {
              if (params->url_request.url.path() != "/ListAccounts") {
                return false;
              }
              ++asked_;
              content::URLLoaderInterceptor::WriteResponse(
                  "HTTP/1.1 500 Internal Server Error\n\n", "",
                  params->client.get());
              return true;
            }));
  }

  void TearDownOnMainThread() override {
    interceptor_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  std::unique_ptr<content::URLLoaderInterceptor> interceptor_;
  std::atomic<int> asked_ = 0;
};

// Which Google accounts the cookies hold is asked when a Google cookie changes,
// not at launch.
IN_PROC_BROWSER_TEST_F(GoogleAccountListBrowserTest, NotAskedAtLaunch) {
  // The network is ready and the question would be on its way.
  base::RunLoop wait;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, wait.QuitClosure(), base::Seconds(3));
  wait.Run();
  EXPECT_EQ(asked_, 0);

  // The one upstream watches, kGaiaSigninCookieName.
  ASSERT_TRUE(content::SetCookie(
      browser()->GetProfile(), GURL("https://google.com/"),
      "SAPISID=1; Domain=google.com; Secure; SameSite=None; Max-Age=600"));
  EXPECT_TRUE(base::test::RunUntil([this] { return asked_ > 0; }));
}

// Certificates must be in public logs, and Google isn't asked about any.
IN_PROC_BROWSER_TEST_F(PrivacyDefaultsBrowserTest, CertificateTransparency) {
  EXPECT_TRUE(SystemNetworkContextManager::IsCertificateTransparencyEnabled());
  EXPECT_FALSE(base::FeatureList::IsEnabled(features::kSCTAuditingHashdance));
}

class CertificateLogsBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_https_test_server().Start());
  }
};

// A certificate from a public authority that's in no log is refused.
IN_PROC_BROWSER_TEST_F(CertificateLogsBrowserTest, UnloggedRefused) {
  SystemNetworkContextManager::GetInstance()->SetCTLogListTimelyForTesting();
  const GURL url =
      embedded_https_test_server().GetURL("example.com", "/title1.html");
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();

  // The test's authority counts as one the user installed: no log needed.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_FALSE(chrome_browser_interstitials::IsShowingInterstitial(contents));

  // As a public one.
  scoped_refptr<net::X509Certificate> root =
      net::ImportCertFromFile(net::EmbeddedTestServer::GetRootCertPemPath());
  ASSERT_TRUE(root);
  net::ScopedTestKnownRoot known_root(root.get());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(),
      embedded_https_test_server().GetURL("www.example.com", "/title1.html")));
  EXPECT_TRUE(chrome_browser_interstitials::IsShowingInterstitial(contents));
  EXPECT_TRUE(contents->GetController()
                  .GetVisibleEntry()
                  ->GetSSL()
                  .cert_status &
              net::CERT_STATUS_CERTIFICATE_TRANSPARENCY_REQUIRED);
}

// Counts requests for one file, answering none.
class GoogleFileBrowserTest : public InProcessBrowserTest {
 protected:
  // Whether something asks for a URL with `part` in it within `time`.
  bool Asks(const std::string& part,
            base::OnceClosure action,
            base::TimeDelta time) {
    std::atomic<int> asked = 0;
    content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
        [&](content::URLLoaderInterceptor::RequestParams* params) {
          if (!params->url_request.url.spec().contains(part)) {
            return false;
          }
          ++asked;
          params->client->OnComplete(
              network::URLLoaderCompletionStatus(net::ERR_FAILED));
          return true;
        }));
    std::move(action).Run();
    base::RunLoop wait;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, wait.QuitClosure(), time);
    wait.Run();
    return asked > 0;
  }
};

// DevTools' descriptions of CSS properties; its other files still load.
IN_PROC_BROWSER_TEST_F(GoogleFileBrowserTest, NoCssDescriptionsInDevTools) {
  const std::string base =
      "devtools://devtools-remote/remote/serve_file/"
      "@76e4c1bb2ab4671b8beba3444e61c0f17584b2fc/";
  DevToolsDataSource source(browser()
                                ->GetProfile()
                                ->GetDefaultStoragePartition()
                                ->GetURLLoaderFactoryForBrowserProcess(),
                            chrome::kChromeUIDevToolsRemoteHost);
  auto load = [&](const std::string& file) {
    return base::BindLambdaForTesting([&source, url = GURL(base + file)] {
      source.StartDataRequest(url, content::WebContents::Getter(),
                              base::DoNothing());
    });
  };
  EXPECT_FALSE(
      Asks("browsers.css-data.json",
           load("third_party/vscode.web-custom-data/browsers.css-data.json"),
           base::Seconds(1)));
  EXPECT_TRUE(Asks("core/i18n/locales/af.json",
                   load("core/i18n/locales/af.json"), base::Seconds(1)));
}

// www.gstatic.com is a local server that counts connections: the pictures are
// asked for outside any profile, where URLLoaderInterceptor doesn't look.
class ProfilePictureBrowserTest
    : public InProcessBrowserTest,
      public net::test_server::EmbeddedTestServerConnectionListener {
 protected:
  void SetUp() override {
    server_.SetConnectionListener(this);
    ASSERT_TRUE(server_.InitializeAndListen());
    InProcessBrowserTest::SetUp();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitchASCII(
        network::switches::kHostResolverRules,
        "MAP www.gstatic.com " + server_.host_port_pair().ToString());
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    server_.StartAcceptingConnections();
  }

  // net::test_server::EmbeddedTestServerConnectionListener:
  std::unique_ptr<net::StreamSocket> AcceptedSocket(
      std::unique_ptr<net::StreamSocket> socket) override {
    ++connections_;
    return socket;
  }
  void ReadFromSocket(const net::StreamSocket& socket, int rv) override {}

  net::EmbeddedTestServer server_;
  std::atomic<int> connections_ = 0;
};

// The large version of a profile picture.
IN_PROC_BROWSER_TEST_F(ProfilePictureBrowserTest, NotDownloaded) {
  ProfileAvatarDownloader downloader(1, base::DoNothing());
  downloader.Start();
  base::RunLoop wait;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, wait.QuitClosure(), base::Seconds(2));
  wait.Run();
  EXPECT_EQ(connections_, 0);
}

}  // namespace
}  // namespace compass
