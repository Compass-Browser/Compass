// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/adblock/compass_shield.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/run_until.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/adblock/adblock_prefs.h"
#include "compass/browser/adblock/adblock_service.h"
#include "compass/browser/adblock/blocking_level.h"
#include "compass/browser/adblock/filter_lists.h"
#include "compass/browser/adblock/page_activation_throttle.h"
#include "compass/browser/ui/views/settings_window/settings_window.h"
#include "compass/browser/ui/views/site_actions/address_actions.h"
#include "compass/browser/ui/views/sidebar/sidebar_header.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/button/radio_button.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace compass {
namespace {

using adblock::BlockingLevel;

// The ad blocker's test list (as adblock_browsertest.cc's): one script it
// blocks on the page.
constexpr char kTestList[] =
    "[Adblock Plus 2.0]\n"
    "! Title: Test list\n"
    "/adblock/ad.js\n";

constexpr char kPage[] = R"(<!doctype html>
<script>window.adRan = false;</script>
<script src="/adblock/ad.js"></script>
)";

template <typename T>
T* FindDescendant(views::View* root) {
  if (auto* match = views::AsViewClass<T>(root)) {
    return match;
  }
  for (views::View* child : root->children()) {
    if (T* match = FindDescendant<T>(child)) {
      return match;
    }
  }
  return nullptr;
}

void Click(views::Button* button) {
  views::test::ButtonTestApi(button).NotifyClick(ui::MouseEvent(
      ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
      ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON, 0));
}

class CompassShieldBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    host_resolver()->AddRule("*", "127.0.0.1");
    embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
        &CompassShieldBrowserTest::Serve, base::Unretained(this)));
    ASSERT_TRUE(embedded_test_server()->Start());

    // Only the test list, as EasyList's text: the Standard level.
    adblock::AdBlockService* service = adblock::AdBlockService::Get();
    ASSERT_TRUE(service);
    service->SetListEnabled(adblock::kEasyPrivacyId, false);
    service->SetListEnabled(adblock::kCookiesId, false);
    base::RunLoop published;
    service->SetListTextForTesting(adblock::kEasyListId, kTestList,
                                   published.QuitClosure());
    published.Run();
    // A new profile has nothing pinned to the address.
    SetInAddress(*browser()->GetProfile()->GetPrefs(), AddressAction::kShield,
                 true);
  }

  std::unique_ptr<net::test_server::HttpResponse> Serve(
      const net::test_server::HttpRequest& request) {
    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    const std::string path(request.GetURL().path());
    if (path == "/adblock/page.html") {
      response->set_content_type("text/html");
      response->set_content(kPage);
    } else if (path == "/adblock/ad.js") {
      response->set_content_type("text/javascript");
      response->set_content("window.adRan = true;");
    } else {
      return nullptr;
    }
    return response;
  }

  GURL PageUrl(const std::string& host) {
    return embedded_test_server()->GetURL(host, "/adblock/page.html");
  }

  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  CompassShieldButton* shield() {
    SidebarHeader* header = FindDescendant<SidebarHeader>(
        BrowserView::GetBrowserViewForBrowser(browser()));
    return header ? header->shield_button_for_testing() : nullptr;
  }

  // Lays the window out until `condition` holds (layout waits for a frame).
  bool RunUntilLaidOut(base::RepeatingCallback<bool()> condition) {
    return base::test::RunUntil([&] {
      BrowserView::GetBrowserViewForBrowser(browser())
          ->GetWidget()
          ->LayoutRootViewIfNecessary();
      return condition.Run();
    });
  }

  CompassShieldView* OpenPanel() {
    shield()->TogglePanel();
    return shield()->panel_for_testing();
  }

  std::vector<std::string> DisabledLists() {
    std::vector<std::string> ids;
    for (const base::Value& id : g_browser_process->local_state()->GetList(
             adblock::prefs::kDisabledLists)) {
      ids.push_back(id.GetString());
    }
    std::sort(ids.begin(), ids.end());
    return ids;
  }
};

