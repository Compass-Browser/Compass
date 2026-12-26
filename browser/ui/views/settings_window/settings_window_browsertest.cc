// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/settings_window/settings_window.h"

#include <algorithm>
#include <string>
#include <string_view>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "chrome/browser/autofill/personal_data_manager_factory.h"
#include "chrome/browser/browser_process.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/password_manager/factories/profile_password_store_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/translate/chrome_translate_client.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/search_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/adblock/adblock_service.h"
#include "compass/browser/adblock/blocking_level.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/sync/compass_sync_service.h"
#include "compass/browser/sync/compass_sync_service_factory.h"
#include "compass/browser/sync/sync_settings.h"
#include "compass/browser/translate/translation_pack_installer.h"
#include "compass/browser/ui/webui/settings/settings_window_handler.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/tab_hibernation_hooks.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/autofill/core/browser/data_manager/addresses/address_data_manager.h"
#include "components/autofill/core/browser/data_manager/payments/payments_data_manager.h"
#include "components/autofill/core/browser/data_manager/personal_data_manager.h"
#include "components/autofill/core/browser/data_model/addresses/autofill_profile.h"
#include "components/autofill/core/browser/data_model/payments/credit_card.h"
#include "components/autofill/core/browser/field_types.h"
#include "components/browsing_data/core/pref_names.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/pref_names.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/language/core/browser/pref_names.h"
#include "components/on_device_translation/public/language_pack.h"
#include "components/password_manager/core/browser/password_store/password_store_interface.h"
#include "components/password_manager/core/browser/password_store/stored_credential.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/performance_manager/public/user_tuning/prefs.h"
#include "components/prefs/pref_service.h"
#include "components/safe_browsing/core/common/safe_browsing_prefs.h"
#include "components/search_engines/template_url_service.h"
#include "components/translate/core/browser/translate_prefs.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/window_open_disposition.h"
#include "ui/shell_dialogs/fake_select_file_dialog.h"
#include "url/gurl.h"

namespace compass {
namespace {

class SettingsWindowBrowserTest : public InProcessBrowserTest {
 protected:
#if !BUILDFLAG(IS_MAC)
  // The member card's picture is read off its pixels, which tests with Aura
  // don't draw unless asked.
  SettingsWindowBrowserTest() { EnablePixelOutput(); }
#endif

  Profile* profile() { return browser()->GetProfile(); }

  SettingsWindow* window() { return SettingsWindow::FromProfile(profile()); }

  int tab_count() { return browser()->GetTabStripModel()->count(); }

  // Resolves with what |expression| gives in the window's page once it's
  // truthy.
  content::EvalJsResult WaitFor(const std::string& expression) {
    return content::EvalJs(window()->web_contents(), R"(
      new Promise(resolve => {
        const check = () => {
          const value = ()" + expression + R"();
          if (value) {
            resolve(value);
          } else {
            setTimeout(check, 20);
          }
        };
        check();
      }))");
  }
};

IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, PathsTheWindowHas) {
  EXPECT_EQ(SettingsWindowPathFor(""), "");
  EXPECT_EQ(SettingsWindowPathFor("boosts?add=example.com"),
            "boosts?add=example.com");
  EXPECT_EQ(SettingsWindowPathFor("/sync"), "sync");
  EXPECT_EQ(SettingsWindowPathFor("claude"), "ai");
  EXPECT_EQ(SettingsWindowPathFor("devMode"), "devMode");
  // Upstream's sections open their panes; any other opens the window.
  EXPECT_EQ(SettingsWindowPathFor("searchEngines"), "general?view=engines");
  EXPECT_EQ(SettingsWindowPathFor("languages"), "general?view=languages");
  EXPECT_EQ(SettingsWindowPathFor("ai"), "");
  EXPECT_EQ(SettingsWindowPathFor("safetyCheck"), "privacy?view=safety");
  EXPECT_EQ(SettingsWindowPathFor("people"), "profiles");
  EXPECT_EQ(SettingsWindowPathFor("syncSetup/advanced"), "sync");
  EXPECT_EQ(SettingsWindowPathFor("noSuchSection"), "");
  // The window's own pages ("<section>/<page>") are shown as they are.
  EXPECT_EQ(SettingsWindowPathFor("system/developers"), "system/developers");
  EXPECT_EQ(SettingsWindowPathFor("/design/pages?view=fonts"),
            "design/pages?view=fonts");
  EXPECT_EQ(SettingsWindowPathFor("payments"), "passwords?view=cards");
  EXPECT_EQ(SettingsWindowPathFor("addresses"), "passwords?view=addresses");
  EXPECT_EQ(SettingsWindowPathFor("fonts"), "general?view=fonts");
  EXPECT_EQ(SettingsWindowPathFor("about"), "about");
  EXPECT_EQ(SettingsWindowPathFor("passwords"), "passwords");
  EXPECT_EQ(SettingsWindowPathFor("passwords?view=cards"),
            "passwords?view=cards");
  EXPECT_EQ(SettingsWindowPathFor("help"), "about");
  EXPECT_EQ(SettingsWindowPathFor("reset"), "advanced?focus=reset");
  // Upstream's privacy sections are the Privacy pane's.
  EXPECT_EQ(SettingsWindowPathFor("privacy"), "privacy");
  EXPECT_EQ(SettingsWindowPathFor("security"), "privacy?focus=security");
  EXPECT_EQ(SettingsWindowPathFor("clearBrowserData"), "privacy?view=clear");
  EXPECT_EQ(SettingsWindowPathFor(
                "content/siteDetails?site=https%3A%2F%2Fexample.com"),
            "privacy?site=https%3A%2F%2Fexample.com");
  EXPECT_EQ(SettingsWindowPathFor("content/location"),
            "privacy?view=permissions");
}

// Settings (IDC_OPTIONS, Cmd+,) open the window, not a tab; opening them again
// shows the same window at the new pane.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, ShowSettingsOpensTheWindow) {
  const int tabs = tab_count();
  chrome::ShowSettings(browser());
  ASSERT_TRUE(window());
  EXPECT_EQ(tab_count(), tabs);
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  EXPECT_EQ(WaitFor("document.querySelector('#tabs .tab') && "
                    "document.querySelectorAll('#tabs .tab').length"),
            10);
  // They fit in the toolbar.
  EXPECT_EQ(content::EvalJs(window()->web_contents(),
                            "(() => { const tabs = document.querySelector("
                            "'#tabs'); return tabs.scrollWidth <= "
                            "tabs.clientWidth; })()"),
            true);

  SettingsWindow* first = window();
  chrome::ShowSettingsSubPage(browser(), "boosts");
  EXPECT_EQ(window(), first);
  EXPECT_EQ(WaitFor("location.pathname === '/extensions/boosts' && "
                    "document.querySelector('compass-boosts-page') && "
                    "document.querySelector('#title').textContent"),
            "Extensions");
  EXPECT_EQ(tab_count(), tabs);
}

// The toolbar's tabs switch panes; a Compass section's sub-page opens its
// pane at it.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, ToolbarSwitchesPanes) {
  chrome::ShowSettingsSubPage(browser(), "sync");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  EXPECT_EQ(WaitFor("document.querySelector('compass-sync-page') && "
                    "document.querySelector('.tab[aria-selected=true]')"
                    ".dataset.section"),
            "you");

  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('.tab[data-section=\"shortcuts\"]').click();"));
  EXPECT_EQ(WaitFor("document.querySelector('compass-shortcuts-page') && "
                    "location.pathname"),
            "/shortcuts");

  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('.tab[data-section=\"ai\"]').click();"));
  EXPECT_EQ(WaitFor("document.querySelector('compass-claude-page') && "
                    "document.querySelector('#title').textContent"),
            "AI");
}

// Settings usage for the daily analytics report: the window's opens, the
// panes shown, and the changes made in each, never which setting.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, CountsSettingsUsage) {
  PrefService* local_state = g_browser_process->local_state();
  local_state->SetBoolean(reports::prefs::kAnalyticsEnabled, true);
  chrome::ShowSettingsSubPage(browser(), "sync");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  ASSERT_TRUE(WaitFor("!!document.querySelector('compass-sync-page')")
                  .ExtractBool());
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('.tab[data-section=\"design\"]').click();"));
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
    (async () => {
      const {SettingsWindowBrowserProxy} =
          await import('/settings_window/browser_proxy.js');
      await SettingsWindowBrowserProxy.getInstance().handler.setPref(
          'compass.toolbar.show', 'true');
    })())"));
  const base::DictValue& counts =
      local_state->GetDict(reports::prefs::kAnalyticsCounts);
  EXPECT_EQ(counts.FindInt("settings.opens"), 1);
  EXPECT_EQ(counts.FindInt("settings.panes.you"), 1);
  EXPECT_EQ(counts.FindInt("settings.panes.design"), 1);
  EXPECT_EQ(counts.FindInt("settings.changes.design"), 1);
  EXPECT_FALSE(counts.contains("settings.changes.you"));
  // Nothing names the setting.
  for (auto [key, value] : counts) {
    EXPECT_EQ(key.find("toolbar"), std::string::npos) << key;
  }
}

#if BUILDFLAG(IS_MAC)
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, AppIconPicker) {
  chrome::ShowSettingsSubPage(browser(), "design/sidebar");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  ASSERT_TRUE(
      WaitFor("!!document.querySelector('[data-path=\"design/app-icon\"]')")
          .ExtractBool());
  // Keep the real Default preview. Fake the variants and valid changes so
  // the test never changes the icon of the running browser.
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
    (async () => {
      const {SettingsWindowBrowserProxy} =
          await import('/settings_window/browser_proxy.js');
      const {handler} = SettingsWindowBrowserProxy.getInstance();
      if ((await handler.setAppIcon('../app')).ok) {
        throw new Error('Accepted an unbundled icon');
      }
      const {choices} = await handler.getAppIcons();
      const original = choices.find(choice => choice.id === '');
      if (!original) {
        throw new Error('Missing default app icon');
      }
      handler.getAppIcons = async () => ({
        choices: [
          original,
          {id: 'pixel-cat', previewUrl: ''},
          {id: 'neon', previewUrl: ''},
        ],
        selected: '',
      });
      handler.setAppIcon = async id => ({ok: id !== 'neon'});
      document.querySelector('[data-path="design/app-icon"]').click();
    })())"));
  const std::string selected =
      "document.querySelector('compass-app-icon-pane [aria-checked=true] "
      ".row-label')?.textContent.trim()";
  ASSERT_EQ(WaitFor(selected), "Default");
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
    (async () => {
      const icon = document.querySelector(
          'compass-app-icon-pane [aria-checked=true] img');
      await icon.decode();
      const ctx = new OffscreenCanvas(48, 48).getContext('2d');
      ctx.drawImage(icon, 0, 0, 48, 48);
      const alpha = (x, y) => ctx.getImageData(x, y, 1, 1).data[3];
      if (alpha(0, 0) || alpha(47, 0) || alpha(0, 47) || alpha(47, 47) ||
          alpha(24, 24) !== 255) {
        throw new Error('Expected transparent corners and an opaque center');
      }
    })())"));
  auto click = [&](int index) {
    return content::ExecJs(
        window()->web_contents(),
        content::JsReplace("document.querySelectorAll('compass-app-icon-pane "
                           "button')[$1].click()",
                           index));
  };
  ASSERT_TRUE(click(1));
  EXPECT_EQ(WaitFor(selected + " === 'Pixel Cat'"), true);
  ASSERT_TRUE(click(2));
  EXPECT_EQ(WaitFor("!!document.querySelector('compass-app-icon-pane "
                    "[role=alert]')"),
            true);
  EXPECT_EQ(content::EvalJs(window()->web_contents(), selected), "Pixel Cat");
  ASSERT_TRUE(click(0));
  EXPECT_EQ(WaitFor(selected + " === 'Default'"), true);
}
#endif

