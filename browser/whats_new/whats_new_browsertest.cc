// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/whats_new/whats_new.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/test/test_future.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/webui/chrome_web_ui_controller_factory.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "compass/browser/updates/update_hooks.h"
#include "compass/browser/whats_new/whats_new_notes.h"
#include "components/favicon_base/favicon_types.h"
#include "components/grit/components_scaled_resources.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "net/http/http_status_code.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/base/resource/resource_scale_factor.h"
#include "url/gurl.h"

// The release notes behind the "Compass updated" card and compass://whats-new:
// docs/design/whats-new.md.

namespace compass::whats_new {
namespace {

constexpr char kOld[] = "20261129.1955";
constexpr char kCanary[] = "20261130.2258";
constexpr char kCurrent[] = "20261201.0953";

// kCurrent's notes, with a canary between it and kOld.
constexpr char kNotes[] = R"({"platform": "mac", "releases": [
  {"version": "20261201.0953", "channel": "stable", "lead": "Spotify.",
   "items": [{"title": "Spotify", "text": "Full tracks."}]},
  {"version": "20261130.2258", "channel": "canary", "lead": "",
   "items": [{"title": "", "text": "A fix."}]},
  {"version": "20261129.1955", "channel": "stable", "lead": "Older.",
   "items": []}
]})";

// The same without kCurrent: written before its notes are out.
constexpr char kNotesBefore[] = R"({"platform": "mac", "releases": [
  {"version": "20261130.2258", "channel": "canary", "lead": "Canary.",
   "items": []}
]})";

class Observer : public WhatsNew::Observer {
 public:
  void OnWhatsNewChanged() override { ++changes; }
  int changes = 0;
};

class WhatsNewBrowserTest : public InProcessBrowserTest {
 protected:
  PrefService& local_state() { return *g_browser_process->local_state(); }

  std::string seen() {
    return local_state().GetString(updates::kWhatsNewSeenVersionPref);
  }

  // A WhatsNew for |version| as if the user last saw |seen|.
  std::unique_ptr<WhatsNew> Make(const std::string& seen,
                                 const std::string& version) {
    local_state().SetString(updates::kWhatsNewSeenVersionPref, seen);
    // As an install from before the last run's version was kept.
    local_state().SetString(updates::kLastRunVersionPref, std::string());
    return std::make_unique<WhatsNew>(
        version,
        base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
            &url_loader_factory_));
  }

  // Serves |notes| and fetches them.
  void Fetch(WhatsNew& whats_new, const std::string& notes) {
    url_loader_factory_.ClearResponses();
    url_loader_factory_.AddResponse(NotesUrl().spec(), notes);
    base::test::TestFuture<std::optional<WhatsNew::Notes>> future;
    // GetNotes() fetches when the notes aren't in; FetchNow() refreshes.
    whats_new.FetchNow();
    whats_new.GetNotes(future.GetCallback());
    ASSERT_TRUE(future.Wait());
    base::RunLoop().RunUntilIdle();
  }

  network::TestURLLoaderFactory url_loader_factory_;
};

IN_PROC_BROWSER_TEST_F(WhatsNewBrowserTest, FirstRunOnlyRemembers) {
  std::unique_ptr<WhatsNew> whats_new = Make("", kCurrent);
  EXPECT_EQ(kCurrent, seen());
  Fetch(*whats_new, kNotes);
  EXPECT_FALSE(whats_new->CardLead());
}

IN_PROC_BROWSER_TEST_F(WhatsNewBrowserTest, CardAfterAnUpdate) {
  std::unique_ptr<WhatsNew> whats_new = Make(kOld, kCurrent);
  Observer observer;
  whats_new->AddObserver(&observer);
  // Nothing until the notes are in.
  EXPECT_FALSE(whats_new->CardLead());

  Fetch(*whats_new, kNotes);
  EXPECT_GE(observer.changes, 1);
  EXPECT_EQ("Spotify.", whats_new->CardLead());
  whats_new->RemoveObserver(&observer);
}

// Only the update's first run is "the run that updated", whether or not the
// card was opened: the startup questions waiting for a later run (analytics,
// for an install from before it) aren't held back until the card is seen.
IN_PROC_BROWSER_TEST_F(WhatsNewBrowserTest, UpdatedOnlyTheFirstRun) {
  std::unique_ptr<WhatsNew> first = Make(kOld, kCurrent);
  EXPECT_TRUE(first->UpdatedThisRun());
  first.reset();
  // The next run, the card still not seen.
  auto second = std::make_unique<WhatsNew>(
      kCurrent, base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
                    &url_loader_factory_));
  EXPECT_FALSE(second->UpdatedThisRun());
  EXPECT_EQ(kOld, seen());
  Fetch(*second, kNotes);
  EXPECT_EQ("Spotify.", second->CardLead());
}

IN_PROC_BROWSER_TEST_F(WhatsNewBrowserTest, NotBeforeThisVersionsNotes) {
  std::unique_ptr<WhatsNew> whats_new = Make(kOld, kCurrent);
  Fetch(*whats_new, kNotesBefore);
  EXPECT_FALSE(whats_new->CardLead());

  // The next try finds them.
  Fetch(*whats_new, kNotes);
  EXPECT_EQ("Spotify.", whats_new->CardLead());
}

