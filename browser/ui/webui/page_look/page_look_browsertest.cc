// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <string>

#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/window_features.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass {

namespace {

// Waits for the page's --space to be `expected` ("" for none) and returns
// what it is then, or what it was after 5 seconds.
constexpr char kWaitForSpaceScript[] = R"((async () => {
  const read = () =>
      document.documentElement.style.getPropertyValue('--space');
  for (let i = 0; i < 250 && read() !== $1; ++i) {
    await new Promise(r => setTimeout(r, 20));
  }
  return read();
})())";

// Whether `selector` (deep: a path of elements through shadow roots, joined
// with " >>> ") has a Compass sheet among its root's adopted sheets: the last
// one, which uses the page's tokens (so pick elements whose Compass sheet
// does).
constexpr char kHasCompassSheetScript[] = R"((async () => {
  const find = () => {
    let node = document;
    for (const part of $1.split(' >>> ')) {
      node = (node.shadowRoot || node).querySelector(part);
      if (!node) return null;
    }
    return node;
  };
  let element;
  for (let i = 0; i < 250 && !(element = find()); ++i) {
    await new Promise(r => setTimeout(r, 20));
  }
  if (!element || !element.shadowRoot) return false;
  // Upstream's own sheets plus Compass's, which comes last.
  const sheets = element.shadowRoot.adoptedStyleSheets;
  return document.documentElement.hasAttribute('compass-look') &&
      sheets.length > 1 &&
      [...sheets[sheets.length - 1].cssRules].some(
          rule => rule.cssText.includes('var(--'));
})())";

class PageLookBrowserTest : public InProcessBrowserTest {
 protected:
  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  std::string WaitForSpace(const std::string& expected) {
    return content::EvalJs(web_contents(),
                           content::JsReplace(kWaitForSpaceScript, expected))
        .ExtractString();
  }

  bool HasCompassSheet(const std::string& selector) {
    return content::EvalJs(web_contents(),
                           content::JsReplace(kHasCompassSheetScript, selector))
        .ExtractBool();
  }

  SpaceModel& space() { return WindowFeatures::From(browser())->space_model(); }
};

// chrome://downloads loads Compass's look and takes the window's space's
// color, and follows it.
IN_PROC_BROWSER_TEST_F(PageLookBrowserTest, Downloads) {
  space().SetColor(SpaceColor::kBlue);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(),
                                           GURL("chrome://downloads")));
  EXPECT_TRUE(HasCompassSheet("downloads-manager"));
  EXPECT_TRUE(HasCompassSheet(
      "downloads-manager >>> downloads-toolbar >>> cr-toolbar"));
  EXPECT_EQ(WaitForSpace("rgb(59, 130, 246)"), "rgb(59, 130, 246)");

  space().SetColor(SpaceColor::kGrey);
  EXPECT_EQ(WaitForSpace(""), "");
}

// chrome://extensions too, its rows and the cr-elements in them included.
IN_PROC_BROWSER_TEST_F(PageLookBrowserTest, Extensions) {
  space().SetColor(SpaceColor::kGrey);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(),
                                           GURL("chrome://extensions")));
  EXPECT_TRUE(HasCompassSheet("extensions-manager"));
  EXPECT_TRUE(HasCompassSheet(
      "extensions-manager >>> extensions-toolbar >>> cr-toolbar"));
  EXPECT_TRUE(HasCompassSheet("extensions-manager >>> extensions-sidebar"));
  EXPECT_EQ(WaitForSpace(""), "");

  space().SetColor(SpaceColor::kBlue);
  EXPECT_EQ(WaitForSpace("rgb(59, 130, 246)"), "rgb(59, 130, 246)");
}

}  // namespace

}  // namespace compass