// Search finds rows and sections across panes.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, SearchFindsRows) {
  chrome::ShowSettings(browser());
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  ASSERT_TRUE(
      WaitFor("!!document.querySelector('#searchInput')").ExtractBool());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
      const input = document.querySelector('#searchInput');
      input.value = 'cookies';
      input.dispatchEvent(new Event('input'));)"));
  EXPECT_EQ(WaitFor("[...document.querySelectorAll('#results .row-label')]"
                    ".map(r => r.textContent).join(',')"),
            "Third-party cookies,Clear browsing data");
}

// "/" focuses search, unless it's typed in a field or pressed with a
// modifier; the field shows its shortcut until it's in use.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, SlashFocusesSearch) {
  chrome::ShowSettings(browser());
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  ASSERT_TRUE(
      WaitFor("!!document.querySelector('#searchInput')").ExtractBool());
  EXPECT_EQ("", content::EvalJs(window()->web_contents(), R"((() => {
      const input = document.querySelector('#searchInput');
      const hint = document.querySelector('#searchShortcut');
      const shown = () => getComputedStyle(hint).display !== 'none';
      // Whether the page took the key.
      const press = (target, init) => !target.dispatchEvent(new KeyboardEvent(
          'keydown',
          {key: '/', bubbles: true, composed: true, cancelable: true,
           ...init}));
      input.blur();
      if (!shown()) return 'no hint';
      if (press(document.body, {ctrlKey: true})) return 'took Ctrl+/';
      const field = document.body.appendChild(document.createElement('input'));
      field.focus();
      if (press(field) || document.activeElement !== field)
        return 'took it from a field';
      field.type = 'checkbox';
      if (!press(field) || document.activeElement !== input)
        return 'not focused';
      field.remove();
      // Typed in the search itself, it's text.
      if (press(input)) return 'took it from the search';
      input.value = 'a';
      input.blur();
      if (shown()) return 'hint over the text';
      return '';
    })())"));
}

// A tab loading Compass's settings opens the window instead, and a tab opened
// only for it closes.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, SettingsURLOpensTheWindow) {
  const int tabs = tab_count();
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("chrome://settings/links?add=example.com"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_NO_WAIT);
  ASSERT_TRUE(base::test::RunUntil([&] { return !!window(); }));
  ASSERT_TRUE(base::test::RunUntil([&] { return tab_count() == tabs; }));
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  EXPECT_EQ(WaitFor("document.querySelector('compass-links-page "
                    "#linkDomain')?.value"),
            "example.com");
}

// Every chrome://settings section opens the window: upstream's settings
// page is never shown (phase 5f).
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, EverySectionOpensTheWindow) {
  const int tabs = tab_count();
  chrome::ShowSettingsSubPage(browser(), "people");
  ASSERT_TRUE(window());
  EXPECT_EQ(tab_count(), tabs);
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  EXPECT_EQ(WaitFor("document.querySelector('.tab[aria-selected=true]')"
                    "?.dataset.section"),
            "profiles");
}

// Closing the window lets settings open a new one.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, ClosesAndOpensAgain) {
  chrome::ShowSettings(browser());
  ASSERT_TRUE(window());
  SettingsWindow* first = window();
  first->Close();
  EXPECT_FALSE(window());
  chrome::ShowSettings(browser());
  EXPECT_TRUE(window());
  EXPECT_NE(window(), first);
}

// General (phase 2): a switch writes its pref, a menu its own, and the pane
// follows a pref changed elsewhere.
// The rows and groups are Compass UI's (/compass_ui/list.css), and a row's
// illustration is the window's own picture, light or dark, not a path
// relative to the kit's stylesheet.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, RowsAndPictures) {
  chrome::ShowSettingsSubPage(browser(), "design/sidebar");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string tile =
      "document.querySelector('.row[data-pic=\"sidebar_position\"] > "
      ".tile')";
  ASSERT_EQ(WaitFor("!!" + tile), true);
  const std::string background =
      "getComputedStyle(" + tile + ").backgroundImage";
  EXPECT_EQ(
      content::EvalJs(window()->web_contents(),
                      background + ".includes("
                                   "'/settings_window/pics/sidebar_position.svg')"),
      true);
  // The picture loads (a missing one would get the window's page).
  EXPECT_EQ(content::EvalJs(window()->web_contents(), R"(
      new Promise(resolve => {
        const image = new Image();
        image.onload = () => resolve(image.naturalWidth > 0);
        image.onerror = () => resolve(false);
        image.src = '/settings_window/pics/sidebar_position.svg';
      }))"),
            true);
  // The kit's row and group.
  EXPECT_EQ(content::EvalJs(window()->web_contents(), R"(
      (() => {
        const row = document.querySelector('.row[data-pic]');
        const group = row.closest('.group');
        return getComputedStyle(row).minHeight + ' ' +
            getComputedStyle(group).borderTopLeftRadius;
      })())"),
            "48px 12px");
}

// The window is asked to be just as tall as the pane and the toolbar.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, TheWindowFitsThePane) {
  chrome::ShowSettingsSubPage(browser(), "design/addressBar");
  ASSERT_TRUE(window());
  content::WebContents* contents = window()->web_contents();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  ASSERT_EQ(WaitFor("!!document.querySelector('.row[data-pic]')"), true);
  // #scroller's top is where the pane starts, whatever the toolbar's height.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(contents,
                           "document.querySelector('#scroller').offsetTop + "
                           "document.querySelector('#body').offsetHeight") ==
           window()->content_height_for_testing();
  }));
}

// A scroll is always the pane's, never the page's behind it: at its end, over
// the toolbar and, on macOS, where it bounces, when the pane fits.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, OnlyThePaneScrolls) {
  chrome::ShowSettingsSubPage(browser(), "design/sidebar");
  ASSERT_TRUE(window());
  content::WebContents* contents = window()->web_contents();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  ASSERT_EQ(WaitFor("!!document.querySelector('.row[data-pic]')"), true);
  EXPECT_EQ(content::EvalJs(contents,
                            "getComputedStyle(document.querySelector("
                            "'#scroller')).overscrollBehaviorY"),
            "contain");
  // The page's own would turn off the pane's bounce.
  EXPECT_EQ(content::EvalJs(contents,
                            "getComputedStyle(document.documentElement)"
                            ".overscrollBehaviorY + ' ' + "
                            "getComputedStyle(document.body)"
                            ".overscrollBehaviorY"),
            "auto auto");
#if BUILDFLAG(IS_MAC)
  // Shorter than the pane's box, there's still something to scroll.
  EXPECT_EQ(content::EvalJs(contents, R"((() => {
      const scroller = document.querySelector('#scroller');
      const body = document.querySelector('#body');
      body.style.height = '50px';
      body.style.overflow = 'hidden';
      const range = scroller.scrollHeight - scroller.clientHeight;
      body.style.height = body.style.overflow = '';
      return range;
    })())"),
            1);
#endif
  EXPECT_EQ(content::EvalJs(contents, R"((() => {
      const scroller = document.querySelector('#scroller');
      document.querySelector('#body').style.minHeight = '3000px';
      scroller.scrollTop = 0;
      const wheel = new WheelEvent(
          'wheel', {deltaY: 40, bubbles: true, cancelable: true});
      document.querySelector('#title').dispatchEvent(wheel);
      return scroller.scrollTop + ' ' + wheel.defaultPrevented;
    })())"),
            "40 true");
}

IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, GeneralPaneWritesPrefs) {
  PrefService* prefs = profile()->GetPrefs();
  prefs->SetBoolean(::prefs::kPromptForDownload, false);
  chrome::ShowSettingsSubPage(browser(), "system/downloads");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string prompt =
      "document.querySelector('input[data-pref=\"download.prompt_for_download"
      "\"]')";
  EXPECT_EQ(WaitFor(prompt + " && " + prompt + ".checked === false"), true);

  ASSERT_TRUE(content::ExecJs(window()->web_contents(), prompt + ".click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return prefs->GetBoolean(::prefs::kPromptForDownload); }));

  // The font size is on Design › Pages, the same element as another page.
  chrome::ShowSettingsSubPage(browser(), "design/pages");
  ASSERT_TRUE(WaitFor("!!document.querySelector('select[data-pref=\""
                      "webkit.webprefs.default_font_size\"]')")
                  .ExtractBool());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
      const size = document.querySelector(
          'select[data-pref="webkit.webprefs.default_font_size"]');
      size.value = '20';
      size.dispatchEvent(new Event('change'));)"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return prefs->GetInteger(::prefs::kWebKitDefaultFontSize) == 20;
  }));

  // Changed elsewhere: the switch follows.
  chrome::ShowSettingsSubPage(browser(), "system/downloads");
  ASSERT_TRUE(WaitFor(prompt + " && " + prompt + ".checked").ExtractBool());
  prefs->SetBoolean(::prefs::kPromptForDownload, false);
  EXPECT_EQ(WaitFor(prompt + ".checked === false"), true);

  // Drawn as Compass UI's switch (/compass_ui/switch.css.js, adopted by
  // the window): a 34 × 20 track and a 16-pixel knob.
  EXPECT_EQ("34px 20px 16px",
            content::EvalJs(window()->web_contents(),
                            "(s => s.width + ' ' + s.height)(getComputedStyle(" +
                                prompt + ")) + ' ' + getComputedStyle(" +
                                prompt + ", '::before').width"));
}

// General: the search engine menu lists the engines and sets the default.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, GeneralPaneSearchEngine) {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile());
  search_test_utils::WaitForTemplateURLServiceToLoad(service);
  chrome::ShowSettingsSubPage(browser(), "tabs/search");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string menu =
      "document.querySelector('select[aria-label=\"Search engine\"]')";
  ASSERT_TRUE(
      WaitFor(menu + " && " + menu + ".options.length > 1").ExtractBool());

  // The first engine that isn't the default.
  const std::string other =
      content::EvalJs(window()->web_contents(),
                      "[..." + menu + ".options].find(o => !o.selected).value")
          .ExtractString();
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              menu + ".value = '" + other + "';" + menu +
                                  ".dispatchEvent(new Event('change'));"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return base::NumberToString(
               service->GetDefaultSearchProvider()->id().value()) == other;
  }));
}