// The pill's shield shows what was blocked on web pages while the ad
// blocker is on.
IN_PROC_BROWSER_TEST_F(CompassShieldBrowserTest, ShowsTheCount) {
  ASSERT_TRUE(shield());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("chrome://version/")));
  EXPECT_FALSE(shield()->GetVisible());

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), PageUrl("a.test")));
  CompassShieldButton* button = shield();
  ASSERT_TRUE(RunUntilLaidOut(base::BindLambdaForTesting(
      [&] { return button->IsDrawn() && button->count() > 0; })));
  // ad.js (the preload scanner's request and the parser's count apart).
  const std::u16string count = base::NumberToString16(button->count());
  EXPECT_EQ(button->GetText(), count);
  EXPECT_EQ(button->GetTooltipText(), u"Compass Shield: " + count + u" blocked");
  EXPECT_FALSE(button->IsOffForSite());
  // In the pill.
  SidebarHeader* header = FindDescendant<SidebarHeader>(
      BrowserView::GetBrowserViewForBrowser(browser()));
  EXPECT_TRUE(header->pill_for_testing()->bounds().Contains(button->bounds()));

  // Gone with the ad blocker.
  g_browser_process->local_state()->SetBoolean(adblock::prefs::kEnabled,
                                               false);
  EXPECT_FALSE(button->GetVisible());
  g_browser_process->local_state()->SetBoolean(adblock::prefs::kEnabled, true);
  EXPECT_TRUE(button->GetVisible());
}

// The panel's switch turns the ad blocker off for the site and reloads the
// page: its ads load, and the shield says it's off.
IN_PROC_BROWSER_TEST_F(CompassShieldBrowserTest, PanelTurnsTheSiteOff) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), PageUrl("a.test")));
  CompassShieldButton* button = shield();
  ASSERT_TRUE(RunUntilLaidOut(base::BindLambdaForTesting(
      [&] { return button->IsDrawn() && button->count() > 0; })));
  EXPECT_FALSE(content::EvalJs(web_contents(), "window.adRan").ExtractBool());

  CompassShieldView* panel = OpenPanel();
  ASSERT_TRUE(panel);
  ASSERT_TRUE(shield()->panel_widget_for_testing());
  EXPECT_TRUE(panel->toggle_for_testing()->GetIsOn());
  EXPECT_EQ(panel->status_for_testing()->GetText(),
            base::NumberToString16(button->count()) + u" blocked on this page");

  content::TestNavigationObserver reloaded(web_contents());
  Click(panel->toggle_for_testing());
  reloaded.Wait();
  EXPECT_TRUE(content::EvalJs(web_contents(), "window.adRan").ExtractBool());
  EXPECT_TRUE(adblock::AdsAllowedOn(
      HostContentSettingsMapFactory::GetForProfile(browser()->GetProfile()),
      PageUrl("a.test")));
  EXPECT_TRUE(button->IsOffForSite());
  EXPECT_TRUE(button->GetVisible());
  EXPECT_EQ(button->GetText(), u"");
  EXPECT_EQ(button->GetTooltipText(), u"Compass Shield: off for this site");
  // The panel says so too.
  ASSERT_EQ(shield()->panel_for_testing(), panel);
  EXPECT_FALSE(panel->toggle_for_testing()->GetIsOn());
  EXPECT_EQ(panel->status_for_testing()->GetText(), u"Off for this site");

  // And back on.
  content::TestNavigationObserver reloaded_again(web_contents());
  Click(panel->toggle_for_testing());
  reloaded_again.Wait();
  EXPECT_FALSE(content::EvalJs(web_contents(), "window.adRan").ExtractBool());
  EXPECT_FALSE(button->IsOffForSite());
}

