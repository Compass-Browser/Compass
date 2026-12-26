// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// What Compass leaves out of Safe Browsing (docs/design/privacy.md, "Safe
// Browsing").

#include <string>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/safe_browsing/download_protection/download_protection_service.h"
#include "chrome/browser/safe_browsing/safe_browsing_service.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/download/public/common/download_item.h"
#include "components/prefs/pref_service.h"
#include "components/safe_browsing/core/common/safe_browsing_prefs.h"
#include "components/webui/chrome_urls/pref_names.h"
#include "content/public/browser/download_manager.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass {
namespace {

class SafeBrowsingBrowserTest : public InProcessBrowserTest {
 protected:
  content::WebContents* contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }
};

// The pages for dangerous sites and bad certificates.
IN_PROC_BROWSER_TEST_F(SafeBrowsingBrowserTest, WarningsDontOfferEnhanced) {
  g_browser_process->local_state()->SetBoolean(
      chrome_urls::kInternalOnlyUisEnabled, true);
  for (const char* url : {"chrome://interstitials/safebrowsing?type=malware",
                          "chrome://interstitials/safebrowsing?type=phishing",
                          "chrome://interstitials/ssl"}) {
    SCOPED_TRACE(url);
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(url)));
    EXPECT_EQ(content::EvalJs(
                  contents(),
                  "document.querySelector('#enhanced-protection-message')"
                  ".classList.contains('hidden')"),
              true);
  }
}

// An archive with a program in it, which upstream asks Google about: the
// request is never formed for sending, and the file arrives with no warning.
IN_PROC_BROWSER_TEST_F(SafeBrowsingBrowserTest, DownloadsArentSentToGoogle) {
  Profile* profile = browser()->GetProfile();
  ASSERT_TRUE(safe_browsing::IsSafeBrowsingEnabled(*profile->GetPrefs()));
  ASSERT_TRUE(embedded_test_server()->Start());
  int requests = 0;
  auto subscription =
      g_browser_process->safe_browsing_service()
          ->download_protection_service()
          ->RegisterClientDownloadRequestCallback(base::BindRepeating(
              [](int* requests, download::DownloadItem*,
                 const safe_browsing::ClientDownloadRequest*) { ++*requests; },
              &requests));

  ui_test_utils::DownloadURL(
      browser(),
      embedded_test_server()->GetURL("/safe_browsing/download_protection/"
                                     "zipfile_one_unsigned_binary.zip"));

  content::DownloadManager::DownloadVector downloads;
  profile->GetDownloadManager()->GetAllDownloads(&downloads);
  ASSERT_EQ(downloads.size(), 1u);
  EXPECT_EQ(downloads[0]->GetState(), download::DownloadItem::COMPLETE);
  EXPECT_FALSE(downloads[0]->IsDangerous());
  EXPECT_EQ(requests, 0);
}

}  // namespace
}  // namespace compass