// Profiles: the profile's name is saved when the field is left.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, ProfileName) {
  chrome::ShowSettingsSubPage(browser(), "profiles/profiles");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string field =
      "document.querySelector('[data-row=\"profileName\"] input')";
  ASSERT_TRUE(WaitFor(field + " && " + field + ".value").ExtractString() != "");
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              field + ".value = 'Work';" + field +
                                  ".dispatchEvent(new Event('change'));"));
  ProfileAttributesEntry* entry =
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile()->GetPath());
  ASSERT_TRUE(entry);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return entry->GetLocalProfileName() == u"Work"; }));
}

// Profiles lists every profile: another one's name is saved too.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, RenamesAnotherProfile) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
  chrome::ShowSettingsSubPage(browser(), "profiles/profiles");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string field = content::JsReplace(
      "document.querySelector('input[data-profile-id=\"' + $1 + '\"]')",
      other.GetBaseName().AsUTF8Unsafe());
  ASSERT_TRUE(WaitFor(field).is_ok());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              field + ".value = 'Side project';" + field +
                                  ".dispatchEvent(new Event('change'));"));
  ProfileAttributesEntry* entry =
      profile_manager->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(other.GetPath());
  ASSERT_TRUE(entry);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return entry->GetLocalProfileName() == u"Side project"; }));
  // The window's own profile keeps its name.
  EXPECT_NE(profile_manager->GetProfileAttributesStorage()
                .GetProfileAttributesWithPath(profile()->GetPath())
                ->GetLocalProfileName(),
            u"Side project");
}

// Profiles: "New profile" makes one, which joins the switcher; the list shows
// it.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, CreatesProfile) {
  ProfileAttributesStorage& storage =
      g_browser_process->profile_manager()->GetProfileAttributesStorage();
  const size_t before = storage.GetNumberOfProfiles();
  chrome::ShowSettingsSubPage(browser(), "profiles/profiles");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  ASSERT_TRUE(
      WaitFor("document.querySelector('[data-row=\"addProfile\"]')").is_ok());
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('[data-row=\"addProfile\"]').click()"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return storage.GetNumberOfProfiles() == before + 1; }));
  EXPECT_EQ(WaitFor("document.querySelectorAll('.profile-row').length === " +
                    base::NumberToString(before + 1))
                .ExtractBool(),
            true);
}

// Profiles: another profile is deleted once confirmed.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, DeletesProfile) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
  const base::FilePath path = other.GetPath();
  chrome::ShowSettingsSubPage(browser(), "profiles/profiles");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string id = other.GetBaseName().AsUTF8Unsafe();
  const std::string ask = content::JsReplace(
      "document.querySelector('.profile-row button[data-profile-id=\"' + $1 + "
      "'\"]')",
      id);
  ASSERT_TRUE(WaitFor(ask).is_ok());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), ask + ".click()"));
  const std::string confirm = content::JsReplace(
      "document.querySelector('.confirm-row:not([hidden]) "
      "button[data-profile-id=\"' + $1 + '\"]')",
      id);
  ASSERT_TRUE(WaitFor(confirm).is_ok());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), confirm + ".click()"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    ProfileAttributesEntry* entry =
        profile_manager->GetProfileAttributesStorage()
            .GetProfileAttributesWithPath(path);
    return !entry || entry->IsOmitted();
  }));
}

// Spaces lists every profile's spaces, and edits, adds, moves and deletes
// another profile's.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, SpacesPaneEditsAnyProfile) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
  SpaceService* service = SpaceService::Get(&other);
  {
    base::RunLoop loaded;
    service->RunWhenLoaded(loaded.QuitClosure());
    loaded.Run();
  }
  SpaceDirectory::Get()->List(&other);
  SpaceList& list = service->space_list();
  ASSERT_EQ(list.spaces().size(), 1u);
  SpaceModel& home = *list.spaces()[0];
  const std::string home_id = home.id().AsLowercaseString();

  chrome::ShowSettingsSubPage(browser(), "profiles/spaces");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  content::WebContents* page = window()->web_contents();

  // Rename it.
  const std::string name = content::JsReplace(
      "document.querySelector('input.space-name[data-space-id=\"' + $1 + "
      "'\"]')",
      home_id);
  ASSERT_TRUE(WaitFor(name).is_ok());
  ASSERT_TRUE(
      content::ExecJs(page, name + ".value = 'Errands';" + name +
                                ".dispatchEvent(new Event('change'));"));
  ASSERT_TRUE(base::test::RunUntil([&] { return home.name() == u"Errands"; }));

  // Add one to that profile.
  const std::string add = content::JsReplace(
      "document.querySelector('.group-header button[data-profile-id=\"' + $1 "
      "+ '\"]')",
      other.GetBaseName().AsUTF8Unsafe());
  ASSERT_TRUE(content::ExecJs(page, add + ".click()"));
  ASSERT_TRUE(base::test::RunUntil([&] { return list.spaces().size() == 2u; }));
  SpaceModel& added = *list.spaces()[1];
  const std::string added_id = added.id().AsLowercaseString();

  // Move the new one above Errands.
  const std::string up = content::JsReplace(
      "document.querySelector('button.move[data-step=\"up\"][data-space-id="
      "\"' + $1 + '\"]')",
      added_id);
  ASSERT_TRUE(WaitFor(up + " && !" + up + ".disabled").is_ok());
  ASSERT_TRUE(content::ExecJs(page, up + ".click()"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    std::vector<SpaceDirectory::Entry> spaces =
        SpaceDirectory::Get()->GetSpaces();
    auto at = [&](const SpaceModel* space) {
      return std::ranges::find(spaces, space, &SpaceDirectory::Entry::space);
    };
    return at(&added) < at(&home);
  }));

  // Delete Errands, once confirmed.
  const std::string edit = content::JsReplace(
      "document.querySelector('.space-row button[aria-expanded]"
      "[data-space-id=\"' + $1 + '\"]')",
      home_id);
  ASSERT_TRUE(content::ExecJs(page, edit + ".click()"));

  // Give Errands an emoji from the picker, found by a keyword.
  const std::string emoji = "document.querySelector('.space-details "
                            ".emoji-choice')";
  ASSERT_TRUE(WaitFor(emoji).is_ok());
  ASSERT_TRUE(content::ExecJs(page, emoji + ".click()"));
  const std::string picker =
      "document.querySelector('compass-emoji-picker')?.shadowRoot";
  ASSERT_TRUE(WaitFor(picker + "?.querySelector('.emoji')").is_ok());
  // Compass UI's picker, in Compass's words: every group's name and the
  // search field's.
  EXPECT_EQ(content::EvalJs(page, R"((() => {
      const picker = document.querySelector('compass-emoji-picker');
      const tab = picker.shadowRoot.querySelector('.group[data-group=smileys]');
      return Object.keys(picker.labels.groupNames).length + ' ' +
          (tab.title === picker.labels.groupNames.smileys) + ' ' +
          picker.shadowRoot.querySelector('#search').placeholder;
    })())"),
            "9 true Search emoji");
  ASSERT_TRUE(content::ExecJs(
      page, "const search = " + picker + ".querySelector('#search');" +
                "search.value = 'laundry';" +
                "search.dispatchEvent(new Event('input'));"));
  const std::string basket =
      picker + "?.querySelector('.emoji[data-emoji=\"🧺\"]')";
  ASSERT_TRUE(WaitFor(basket).is_ok());
  ASSERT_TRUE(content::ExecJs(page, basket + ".click()"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return home.icon() == *SpaceIcon::Emoji("🧺"); }));
  // The picker closes; the button shows it.
  EXPECT_EQ(WaitFor("!" + picker + " && " + emoji +
                    ".textContent.trim() === '🧺'"),
            true);

  const std::string ask = content::JsReplace(
      "document.querySelector('.space-details .space-detail-row "
      "button.danger[data-space-id=\"' + $1 + '\"]')",
      home_id);
  ASSERT_TRUE(WaitFor(ask).is_ok());
  ASSERT_TRUE(content::ExecJs(page, ask + ".click()"));
  const std::string confirm = content::JsReplace(
      "document.querySelector('.confirm-row:not([hidden]) "
      "button[data-space-id=\"' + $1 + '\"]')",
      home_id);
  ASSERT_TRUE(WaitFor(confirm).is_ok());
  ASSERT_TRUE(content::ExecJs(page, confirm + ".click()"));
  ASSERT_TRUE(base::test::RunUntil([&] { return list.spaces().size() == 1u; }));
  EXPECT_EQ(list.spaces()[0].get(), &added);
}

// Privacy (phase 3): page info's "Site settings" lands on the site, whose
// permissions change and reset there.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, PrivacySitePermissions) {
  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile());
  const GURL site("https://example.com/");
  map->SetContentSettingDefaultScope(site, site,
                                     ContentSettingsType::MEDIASTREAM_CAMERA,
                                     CONTENT_SETTING_BLOCK);
  // Page info's way: a tab at chrome://settings/content/siteDetails?site=,
  // which the throttle turns into the window.
  chrome::ShowSiteSettings(browser(), site);
  ASSERT_TRUE(base::test::RunUntil([&] { return !!window(); }));
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string camera =
      "document.querySelector('select[data-type=\"media-stream-camera\"]')";
  // PermissionValue::kBlock.
  EXPECT_EQ(WaitFor(camera + " && " + camera + ".value"), "2");

  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              camera + ".value = '1';" + camera +
                                  ".dispatchEvent(new Event('change'));"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return map->GetContentSetting(site, site,
                                  ContentSettingsType::MEDIASTREAM_CAMERA) ==
           CONTENT_SETTING_ALLOW;
  }));

  ASSERT_TRUE(
      content::ExecJs(window()->web_contents(),
                      "[...document.querySelectorAll('.actions button')].find("
                      "b => b.textContent.includes('Reset')).click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    content_settings::SettingInfo info;
    map->GetWebsiteSetting(site, site, ContentSettingsType::MEDIASTREAM_CAMERA,
                           &info);
    return info.primary_pattern.MatchesAllHosts();
  }));
}

// Privacy › Permissions: a default changes there.
// Spaces pane → Export (docs/design/spaces.md, "Export"): the file the user
// picks gets every space's pinned tabs as a bookmarks file.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, SpacesPaneExports) {
  SpaceService* service = SpaceService::Get(browser()->GetProfile());
  {
    base::RunLoop loaded;
    service->RunWhenLoaded(loaded.QuitClosure());
    loaded.Run();
  }
  SpaceModel& space = service->space_list().active_space();
  space.SetName(u"Errands");
  space.AddTab(space.pinned_root(), 0, GURL("https://example.com/list"),
               u"Shopping list");

  ui::FakeSelectFileDialog::Factory* factory =
      ui::FakeSelectFileDialog::RegisterFactory();
  base::RunLoop opened;
  factory->SetOpenCallback(opened.QuitClosure());
  chrome::ShowSettingsSubPage(browser(), "profiles/spaces");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string button = "document.querySelector('#exportAll')";
  ASSERT_TRUE(WaitFor(button).is_ok());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), button + ".click()"));
  opened.Run();
  EXPECT_EQ(factory->GetLastDialog()->title(), u"Export Spaces");

  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath path = dir.GetPath().AppendASCII("spaces.html");
  ASSERT_TRUE(factory->GetLastDialog()->CallFileSelected(path, "html"));
  std::string html;
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return base::ReadFileToString(path, &html) && !html.empty(); }));
  EXPECT_TRUE(html.starts_with("<!DOCTYPE NETSCAPE-Bookmark-file-1>"));
  EXPECT_NE(html.find("<DT><H3>Errands</H3>"), std::string::npos);
  EXPECT_NE(html.find("<DT><A HREF=\"https://example.com/list\">Shopping "
                      "list</A>"),
            std::string::npos);
}

IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, PrivacyPermissionDefaults) {
  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile());
  chrome::ShowSettingsSubPage(browser(), "content");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string popups =
      "document.querySelector('select[data-type=\"popups\"]')";
  ASSERT_TRUE(WaitFor("!!" + popups).ExtractBool());
  const ContentSetting before =
      map->GetDefaultContentSetting(ContentSettingsType::POPUPS);
  const std::string other = before == CONTENT_SETTING_BLOCK ? "1" : "2";
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              popups + ".value = '" + other + "';" + popups +
                                  ".dispatchEvent(new Event('change'));"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return map->GetDefaultContentSetting(ContentSettingsType::POPUPS) != before;
  }));
}

// Privacy › Ad blocker: the blocking level shows the built-in lists' level
// and sets it, as the Compass Shield's panel does.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, PrivacyBlockingLevel) {
  adblock::AdBlockService* service = adblock::AdBlockService::Get();
  ASSERT_TRUE(service);
  PrefService* local_state = g_browser_process->local_state();
  adblock::SetBlockingLevel(*service, adblock::BlockingLevel::kStrict);
  chrome::ShowSettingsSubPage(browser(), "privacy/adBlocker");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string level =
      "document.querySelector('[data-row=\"blockingLevel\"] select')";
  // kStrict is 1.
  EXPECT_EQ(WaitFor(level + " && " + level + ".value === '1' && " + level +
                    ".value"),
            "1");

  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              level + ".value = '0';" + level +
                                  ".dispatchEvent(new Event('change'));"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return adblock::GetBlockingLevel(local_state) ==
           adblock::BlockingLevel::kStandard;
  }));

  // A change elsewhere (the panel, the lists) shows.
  adblock::SetBlockingLevel(*service, adblock::BlockingLevel::kStrictest);
  EXPECT_EQ(WaitFor(level + ".value === '2' && " + level + ".value"), "2");
}

// Privacy: the cookies menu and Safe Browsing write their prefs, and Clear
// browsing data clears and keeps its choices.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, PrivacyPrefsAndClearing) {
  PrefService* prefs = profile()->GetPrefs();
  chrome::ShowSettingsSubPage(browser(), "privacy/tracking");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string cookies =
      "document.querySelector('select[aria-label=\"Third-party cookies\"]')";
  ASSERT_TRUE(WaitFor("!!" + cookies).ExtractBool());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              cookies + ".value = '1';" + cookies +
                                  ".dispatchEvent(new Event('change'));"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return prefs->GetInteger(::prefs::kCookieControlsMode) == 1; }));

  chrome::ShowSettingsSubPage(browser(), "privacy/security");
  ASSERT_TRUE(WaitFor("!!document.querySelector("
                      "'select[aria-label=\"Safe Browsing\"]')")
                  .ExtractBool());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
      const level = document.querySelector(
          'select[aria-label="Safe Browsing"]');
      level.value = '0';
      level.dispatchEvent(new Event('change'));)"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !prefs->GetBoolean(::prefs::kSafeBrowsingEnabled); }));
  // No Enhanced level (docs/design/privacy.md, "Safe Browsing").
  EXPECT_EQ(content::EvalJs(window()->web_contents(), R"(
      Array.from(document.querySelector('select[aria-label="Safe Browsing"]')
                     .options, o => o.value).join())"),
            "1,0");

  // Clearing is on Browsing data's page itself.
  chrome::ShowSettingsSubPage(browser(), "clearBrowserData");
  ASSERT_TRUE(WaitFor("location.pathname === '/privacy/browsingData' && "
                      "!!document.querySelector('input.check')")
                  .ExtractBool());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
      for (const box of document.querySelectorAll('input.check')) {
        if (box.checked !== (box.dataset.key === 'cache')) {
          box.click();
        }
      }
      document.querySelector('.actions .accent').click();)"));
  EXPECT_EQ(WaitFor("document.querySelector('.actions .accent')"
                    ".textContent.trim() === 'Cleared'"),
            true);
  EXPECT_TRUE(prefs->GetBoolean(browsing_data::prefs::kDeleteCache));
  EXPECT_FALSE(prefs->GetBoolean(browsing_data::prefs::kDeleteBrowsingHistory));
}

// Passwords (phase 4): a saved password is listed, never with its secret,
// and removed there; so is an address. The switches write their prefs.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, PasswordsPane) {
  scoped_refptr<password_manager::PasswordStoreInterface> store =
      ProfilePasswordStoreFactory::GetForProfile(
          profile(), ServiceAccessType::EXPLICIT_ACCESS);
  password_manager::StoredCredential credential;
  credential.signon_realm = "https://example.com/";
  credential.url = GURL("https://example.com/login");
  credential.username_value = u"ada";
  credential.password_value =
      password_manager::PasswordString(u"correct horse battery staple");
  credential.in_store = password_manager::PasswordForm::Store::kProfileStore;
  base::RunLoop added;
  store->AddLogin(std::move(credential), added.QuitClosure());
  added.Run();

  autofill::PersonalDataManager* data =
      autofill::PersonalDataManagerFactory::GetForBrowserContext(profile());
  autofill::AutofillProfile address(autofill::AddressCountryCode("US"));
  address.SetRawInfo(autofill::NAME_FULL, u"Ada Lovelace");
  address.SetRawInfo(autofill::ADDRESS_HOME_LINE1, u"12 St James's Square");
  address.SetRawInfo(autofill::ADDRESS_HOME_CITY, u"London");
  data->address_data_manager().AddProfile(address);

  chrome::ShowSettingsSubPage(browser(), "passwords");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  // The main view counts the passwords; the list is a view of its own.
  EXPECT_EQ(WaitFor("document.querySelector("
                    "'[data-row=\"savedPasswords\"] .row-count')"
                    "?.textContent === '1'"),
            true);
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('button[data-row=\"savedPasswords\"]')"
      ".click();"));
  EXPECT_EQ(WaitFor("document.querySelector('.password-row .row-detail')"
                    "?.textContent"),
            "ada");
  EXPECT_EQ(content::EvalJs(window()->web_contents(), "location.search"),
            "?view=passwords");
  // The page has no password until the user asks (and authenticates).
  EXPECT_EQ(content::EvalJs(window()->web_contents(),
                            "document.body.textContent.includes("
                            "'correct horse')"),
            false);

  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('[aria-label=\"Remove example.com\"]')"
      ".click();"));
  EXPECT_EQ(WaitFor("!document.querySelector('.password-row')"), true);

  // Back (the empty list may have gone back already), then the Addresses
  // page, from the section's list.
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              "document.querySelector('#sections .back')"
                              "?.click();"));
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('.page-item[data-path="
      "\"passwords/addresses\"]').click();"));
  EXPECT_EQ(WaitFor("[...document.querySelectorAll('.row-label')].some("
                    "l => l.textContent === 'Ada Lovelace')"),
            true);

  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
      [...document.querySelectorAll('.control-row')].find(
          r => r.textContent.includes('Ada Lovelace'))
          .querySelector('button[data-guid]:last-of-type').click();)"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return data->address_data_manager().GetProfiles().empty(); }));

  // The switches are on the Passwords page.
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              "document.querySelector('.page-item[data-path="
                              "\"passwords\"]').click();"));
  ASSERT_TRUE(WaitFor("!!document.querySelector("
                      "'input[data-pref=\"credentials_enable_service\"]')")
                  .ExtractBool());
  PrefService* prefs = profile()->GetPrefs();
  const bool offer =
      prefs->GetBoolean(password_manager::prefs::kCredentialsEnableService);
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('input[data-pref=\"credentials_enable_service"
      "\"]').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return prefs->GetBoolean(
               password_manager::prefs::kCredentialsEnableService) != offer;
  }));
}

// Advanced (phase 5): Hibernate inactive tabs writes Local State's prefs
// (Never, a delay, Custom, Automatically, the pinned tabs' switch), a
// channel that
// isn't one is refused, and Reset puts upstream's settings back. The version
// is About's now.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, AdvancedPane) {
  PrefService* local_state = g_browser_process->local_state();
  local_state->SetInteger(
      performance_manager::user_tuning::prefs::kMemorySaverModeState, 0);
  HostContentSettingsMap *map =
      HostContentSettingsMapFactory::GetForProfile(profile());
  const ContentSetting popups =
      map->GetDefaultContentSetting(ContentSettingsType::POPUPS);
  map->SetDefaultContentSetting(ContentSettingsType::POPUPS,
                                popups == CONTENT_SETTING_ALLOW
                                    ? CONTENT_SETTING_BLOCK
                                    : CONTENT_SETTING_ALLOW);

  chrome::ShowSettingsSubPage(browser(), "performance");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  ASSERT_TRUE(
      WaitFor("!!document.querySelector("
              "'compass-settings-advanced-pane [data-row=\"memorySaver\"]')")
          .ExtractBool());
  EXPECT_EQ(content::EvalJs(window()->web_contents(),
                            "!!document.querySelector("
                            "'compass-settings-advanced-pane "
                            "[data-row=\"updates\"]')"),
            false);

  // "Hibernate inactive tabs": a delay turns Memory Saver on with it.
  constexpr char kChoose[] = R"(
      (() => {
        const select =
            document.querySelector('[data-row="memorySaver"] select');
        select.value = $1;
        select.dispatchEvent(new Event('change'));
      })())";
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              content::JsReplace(kChoose, "5")));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return local_state->GetInteger(performance_manager::user_tuning::prefs::
                                       kMemorySaverModeState) == 2 &&
           local_state->GetInteger(compass::kHibernateAfterMinutes) == 5;
  }));
  // Custom: the minutes field takes 1 to 1440, and refuses the rest.
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              content::JsReplace(kChoose, "custom")));
  ASSERT_TRUE(WaitFor("!!document.querySelector("
                      "'[data-row=\"hibernateMinutes\"] input')")
                  .ExtractBool());
  constexpr char kType[] = R"(
      (() => {
        const input =
            document.querySelector('[data-row="hibernateMinutes"] input');
        input.value = $1;
        input.dispatchEvent(new Event('change'));
        return input.value;
      })())";
  EXPECT_EQ(content::EvalJs(window()->web_contents(),
                            content::JsReplace(kType, "5000")),
            "5");
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              content::JsReplace(kType, "42")));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return local_state->GetInteger(compass::kHibernateAfterMinutes) == 42;
  }));
  // The pinned tabs' switch, then Never and Automatically.
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('[data-row=\"keepPinnedActive\"] input')"
      ".click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return local_state->GetBoolean(compass::kKeepPinnedTabsActive); }));
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              content::JsReplace(kChoose, "never")));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return local_state->GetInteger(performance_manager::user_tuning::prefs::
                                       kMemorySaverModeState) == 0;
  }));
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              content::JsReplace(kChoose, "auto")));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return local_state->GetInteger(performance_manager::user_tuning::prefs::
                                       kMemorySaverModeState) == 2 &&
           local_state->GetInteger(compass::kHibernateAfterMinutes) == 0;
  }));

  // Not a channel: refused.
  EXPECT_EQ(content::EvalJs(window()->web_contents(), R"(
      (async () => {
        const {SettingsWindowBrowserProxy} =
            await import('/settings_window/browser_proxy.js');
        const {ok} = await SettingsWindowBrowserProxy.getInstance()
            .handler.setPref('compass.update_channel', '"nightly"');
        return ok;
      })())"),
            false);

  // Reset is on System › About.
  chrome::ShowSettingsSubPage(browser(), "system/about");
  ASSERT_TRUE(
      WaitFor("!!document.querySelector('[data-row=\"reset\"] .pill')")
          .ExtractBool());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
      document.querySelector('[data-row="reset"] .pill').click();)"));
  ASSERT_TRUE(
      WaitFor("!document.querySelector('.confirm-row').hidden").ExtractBool());
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('.confirm-row .danger').click();"));
  EXPECT_EQ(WaitFor("document.querySelector('[data-row=\"reset\"] "
                    ".row-detail').textContent.trim() === "
                    "'Settings were reset.'"),
            true);
  EXPECT_EQ(map->GetDefaultContentSetting(ContentSettingsType::POPUPS),
            CONTENT_SETTING_BLOCK);
}