IN_PROC_BROWSER_TEST_F(WhatsNewBrowserTest, NoCardWithoutALead) {
  std::unique_ptr<WhatsNew> whats_new = Make(kOld, kCanary);
  Fetch(*whats_new, kNotes);
  EXPECT_FALSE(whats_new->CardLead());
  // Still unseen: the next update's card covers this canary too.
  EXPECT_EQ(kOld, seen());
}

IN_PROC_BROWSER_TEST_F(WhatsNewBrowserTest, FollowsTheAboutPageSwitch) {
  std::unique_ptr<WhatsNew> whats_new = Make(kOld, kCurrent);
  Fetch(*whats_new, kNotes);
  local_state().SetBoolean(updates::kUpdateSidebarNoticePref, false);
  EXPECT_FALSE(whats_new->CardLead());
  local_state().SetBoolean(updates::kUpdateSidebarNoticePref, true);
  EXPECT_TRUE(whats_new->CardLead());
}

IN_PROC_BROWSER_TEST_F(WhatsNewBrowserTest, MarkSeenHidesTheCardKeepsThePage) {
  std::unique_ptr<WhatsNew> whats_new = Make(kOld, kCurrent);
  Fetch(*whats_new, kNotes);
  ASSERT_TRUE(whats_new->CardLead());
  Observer observer;
  whats_new->AddObserver(&observer);

  whats_new->MarkSeen();
  EXPECT_EQ(kCurrent, seen());
  EXPECT_FALSE(whats_new->CardLead());
  EXPECT_EQ(1, observer.changes);

  // The page still shows everything since kOld, newest first.
  base::test::TestFuture<std::optional<WhatsNew::Notes>> future;
  whats_new->GetNotes(future.GetCallback());
  const std::optional<WhatsNew::Notes>& notes = future.Get();
  ASSERT_TRUE(notes);
  EXPECT_EQ(kOld, notes->from_version);
  EXPECT_EQ(kCurrent, notes->to_version);
  ASSERT_EQ(2u, notes->releases.size());
  EXPECT_EQ(kCurrent, notes->releases[0].version);
  EXPECT_EQ(kCanary, notes->releases[1].version);
  whats_new->RemoveObserver(&observer);
}

IN_PROC_BROWSER_TEST_F(WhatsNewBrowserTest, PageWithoutAnUpdate) {
  std::unique_ptr<WhatsNew> whats_new = Make(kCurrent, kCurrent);
  url_loader_factory_.AddResponse(NotesUrl().spec(), kNotes);
  base::test::TestFuture<std::optional<WhatsNew::Notes>> future;
  whats_new->GetNotes(future.GetCallback());
  const std::optional<WhatsNew::Notes>& notes = future.Get();
  ASSERT_TRUE(notes);
  EXPECT_EQ("", notes->from_version);
  ASSERT_EQ(1u, notes->releases.size());
  EXPECT_EQ(kCurrent, notes->releases[0].version);
}

IN_PROC_BROWSER_TEST_F(WhatsNewBrowserTest, PageWhenTheFetchFails) {
  std::unique_ptr<WhatsNew> whats_new = Make(kOld, kCurrent);
  url_loader_factory_.AddResponse(NotesUrl().spec(), "",
                                  net::HTTP_NOT_FOUND);
  base::test::TestFuture<std::optional<WhatsNew::Notes>> future;
  whats_new->GetNotes(future.GetCallback());
  EXPECT_FALSE(future.Get());
  EXPECT_FALSE(whats_new->CardLead());

  // Not JSON.
  url_loader_factory_.ClearResponses();
  url_loader_factory_.AddResponse(NotesUrl().spec(), "<html>");
  base::test::TestFuture<std::optional<WhatsNew::Notes>> again;
  whats_new->GetNotes(again.GetCallback());
  EXPECT_FALSE(again.Get());
}

// The page's icon (tab, sidebar, history) is Compass's logo, not the NTP icon
// of upstream's page on the same host
// (chrome-browser-ui-webui-chrome_web_ui_controller_factory.cc.patch).
IN_PROC_BROWSER_TEST_F(WhatsNewBrowserTest, FaviconIsCompasssLogo) {
  using Results = std::vector<favicon_base::FaviconRawBitmapResult>;
  base::test::TestFuture<const Results&> future;
  ChromeWebUIControllerFactory::GetInstance()->GetFaviconForURL(
      browser()->GetProfile(), GURL("chrome://whats-new/"), {16},
      future.GetCallback());
  const Results& results = future.Get();
  ASSERT_EQ(1u, results.size());
  scoped_refptr<base::RefCountedMemory> logo =
      ui::ResourceBundle::GetSharedInstance().LoadDataResourceBytesForScale(
          IDR_PRODUCT_FAVICON, ui::k100Percent);
  ASSERT_TRUE(logo);
  EXPECT_TRUE(results[0].bitmap_data->Equals(logo));
}

}  // namespace
}  // namespace compass::whats_new