// The levels turn the built-in lists on and off; lists changed by hand are
// Custom.
IN_PROC_BROWSER_TEST_F(CompassShieldBrowserTest, LevelsSetTheLists) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), PageUrl("a.test")));
  CompassShieldButton* button = shield();
  ASSERT_TRUE(RunUntilLaidOut(
      base::BindLambdaForTesting([&] { return button->IsDrawn(); })));
  CompassShieldView* panel = OpenPanel();
  ASSERT_TRUE(panel);

  // The fixture's lists: EasyList alone.
  EXPECT_TRUE(panel->level_for_testing(BlockingLevel::kStandard)->GetChecked());
  EXPECT_FALSE(
      panel->level_for_testing(BlockingLevel::kCustom)->GetVisible());

  Click(panel->level_for_testing(BlockingLevel::kStrictest));
  EXPECT_TRUE(DisabledLists().empty());
  EXPECT_TRUE(
      panel->level_for_testing(BlockingLevel::kStrictest)->GetChecked());

  Click(panel->level_for_testing(BlockingLevel::kStrict));
  EXPECT_EQ(DisabledLists(), std::vector<std::string>{adblock::kCookiesId});
  EXPECT_TRUE(panel->level_for_testing(BlockingLevel::kStrict)->GetChecked());
  EXPECT_FALSE(
      panel->level_for_testing(BlockingLevel::kStandard)->GetChecked());

  Click(panel->level_for_testing(BlockingLevel::kStandard));
  EXPECT_EQ(DisabledLists(),
            (std::vector<std::string>{adblock::kCookiesId,
                                      adblock::kEasyPrivacyId}));

  // A list turned off in settings: no level matches.
  adblock::AdBlockService::Get()->SetListEnabled(adblock::kEasyListId, false);
  views::RadioButton* custom =
      panel->level_for_testing(BlockingLevel::kCustom);
  EXPECT_TRUE(custom->GetVisible());
  EXPECT_TRUE(custom->GetChecked());
  EXPECT_FALSE(
      panel->level_for_testing(BlockingLevel::kStandard)->GetChecked());
}

// A level's description starts where its name does, close under it.
IN_PROC_BROWSER_TEST_F(CompassShieldBrowserTest, LevelDescriptionsLineUp) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), PageUrl("a.test")));
  CompassShieldButton* button = shield();
  ASSERT_TRUE(RunUntilLaidOut(
      base::BindLambdaForTesting([&] { return button->IsDrawn(); })));
  CompassShieldView* panel = OpenPanel();
  ASSERT_TRUE(panel);
  panel->GetWidget()->LayoutRootViewIfNecessary();
  for (BlockingLevel level : {BlockingLevel::kStandard, BlockingLevel::kStrict,
                              BlockingLevel::kStrictest}) {
    views::RadioButton* radio = panel->level_for_testing(level);
    views::Label* description = panel->level_description_for_testing(level);
    // The text's own start, past any padding of the label views.
    views::Label* name = FindDescendant<views::Label>(radio);
    ASSERT_TRUE(name);
    const int name_x =
        name->GetBoundsInScreen().x() + name->GetInsets().left();
    const int description_x = description->GetBoundsInScreen().x() +
                              description->GetInsets().left();
    EXPECT_EQ(name_x, description_x) << static_cast<int>(level);
    // Close under it: their line boxes (with the lines' own leading)
    // overlap a little.
    const int gap = description->GetBoundsInScreen().y() -
                    name->GetBoundsInScreen().bottom();
    EXPECT_GE(gap, -4) << static_cast<int>(level);
    EXPECT_LE(gap, 0) << static_cast<int>(level);
    // Its name is a size above it.
    EXPECT_GT(name->font_list().GetFontSize(),
              description->font_list().GetFontSize());
  }
}

// "Ad blocker settings" opens Settings › Privacy and closes the panel.
IN_PROC_BROWSER_TEST_F(CompassShieldBrowserTest, OpensSettings) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), PageUrl("a.test")));
  CompassShieldButton* button = shield();
  ASSERT_TRUE(RunUntilLaidOut(
      base::BindLambdaForTesting([&] { return button->IsDrawn(); })));
  CompassShieldView* panel = OpenPanel();
  ASSERT_TRUE(panel);
  Click(panel->settings_for_testing());
  EXPECT_TRUE(SettingsWindow::FromProfile(browser()->GetProfile()));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !shield()->panel_widget_for_testing(); }));
}

}  // namespace
}  // namespace compass