// General › Manage search engines (phase 5b): a site search is refused with
// a shortcut that has a space, added once it hasn't, then removed.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, SearchEngineManager) {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile());
  search_test_utils::WaitForTemplateURLServiceToLoad(service);
  chrome::ShowSettingsSubPage(browser(), "searchEngines");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  ASSERT_TRUE(
      WaitFor("!!document.querySelector('[data-engine]')").ExtractBool());

  const std::string fill = R"(
      (keyword) => {
        document.querySelector('.group-header .pill').click();
        return new Promise(resolve => setTimeout(() => {
          for (const [field, value] of [
                   ['name', 'Docs'], ['keyword', keyword],
                   ['url', 'https://docs.example.com/search?q=%s']]) {
            const input = document.querySelector(`[data-field="${field}"]`);
            input.value = value;
            input.dispatchEvent(new Event('input'));
          }
          setTimeout(() => {
            document.querySelector('.actions .accent').click();
            resolve(true);
          }, 50);
        }, 50));
      })";
  ASSERT_TRUE(
      content::ExecJs(window()->web_contents(), "(" + fill + ")('my docs');"));
  EXPECT_EQ(WaitFor("document.querySelector('.actions .error')?.textContent"
                    ".includes('shortcut')"),
            true);
  EXPECT_FALSE(service->GetTemplateURLForKeyword(u"my docs"));

  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
      const keyword = document.querySelector('[data-field="keyword"]');
      keyword.value = 'docs';
      keyword.dispatchEvent(new Event('input'));
      setTimeout(() => document.querySelector('.actions .accent').click(), 50);)"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !!service->GetTemplateURLForKeyword(u"docs"); }));
  const std::string id = base::NumberToString(
      service->GetTemplateURLForKeyword(u"docs")->id().value());
  EXPECT_EQ(WaitFor("!!document.querySelector('[data-engine=\"" + id + "\"]')"),
            true);

  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "[...document.querySelectorAll('[data-engine=\"" + id +
          "\"] .pill')].find(b => b.textContent.trim() === 'Remove')"
          ".click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !service->GetTemplateURLForKeyword(u"docs"); }));
}

// General › Languages (phase 5c): a language is added, moved first, and
// translation for it turned off; then removed.
// Whether |code| is one of the accept languages (a whole entry: "is" isn't
// in "en-US,it").
bool HasAcceptLanguage(PrefService* prefs, std::string_view code) {
  const std::string languages =
      prefs->GetString(language::prefs::kAcceptLanguages);
  return std::ranges::contains(
      base::SplitStringPiece(languages, ",", base::TRIM_WHITESPACE,
                             base::SPLIT_WANT_NONEMPTY),
      code);
}

// Icelandic: a language no test machine should have already (win1's Windows
// is in Italian, which the test first used). Buttons are found by language
// code and verb, as their names are in the UI's language (Italian on win1).
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, LanguagesEditor) {
  PrefService* prefs = profile()->GetPrefs();
  chrome::ShowSettingsSubPage(browser(), "languages");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  ASSERT_TRUE(WaitFor("!!document.querySelector('[data-code=\"is\"]"
                      "[aria-label^=\"Add \"]')")
                  .ExtractBool());
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('[data-code=\"is\"][aria-label^=\"Add \"]')"
      ".click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return HasAcceptLanguage(prefs, "is");
  }));

  // Up until it's first.
  for (int i = 0; i < 5; ++i) {
    if (prefs->GetString(language::prefs::kAcceptLanguages).starts_with("is")) {
      break;
    }
    ASSERT_TRUE(WaitFor("(() => { const b = document.querySelector("
                        "'[data-code=\"is\"][aria-label^=\"Move \"]"
                        "[aria-label$=\" up\"]'); "
                        "return b && !b.disabled; })()")
                    .ExtractBool());
    const std::string before =
        prefs->GetString(language::prefs::kAcceptLanguages);
    ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                                "document.querySelector('[data-code=\"is\"]"
                                "[aria-label^=\"Move "
                                "\"][aria-label$=\" up\"]').click();"));
    ASSERT_TRUE(base::test::RunUntil([&] {
      return prefs->GetString(language::prefs::kAcceptLanguages) != before;
    }));
  }
  EXPECT_TRUE(
      prefs->GetString(language::prefs::kAcceptLanguages).starts_with("is"));

  // Added languages start blocked (the user reads them), as upstream's;
  // the switch flips that.
  const bool blocked =
      ChromeTranslateClient::CreateTranslatePrefs(prefs)->IsBlockedLanguage(
          "is");
  EXPECT_EQ(WaitFor("document.querySelector('[data-code=\"is\"]"
                    "[aria-label^=\"Offer "
                    "to translate \"]').checked === " +
                    std::string(blocked ? "false" : "true")),
            true);
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('[data-code=\"is\"][aria-label^=\"Offer to "
      "translate \"]').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ChromeTranslateClient::CreateTranslatePrefs(prefs)
               ->IsBlockedLanguage("is") != blocked;
  }));

  ASSERT_TRUE(WaitFor("!!document.querySelector('[data-code=\"is\"]"
                      "[aria-label^=\"Remove \"]')")
                  .ExtractBool());
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('[data-code=\"is\"][aria-label^=\"Remove "
      "\"]').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !HasAcceptLanguage(prefs, "is");
  }));
}

// General › Languages › Translation (docs/design/translation.md, T5): a
// downloaded language is listed with its size and removed through
// upstream's installer, which forgets it and deletes its folder; the switch
// is the consent to download.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, TranslationLanguages) {
  using on_device_translation::GetComponentPathPrefName;
  using on_device_translation::GetLanguagePackComponentConfig;
  using on_device_translation::GetRegisteredFlagPrefName;
  using on_device_translation::LanguagePackKey;
  PrefService* local_state = g_browser_process->local_state();
  const auto& config = GetLanguagePackComponentConfig(LanguagePackKey::kDe_En);
  base::FilePath pack =
      translate::PackInstaller::Get().packs_dir().AppendASCII("de_en");
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::CreateDirectory(pack.AppendASCII("de-en")));
    ASSERT_TRUE(base::WriteFile(pack.AppendASCII("de-en").AppendASCII(
                                    "model.bin"),
                                std::string(3 * 1000 * 1000, 'x')));
  }
  local_state->SetFilePath(GetComponentPathPrefName(config), pack);
  local_state->SetBoolean(GetRegisteredFlagPrefName(config), true);

  chrome::ShowSettingsSubPage(browser(), "languages");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  // "3 MB", in the UI's language.
  EXPECT_EQ(WaitFor("(() => { const row = document.querySelector("
                    "'[data-pack-row=\"de_en\"]'); return !!row && "
                    "/3/.test(row.querySelector('.row-detail').textContent); "
                    "})()"),
            true);

  ASSERT_FALSE(local_state->GetBoolean(translate::kModelDownloadsAllowed));
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              "document.getElementById('downloadTranslations')"
                              ".click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return local_state->GetBoolean(translate::kModelDownloadsAllowed);
  }));

  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('[data-pack=\"de_en\"]').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return local_state->GetFilePath(GetComponentPathPrefName(config)).empty();
  }));
  EXPECT_FALSE(local_state->GetBoolean(GetRegisteredFlagPrefName(config)));
  ASSERT_TRUE(base::test::RunUntil([&] {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return !base::PathExists(pack);
  }));
  EXPECT_EQ(WaitFor("!document.querySelector('[data-pack-row]')"), true);
}

// Passwords › the card and address editors (phase 5d): a card is refused
// with a number that isn't one, added with one; an address is added, then
// edited.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, CardAndAddressEditors) {
  autofill::PersonalDataManager* data =
      autofill::PersonalDataManagerFactory::GetForBrowserContext(profile());
  // Upstream's payments section is the cards' view.
  chrome::ShowSettingsSubPage(browser(), "payments");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  content::WebContents* page = window()->web_contents();
  // Sets the fields (data-field) of the open editor, then clicks Save.
  const std::string fill_and_save = R"(
      (fields) => new Promise(resolve => setTimeout(() => {
        for (const [field, value] of Object.entries(fields)) {
          const input = document.querySelector(`[data-field="${field}"]`);
          input.value = value;
          input.dispatchEvent(new Event(
              input.tagName === 'SELECT' ? 'change' : 'input'));
        }
        setTimeout(() => {
          [...document.querySelectorAll('.actions .accent')]
              .find(b => b.offsetParent).click();
          resolve(true);
        }, 50);
      }, 50)))";
  const std::string click = R"(
      (label) => [...document.querySelectorAll('button.pill')]
                     .find(b => b.textContent.trim() === label).click())";

  ASSERT_TRUE(WaitFor("[...document.querySelectorAll('button.pill')].some("
                      "b => b.textContent.trim() === 'Add Card…')")
                  .ExtractBool());
  ASSERT_TRUE(content::ExecJs(page, "(" + click + ")('Add Card…');"));
  ASSERT_TRUE(content::ExecJs(
      page,
      "(" + fill_and_save +
          ")({nameOnCard: 'Ada Lovelace', number: '4111 1111 1111 1112'});"));
  EXPECT_EQ(WaitFor("document.querySelector('.actions .error:not([hidden])')"
                    "?.textContent.includes('number')"),
            true);
  ASSERT_TRUE(content::ExecJs(
      page, "(" + fill_and_save + ")({number: '4111 1111 1111 1111'});"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return data->payments_data_manager().GetCreditCards().size() == 1u;
  }));
  EXPECT_EQ(data->payments_data_manager().GetCreditCards()[0]->LastFourDigits(),
            u"1111");

  // The Addresses page, from the section's list.
  ASSERT_TRUE(content::ExecJs(page,
                              "document.querySelector('.page-item[data-path="
                              "\"passwords/addresses\"]').click();"));
  ASSERT_TRUE(WaitFor("[...document.querySelectorAll('button.pill')].some("
                      "b => b.textContent.trim() === 'Add Address…')")
                  .ExtractBool());
  ASSERT_TRUE(content::ExecJs(page, "(" + click + ")('Add Address…');"));
  ASSERT_TRUE(content::ExecJs(
      page, "(" + fill_and_save +
                ")({countryCode: 'GB', fullName: 'Ada Lovelace', "
                "street: '12 St James\\'s Square', city: 'London'});"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return data->address_data_manager().GetProfiles().size() == 1u; }));
  const std::string guid =
      data->address_data_manager().GetProfiles()[0]->guid();
  EXPECT_EQ(data->address_data_manager().GetProfiles()[0]->GetRawInfo(
                autofill::ADDRESS_HOME_CITY),
            u"London");

  ASSERT_TRUE(
      WaitFor("!!document.querySelector('[data-guid=\"" + guid + "\"]')")
          .ExtractBool());
  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelector('[data-guid=\"" + guid + "\"]').click();"));
  ASSERT_TRUE(WaitFor("document.querySelector('[data-field=\"city\"]')?.value "
                      "=== 'London'")
                  .ExtractBool());
  ASSERT_TRUE(
      content::ExecJs(page, "(" + fill_and_save + ")({city: 'Cambridge'});"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    const autofill::AutofillProfile* address =
        data->address_data_manager().GetProfileByGUID(guid);
    return address &&
           address->GetRawInfo(autofill::ADDRESS_HOME_CITY) == u"Cambridge";
  }));
}

// AI, General and Passwords views (docs/design/settings-window.md, "Pages
// and views"): each opens from its path with a way back, and hides the
// pane's header while shown.

// General › Fonts: the font menus are a view of their own.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, GeneralFontsView) {
  chrome::ShowSettingsSubPage(browser(), "fonts");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  content::WebContents* page = window()->web_contents();
  EXPECT_EQ(WaitFor("document.querySelector("
                    "'select[data-pref=\"webkit.webprefs.fonts.standard.Zyyy"
                    "\"]') && document.querySelector('.subpage-title')"
                    "?.textContent"),
            "Fonts");
  // The view names itself, not the page.
  EXPECT_EQ(content::EvalJs(page, "!!document.querySelector('.page-header')"),
            false);

  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelector('#sections .back').click();"));
  EXPECT_EQ(WaitFor("!!document.querySelector('button[data-row=\"fonts\"]') "
                    "&& !!document.querySelector('.page-header') && "
                    "location.pathname + location.search"),
            "/design/pages");
  EXPECT_EQ(content::EvalJs(
                page,
                "!!document.querySelector('[data-row=\"minimumFontSize\"]')"),
            false);
}

// Search finds a row in a view, and opens the view.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, SearchOpensAView) {
  chrome::ShowSettings(browser());
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  ASSERT_TRUE(
      WaitFor("!!document.querySelector('#searchInput')").ExtractBool());
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
      const input = document.querySelector('#searchInput');
      input.value = 'Minimum font size';
      input.dispatchEvent(new Event('input'));)"));
  ASSERT_TRUE(WaitFor("!!document.querySelector('#results .row')")
                  .ExtractBool());
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('#results .row').click();"));
  EXPECT_EQ(WaitFor("document.querySelector("
                    "'[data-row=\"minimumFontSize\"]') && "
                    "location.pathname + location.search"),
            "/design/pages?view=fonts");
}

// Passwords › Cards: the cards' view, from upstream's payments section.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, PasswordsCardsView) {
  chrome::ShowSettingsSubPage(browser(), "payments");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  EXPECT_EQ(WaitFor("document.querySelector('[data-row=\"addCard\"]') && "
                    "location.pathname + ' ' + "
                    "document.querySelector('.page-title')?.textContent"),
            "/passwords/cards Cards");
  // The page has the switch that saves them, above the list.
  EXPECT_EQ(content::EvalJs(window()->web_contents(),
                            "!!document.querySelector('[data-row=\"saveCards"
                            "\"]')"),
            true);
}

// AI › Connection: who answers is a page of the AI section, the AI element
// at its view, under the page's title and way back rather than the view's.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, AIConnectionView) {
  chrome::ShowSettingsSubPage(browser(), "claude?view=connection");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  content::WebContents* page = window()->web_contents();
  EXPECT_EQ(WaitFor("(() => {"
                    "  const view = document.querySelector("
                    "      'compass-claude-page [data-page-view=\"connection"
                    "\"]');"
                    "  return view && !view.hidden && "
                    "      location.pathname + ' ' + "
                    "      document.querySelector('.page-title').textContent;"
                    "})()"),
            "/ai/connection Connection");
  EXPECT_EQ(content::EvalJs(page,
                            "document.querySelector('compass-claude-page "
                            "[data-page-view=\"main\"]').hidden"),
            true);
  // One way back: the window's.
  EXPECT_EQ(content::EvalJs(
                page,
                "[...document.querySelectorAll('.back, .subpage-title')]"
                ".filter(e => e.offsetParent).map(e => e.id).join(',')"),
            "pageBack");

  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelector('#pageBack').click();"));
  EXPECT_EQ(WaitFor("document.querySelector('#connectionRowDetail')"
                    "?.textContent.length > 0"),
            true);
  EXPECT_EQ(WaitFor("!document.querySelector('compass-claude-page "
                    "[data-page-view=\"main\"]').hidden && "
                    "location.pathname + location.search"),
            "/ai");
}

// Privacy › Safety check (phase 5e): Safe Browsing off is flagged and
// turned on there; with no extensions, there are none to flag.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, SafetyCheck) {
  PrefService* prefs = profile()->GetPrefs();
  safe_browsing::SetSafeBrowsingState(
      prefs, safe_browsing::SafeBrowsingState::NO_SAFE_BROWSING);
  chrome::ShowSettingsSubPage(browser(), "safetyCheck");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  EXPECT_EQ(WaitFor("document.querySelector('[data-check=\"extensions\"] "
                    ".row-detail')?.textContent.startsWith('No ')"),
            true);
  EXPECT_EQ(WaitFor("document.querySelector('[data-check=\"safeBrowsing\"] "
                    ".status')?.hasAttribute('ok') === false"),
            true);
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('[data-check=\"safeBrowsing\"] button')"
      ".click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return prefs->GetBoolean(::prefs::kSafeBrowsingEnabled); }));
  EXPECT_EQ(WaitFor("document.querySelector('[data-check=\"safeBrowsing\"] "
                    ".status')?.hasAttribute('ok')"),
            true);
}

}  // namespace
// About: chrome://settings/help shows Compass's version and its update
// channel, in the last pane, without a pane header of the window's.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, AboutPane) {
  chrome::ShowSettingsSubPage(browser(), "help");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  EXPECT_EQ(WaitFor("document.querySelector('compass-settings-about-pane "
                    "#version')?.textContent.endsWith('· Stable')"),
            true);
  EXPECT_EQ(content::EvalJs(window()->web_contents(),
                            "location.pathname + ' ' + "
                            "!!document.querySelector('.page-header') + ' ' + "
                            "!!document.querySelector('[data-row=\"channel\"] "
                            "select')"),
            "/system false true");
  // Its icon is the vector logo, sharp at any size.
  EXPECT_EQ(WaitFor("(() => { const logo = document.querySelector("
                    "'.about-logo'); return logo.complete && "
                    "logo.naturalWidth > 0 && logo.src.endsWith('.svg'); })()"),
            true);

  // Under the version, Compass's accounts; each opens in a tab.
  EXPECT_EQ(content::EvalJs(window()->web_contents(),
                            "[...document.querySelectorAll('.about-social')]"
                            ".map(b => b.dataset.social).join(' ')"),
            "GitHub Instagram Mastodon Reddit Discord");
  const GURL discord("https://discord.gg/FGdqyTYhpP");
  TabStripModel* tabs = browser()->tab_strip_model();
  ASSERT_TRUE(content::ExecJs(
      window()->web_contents(),
      "document.querySelector('[data-social=\"Discord\"]').click();"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    for (int i = 0; i < tabs->count(); ++i) {
      if (tabs->GetWebContentsAt(i)->GetVisibleURL() == discord) {
        return true;
      }
    }
    return false;
  }));
}

// You (docs/design/settings-window.md, "You"): the card, then rows that
// open the section's pages that aren't in its list (Sync, Import), with
// their status; those pages have a way back to You.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, SubpageRows) {
  chrome::ShowSettingsSubPage(browser(), "you");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  content::WebContents* page = window()->web_contents();
  // Without the user's name, the card names the profile; it counts its
  // spaces.
  const std::string profile_name = base::UTF16ToUTF8(
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile()->GetPath())
          ->GetLocalProfileName());
  EXPECT_EQ(WaitFor("document.querySelector('#youName')?.value"),
            profile_name);
  // The user's name (the welcome page's), and the card's field changes it,
  // not the profile's.
  g_browser_process->local_state()->SetString(prefs::kUserName, "Ada");
  EXPECT_EQ(WaitFor("document.querySelector('#youName').value === 'Ada'"),
            true);
  ASSERT_TRUE(content::ExecJs(page, R"(
    const name = document.querySelector('#youName');
    name.value = ' Grace ';
    name.dispatchEvent(new Event('change'));
  )"));
  ASSERT_TRUE(base::test::RunUntil([] {
    return g_browser_process->local_state()->GetString(prefs::kUserName) ==
           "Grace";
  }));
  EXPECT_EQ(base::UTF16ToUTF8(g_browser_process->profile_manager()
                                  ->GetProfileAttributesStorage()
                                  .GetProfileAttributesWithPath(
                                      profile()->GetPath())
                                  ->GetLocalProfileName()),
            profile_name);
  EXPECT_EQ(WaitFor("document.querySelector('.you-about').textContent"),
            "1 profile · 1 space");
  // A stamp per anniversary of the first use, then the next one; the date
  // it was.
  g_browser_process->local_state()->SetTime(
      prefs::kFirstUseTime, base::Time::Now() - base::Days(2 * 366 + 10));
  EXPECT_EQ(WaitFor("!document.querySelector('.you-since').hidden && "
                    "[...document.querySelectorAll('.you-stamp')].map("
                    "stamp => stamp.querySelector('.you-stamp-count')"
                    ".textContent + (stamp.hasAttribute('data-next') ? "
                    "'+' : '')).join(' ') === '1 2 3+'"),
            true);
  // The card's hue: picked at random once and saved; a click on its arc
  // picks another, saved too.
  ASSERT_TRUE(base::test::RunUntil([] {
    return g_browser_process->local_state()->GetInteger(prefs::kCardHue) >= 0;
  }));
  const int hue = g_browser_process->local_state()->GetInteger(prefs::kCardHue);
  EXPECT_LE(hue, prefs::kMaxCardHue);
  EXPECT_FALSE(
      g_browser_process->local_state()->GetTime(prefs::kCardHueTime).is_null());
  EXPECT_EQ(content::EvalJs(page,
                            "document.querySelector('.you-card')"
                            ".style.getPropertyValue('--you-seed')"),
            base::NumberToString(hue));
  ASSERT_TRUE(
      content::ExecJs(page, "document.querySelector('.you-arc').click()"));
  ASSERT_TRUE(base::test::RunUntil([hue] {
    return g_browser_process->local_state()->GetInteger(prefs::kCardHue) != hue;
  }));
  // One from sync shows.
  g_browser_process->local_state()->SetInteger(prefs::kCardHue, 42);
  EXPECT_EQ(WaitFor("document.querySelector('.you-card').style"
                    ".getPropertyValue('--you-seed') === '42'"),
            true);
  // Share: a picture of the card, as large as it shows at the window's
  // scale, its corners cut out.
  base::test::TestFuture<const SkBitmap&> picture;
  SettingsWindowHandler::SetCardPictureCallbackForTesting(
      picture.GetRepeatingCallback());
  const int card_width =
      content::EvalJs(page,
                      "Math.ceil(document.querySelector('.you-card')"
                      ".getBoundingClientRect().width)")
          .ExtractInt();
  ASSERT_TRUE(
      content::ExecJs(page, "document.querySelector('#youShare').click()"));
  const SkBitmap& card = picture.Get();
  SettingsWindowHandler::SetCardPictureCallbackForTesting({});
  const float scale = window()
                          ->web_contents()
                          ->GetRenderWidgetHostView()
                          ->GetDeviceScaleFactor();
  EXPECT_NEAR(card.width(), card_width * scale, 2 * scale);
  EXPECT_EQ(SkColorGetA(card.getColor(0, 0)), 0u);
  EXPECT_EQ(SkColorGetA(card.getColor(card.width() / 2, card.height() / 2)),
            255u);
  // The pages' elements are there, hidden, to tell their status: Sync's
  // and Import's.
  EXPECT_EQ(WaitFor("document.querySelector('compass-sync-page').hidden && "
                    "document.querySelector('compass-arc-import-page')"
                    ".hidden && document.querySelector('[data-row=\"youSync\"]"
                    " .row-value').textContent.trim().length > 0 && "
                    "document.querySelector('[data-row=\"youImport\"] "
                    ".row-detail').textContent.trim().length > 0"),
            true);
  // With sync off, "I have another device" is offered.
  EXPECT_EQ(WaitFor("!!document.querySelector('[data-row=\"youJoin\"]')"),
            true);
  // A section of one listed page has no list.
  EXPECT_EQ(content::EvalJs(page, "!!document.querySelector('#pageList')"),
            false);

  ASSERT_TRUE(content::ExecJs(page,
                              "document.querySelector('[data-row=\"youImport\"]"
                              " button').click();"));
  EXPECT_EQ(WaitFor("location.pathname === '/you/import' && "
                    "!document.querySelector('compass-arc-import-page')"
                    ".hidden && !document.querySelector("
                    "'compass-settings-you-rows:not([hidden])') && "
                    "document.querySelector('.page-title').textContent"),
            "Import from another browser");

  ASSERT_TRUE(content::ExecJs(page,
                              "document.querySelector('#pageBack').click();"));
  EXPECT_EQ(WaitFor("location.pathname === '/you' && "
                    "document.querySelector('compass-arc-import-page').hidden"),
            true);

  // Join… opens Sync at its code.
  ASSERT_TRUE(content::ExecJs(page,
                              "document.querySelector('[data-row=\"youJoin\"]"
                              " button').click();"));
  EXPECT_EQ(WaitFor("location.pathname === '/you/sync' && "
                    "!document.querySelector('#joinPanel').hidden"),
            true);

  // Copy Link copies the website.
  ASSERT_TRUE(content::ExecJs(page,
                              "document.querySelector('#pageBack').click();"));
  ASSERT_TRUE(WaitFor("location.pathname === '/you' && "
                      "document.querySelector('#copyLink')")
                  .is_ok());
  ASSERT_TRUE(content::ExecJs(page,
                              "document.querySelector('#copyLink').click();"));
  EXPECT_EQ(WaitFor("document.querySelector('#copyLink').textContent.trim() "
                    "=== 'Copied'"),
            true);

  // An old path names the page: Development mode is System › Developers,
  // in the section's list.
  chrome::ShowSettingsSubPage(browser(), "devMode");
  EXPECT_EQ(WaitFor("location.pathname === '/system/developers' && "
                    "!document.querySelector('compass-dev-mode-page').hidden "
                    "&& document.querySelector('.page-item[aria-current="
                    "\"page\"]')?.dataset.path"),
            "system/developers");
}

// The main buttons are in the space's color, and their text is black or
// white, whichever reads better on it: at least 4.5:1 (WCAG AA) on them all.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, MainButtonsAreReadable) {
  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  space.SetColor(SpaceColor::kGrey);
  chrome::ShowSettings(browser());
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  ASSERT_EQ(true, WaitFor("!!document.querySelector('#tabs .tab')"));
  // A button of the page's own kind, without the transitions that would give
  // a color halfway.
  ASSERT_TRUE(content::ExecJs(window()->web_contents(), R"(
    const button = document.createElement('button');
    button.id = 'contrast-test';
    button.className = 'pill accent';
    button.style.transition = 'none';
    document.body.append(button);
    window.contrastOfTestButton = () => {
      const luminance = color => {
        const context = new OffscreenCanvas(1, 1).getContext('2d');
        context.fillStyle = color;
        context.fillRect(0, 0, 1, 1);
        const [r, g, b] = [...context.getImageData(0, 0, 1, 1).data]
            .map(c => c / 255)
            .map(c => c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4);
        return 0.2126 * r + 0.7152 * g + 0.0722 * b;
      };
      const style = getComputedStyle(button);
      const [low, high] = [style.color, style.backgroundColor]
          .map(luminance).sort((a, b) => a - b);
      return (high + 0.05) / (low + 0.05);
    };)"));
  for (const NamedSpaceColor& named : kSpaceColorPalette) {
    SCOPED_TRACE(named.name);
    space.SetColor(named.color);
    // A grey space's accent is the window's blue.
    const SkColor accent =
        named.color.tint().value_or(SkColorSetRGB(0x0a, 0x6c, 0xdf));
    const std::string expected = base::StringPrintf(
        "rgb(%d, %d, %d)", SkColorGetR(accent), SkColorGetG(accent),
        SkColorGetB(accent));
    ASSERT_EQ(expected,
              WaitFor("(color => color === '" + expected +
                      "' && color)(getComputedStyle(document.querySelector("
                      "'#contrast-test')).backgroundColor)"));
    EXPECT_GE(content::EvalJs(window()->web_contents(),
                              "window.contrastOfTestButton()")
                  .ExtractDouble(),
              4.5);
  }
}

#if BUILDFLAG(IS_MAC)
// A translucent active space makes the window translucent, as the browser
// window: the backdrop goes under the page, which paints its tint at
// 1 - translucency; an opaque space paints it opaque again.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest,
                       FollowsTheSpacesTranslucency) {
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& space = features->space_model();
  space.SetColor(SpaceColor::kBlue);
  chrome::ShowSettings(browser());
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  const std::string translucency =
      "getComputedStyle(document.documentElement)"
      ".getPropertyValue('--translucency').trim()";
  EXPECT_EQ(WaitFor("!!document.querySelector('#tabs .tab') && " +
                    translucency),
            "0");
  EXPECT_FALSE(window()->has_backdrop_for_testing());

  space.SetTranslucency(0.6);
  EXPECT_EQ(WaitFor(translucency + " === '0.6' && " + translucency), "0.6");
  EXPECT_TRUE(window()->has_backdrop_for_testing());

  // Opaque again: the page covers the backdrop, which stays.
  space.SetTranslucency(0);
  EXPECT_EQ(WaitFor(translucency + " === '0' && " + translucency), "0");
}
#endif

// Sync's switches are the device's, not a profile's (docs/design/sync.md,
// "Per profile or device-wide"): one turned off from a profile's page is off
// in every profile, and kept in Local State.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, SyncSwitchesAreTheDevices) {
  ProfileManager *profile_manager = g_browser_process->profile_manager();
  Profile &other = profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
  sync::CompassSyncService *here =
      sync::CompassSyncServiceFactory::GetForProfile(profile());
  sync::CompassSyncService *there =
      sync::CompassSyncServiceFactory::GetForProfile(&other);
  ASSERT_TRUE(here);
  ASSERT_TRUE(there);
  const auto history_on = [](sync::CompassSyncService *service) {
    for (const sync::SyncDataTypeState &type : service->GetDataTypes()) {
      if (type.type == sync::SyncDataType::kHistory) {
        return type.enabled;
      }
    }
    return false;
  };
  ASSERT_TRUE(history_on(here));
  ASSERT_TRUE(history_on(there));

  here->SetDataTypeEnabled(sync::SyncDataType::kHistory, false);
  EXPECT_FALSE(history_on(here));
  EXPECT_FALSE(history_on(there));
  EXPECT_TRUE(sync::GetDisabledSyncDataTypes(g_browser_process->local_state())
                  .contains(sync::SyncDataType::kHistory));

  there->SetDataTypeEnabled(sync::SyncDataType::kHistory, true);
  EXPECT_TRUE(history_on(here));
}

// Profiles (docs/design/settings-window.md, "Profiles"): one list of the
// profiles, then each profile's spaces under "Spaces in <profile>"; a
// profile's page names it and opens its data, a space's page edits and
// exports it, and New space adds one that joins the list.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, ProfilesAndSpacesList) {
  SpaceService* service = SpaceService::Get(browser()->GetProfile());
  {
    base::RunLoop loaded;
    service->RunWhenLoaded(loaded.QuitClosure());
    loaded.Run();
  }
  SpaceModel& space = service->space_list().active_space();
  space.SetName(u"Errands");
  const std::string space_page = "profiles/s-" + space.id().AsLowercaseString();
  const std::string profile_page =
      "profiles/p-" + profile()->GetBaseName().AsUTF8Unsafe();

  // The section (its tab, upstream's "people") opens at its first page,
  // the window's own profile here, selected in the list, without a way
  // back.
  chrome::ShowSettingsSubPage(browser(), "profiles");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  content::WebContents* page = window()->web_contents();
  ASSERT_EQ(WaitFor("location.pathname === '/profiles' && "
                    "document.querySelector('[data-row=\"profileName\"] "
                    "input')?.value.length > 0"),
            true);
  EXPECT_EQ(content::EvalJs(page,
                            "document.querySelector('#pageList "
                            "[aria-current=\"page\"]')?.dataset.path"),
            "profiles");
  EXPECT_FALSE(
      content::EvalJs(page, "!!document.querySelector('#pageBack')")
          .ExtractBool());
  // Its own path opens it too.
  chrome::ShowSettingsSubPage(browser(), profile_page);
  ASSERT_EQ(WaitFor("location.pathname === '/profiles'"), true);
  // The old Spaces pane is the window's profile's first space.
  chrome::ShowSettingsSubPage(browser(), "spaces");
  EXPECT_EQ(WaitFor("location.pathname === '/" + space_page + "' && "
                    "!document.querySelector('#pageBack')"),
            true);
  chrome::ShowSettingsSubPage(browser(), profile_page);
  ASSERT_EQ(WaitFor("location.pathname === '/profiles' && "
                    "document.querySelector('[data-row=\"profileName\"] "
                    "input')?.value.length > 0"),
            true);
  EXPECT_EQ(WaitFor("[...document.querySelectorAll('#pageList .page-group')]"
                    ".map(g => g.textContent.trim()).join('|')"),
            "Profiles|Spaces in " +
                content::EvalJs(page,
                                "document.querySelector('[data-row="
                                "\"profileName\"] input').value")
                    .ExtractString());
  EXPECT_EQ(content::EvalJs(page, "document.querySelector('.page-item[data-"
                                  "path=\"" +
                                      space_page + "\"]').textContent.trim()"),
            "Errands");
  // Its data rows open their sections.
  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelector('[data-row=\"profilePasswords\"]').click()"));
  EXPECT_EQ(WaitFor("location.pathname.startsWith('/passwords')"), true);

  // A space's page: its name, and Export.
  chrome::ShowSettingsSubPage(browser(), space_page);
  const std::string name =
      "document.querySelector('compass-settings-space-page "
      "[data-row=\"spaceName\"] input')";
  EXPECT_EQ(WaitFor(name + "?.value"), "Errands");
  EXPECT_EQ(WaitFor("document.querySelector('.page-title').textContent"),
            "Errands");
  ASSERT_TRUE(content::ExecJs(page, name + ".value = 'Chores';" + name +
                                        ".dispatchEvent(new Event('change'));"));
  ASSERT_TRUE(base::test::RunUntil([&] { return space.name() == u"Chores"; }));
  // The list and the title follow the new name.
  EXPECT_EQ(WaitFor("document.querySelector('.page-title').textContent === "
                    "'Chores' && document.querySelector('.page-item[data-path=\"" +
                    space_page + "\"]').textContent.trim()"),
            "Chores");

  ui::FakeSelectFileDialog::Factory* factory =
      ui::FakeSelectFileDialog::RegisterFactory();
  base::RunLoop opened;
  factory->SetOpenCallback(opened.QuitClosure());
  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelector('[data-row=\"exportSpace\"] button')"
            ".click()"));
  opened.Run();
  factory->GetLastDialog()->CallFileSelectionCanceled();

  // New space joins the list.
  const size_t before = service->space_list().spaces().size();
  ASSERT_TRUE(
      content::ExecJs(page, "document.querySelector('#newSpace').click()"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return service->space_list().spaces().size() == before + 1; }));
  EXPECT_EQ(WaitFor("document.querySelectorAll('#pageList .page-item[data-"
                    "path^=\"profiles/s-\"]').length === " +
                    base::NumberToString(before + 1)),
            true);
}

// Shortcuts (docs/design/shortcuts.md): a page a group; Tabs has the tab
// shortcuts and none of Pages'.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, ShortcutsPages) {
  chrome::ShowSettingsSubPage(browser(), "shortcuts/tabs");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  EXPECT_EQ(WaitFor("document.querySelectorAll('#pageList .page-item')"
                    ".length"),
            7);
  EXPECT_EQ(WaitFor("!!document.querySelector('compass-shortcuts-page "
                    "li[data-id]') && !document.querySelector("
                    "'compass-shortcuts-page li[data-id=\"reload\"]') && "
                    "!document.querySelector('compass-shortcuts-page h3')"),
            true);
  chrome::ShowSettingsSubPage(browser(), "shortcuts/pages");
  EXPECT_EQ(WaitFor("!!document.querySelector('compass-shortcuts-page "
                    "li[data-id=\"reload\"]')"),
            true);
}

// Tabs & Links › Tabs: Ctrl+Tab's order and hover previews are switches of
// their prefs, with the design's pictures.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, TabsPageSwitches) {
  chrome::ShowSettingsSubPage(browser(), "tabs/tabs");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  for (const char* row :
       {"ctrlTabRecent", "tabPreviews", "pinnedLinks", "peekRememberBounds"}) {
    const std::string selector =
        base::StringPrintf("[data-row=\"%s\"][data-pic]", row);
    EXPECT_EQ(WaitFor("!!document.querySelector('" + selector + " input')"),
              true)
        << row;
  }
  const bool previews =
      profile()->GetPrefs()->GetBoolean("compass.tab_previews.enabled");
  // Once the switch shows the pref.
  EXPECT_EQ(WaitFor(std::string("document.querySelector('[data-row="
                                "\"tabPreviews\"] input').checked === ") +
                    (previews ? "true" : "false")),
            true);
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              "document.querySelector('[data-row="
                              "\"tabPreviews\"] input').click()"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return profile()->GetPrefs()->GetBoolean("compass.tab_previews.enabled") ==
           !previews;
  })) << content::EvalJs(window()->web_contents(),
                         "document.querySelector('[data-row=\"tabPreviews\"]')"
                         ".outerHTML")
             .ExtractString();

  // Links has the design's banner, art only, with its own title below.
  chrome::ShowSettingsSubPage(browser(), "tabs/links");
  EXPECT_EQ(WaitFor("location.pathname === '/tabs/links' && "
                    "document.querySelector('.page-banner.art + "
                    ".page-title')?.textContent"),
            "Links");
}

// Design › Sidebar: "Separate favorites for each space" is a switch of its
// pref, off at first.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, FavoritesPerSpaceSwitch) {
  chrome::ShowSettingsSubPage(browser(), "design/sidebar");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  EXPECT_EQ(WaitFor("document.querySelector('[data-row=\"favoritesPerSpace\"]"
                    "[data-pic] input')?.checked === false"),
            true);
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              "document.querySelector('[data-row="
                              "\"favoritesPerSpace\"] input').click()"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return profile()->GetPrefs()->GetBoolean(
        "compass.sidebar.favorites_per_space");
  }));
}

// Privacy › Overview: "At a glance" rows say what's set and open its page.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, PrivacyAtAGlance) {
  chrome::ShowSettingsSubPage(browser(), "privacy/overview");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  for (const char* row : {"glanceBrowsingData", "glanceTracking",
                          "glanceAdBlocker", "glanceSecurity"}) {
    EXPECT_EQ(WaitFor(base::StringPrintf(
                  "document.querySelector('[data-row=\"%s\"] .row-detail')"
                  "?.textContent.trim().length > 0",
                  row)),
              true)
        << row;
  }
  ASSERT_TRUE(content::ExecJs(window()->web_contents(),
                              "document.querySelector('[data-row="
                              "\"glanceTracking\"]').click()"));
  EXPECT_EQ(WaitFor("location.pathname === '/privacy/tracking'"), true);
}

// AI in each space (docs/design/claude.md, "Per space"): a space's menu, and
// its switches once it has its own settings.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, AiSpacesPage) {
  chrome::ShowSettingsSubPage(browser(), "ai/aiSpaces");
  ASSERT_TRUE(window());
  content::WebContents* page = window()->web_contents();
  ASSERT_TRUE(content::WaitForLoadStop(page));
  EXPECT_EQ(WaitFor("document.querySelectorAll('#spacesList select')"
                    ".length === 1 && document.querySelectorAll("
                    "'#spacesList .switch').length === 0"),
            true);
  auto pick = [&](int mode) {
    return content::ExecJs(
        page, content::JsReplace("(() => { const select = document"
                                 ".querySelector('#spacesList select');"
                                 "select.value = $1; select.dispatchEvent("
                                 "new Event('change')); })()",
                                 mode));
  };
  // Its own settings.
  ASSERT_TRUE(pick(1));
  EXPECT_EQ(WaitFor("document.querySelectorAll('#spacesList .switch')"
                    ".length === 7"),
            true);
  // God mode turns the four under it on.
  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelector('#spacesList .switch').click()"));
  EXPECT_EQ(WaitFor("document.querySelectorAll('#spacesList "
                    ".switch:disabled:checked').length === 4"),
            true);
  // AI off.
  ASSERT_TRUE(pick(2));
  EXPECT_EQ(WaitFor("document.querySelectorAll('#spacesList .switch')"
                    ".length === 0 && document.querySelector("
                    "'#spacesList select').value === '2'"),
            true);
}

// AI: Chat and Agents have the design's banner; Agents has the MCP switch,
// the apps to connect and the configuration for another app, and Files and
// memory are one page.
IN_PROC_BROWSER_TEST_F(SettingsWindowBrowserTest, AiAgentsPage) {
  chrome::ShowSettingsSubPage(browser(), "ai/chat");
  ASSERT_TRUE(window());
  ASSERT_TRUE(content::WaitForLoadStop(window()->web_contents()));
  content::WebContents* page = window()->web_contents();
  EXPECT_EQ(WaitFor("document.querySelector('.page-banner .page-title')"
                    "?.textContent"),
            "Chat");
  EXPECT_EQ(WaitFor("!document.querySelector('[data-row=\"agentsRow\"]')"
                    ".hidden"),
            true);

  chrome::ShowSettingsSubPage(browser(), "ai/agents");
  EXPECT_EQ(WaitFor("location.pathname === '/ai/agents' && "
                    "document.querySelector('.page-banner .page-title')"
                    "?.textContent"),
            "Agents");
  EXPECT_EQ(WaitFor("!!document.querySelector('#mcp[data-pic=\"agents\"]') "
                    "&& !!document.querySelector('[data-row=\"addClaudeCode\"]')"
                    " && !!document.querySelector('[data-row="
                    "\"addClaudeDesktop\"]')"),
            true);
  // The configuration names Compass's server.
  // (Once the apps are read: the configuration comes with them.)
  ASSERT_TRUE(content::ExecJs(page,
                              "window.copied = '';"
                              "navigator.clipboard.writeText = async t => {"
                              "  window.copied = t; };"));
  EXPECT_EQ(WaitFor("(document.querySelector('#copyMcpConfig').click(), "
                    "window.copied) && "
                    "!!JSON.parse(window.copied).mcpServers.compass.command"),
            true);
  // The switch is MCP's pref.
  ASSERT_TRUE(content::ExecJs(page, "document.querySelector('#mcpEnabled')"
                                    ".click()"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return profile()->GetPrefs()->GetBoolean("compass.claude.mcp_enabled");
  }));

  // The old memory view is Files and memory.
  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelector('#sections').dispatchEvent(new "
            "CustomEvent('settings-navigate', {bubbles: true, detail: "
            "'ai?view=memory'}));"));
  EXPECT_EQ(WaitFor("location.pathname === '/ai/files' && "
                    "document.querySelector('.page-title').textContent"),
            "Files and memory");
}

}  // namespace compass
