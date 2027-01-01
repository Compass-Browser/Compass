// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <string>

#include "base/memory/raw_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/run_until.h"
#include "base/uuid.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/boosts/boost_store.h"
#include "compass/browser/dev_mode/dev_mode.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/shortcuts/shortcut_settings.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/settings_window/settings_window.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/events/keycodes/dom/dom_code.h"
#include "ui/events/keycodes/dom/dom_key.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "url/gurl.h"

namespace compass {
namespace {

// Finds |selector| anywhere in the page, through every shadow root.
constexpr char kDeepQuery[] = R"(
  function deepQuery(selector, root = document) {
    const found = root.querySelector(selector);
    if (found) {
      return found;
    }
    for (const element of root.querySelectorAll('*')) {
      if (element.shadowRoot) {
        const inside = deepQuery(selector, element.shadowRoot);
        if (inside) {
          return inside;
        }
      }
    }
    return null;
  }
)";

class SettingsSectionsBrowserTest : public InProcessBrowserTest {
 protected:
  content::WebContents* contents() { return contents_; }

  // Opens settings at |sub_page| as the browser does
  // (chrome::ShowSettingsSubPage()): Compass's sections are in the settings
  // window (docs/design/settings-window.md).
  void OpenSection(const std::string& sub_page) {
    chrome::ShowSettingsSubPage(browser(), sub_page);
    SettingsWindow* window =
        SettingsWindow::FromProfile(browser()->GetProfile());
    ASSERT_TRUE(window);
    contents_ = window->web_contents();
    ASSERT_TRUE(content::WaitForLoadStop(contents_));
  }

  // Resolves with what |expression| (using deepQuery()) gives once it's
  // truthy.
  content::EvalJsResult WaitFor(const std::string& expression) {
    return content::EvalJs(contents(), std::string(kDeepQuery) + R"(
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

 private:
  raw_ptr<content::WebContents, DanglingUntriaged> contents_ = nullptr;
};

// compass://settings/shortcuts lists the shortcuts, a page a group, and
// records keys as the standalone page does.
IN_PROC_BROWSER_TEST_F(SettingsSectionsBrowserTest, ShortcutsSection) {
  // The section opens at Compass's own, without the spaces'.
  OpenSection("shortcuts");
  EXPECT_EQ(WaitFor("location.pathname === '/shortcuts' && "
                    "deepQuery('compass-shortcuts-page li[data-id]') && "
                    "!deepQuery('compass-shortcuts-page "
                    "li[data-id=\"space-1\"]')"),
            true)
      << content::EvalJs(contents(),
                         std::string(kDeepQuery) +
                             "location.pathname + ' ' + "
                             "deepQuery('compass-shortcuts-page')?.outerHTML"
                             ".slice(0, 3000)")
             .ExtractString();
  // The space shortcuts are listed on every platform, on their page.
  ASSERT_TRUE(content::ExecJs(contents(),
                              std::string(kDeepQuery) +
                                  "deepQuery('.page-item[data-path="
                                  "\"shortcuts/spaces\"]').click();"));
  EXPECT_EQ(WaitFor("deepQuery('compass-shortcuts-page li[data-id=\"space-1\"]"
                    " .label')?.textContent"),
            "Switch to space 1");

  // Clicking the keys records; Esc stops.
  ASSERT_TRUE(content::ExecJs(contents(),
                              std::string(kDeepQuery) +
                                  "deepQuery('compass-shortcuts-page "
                                  "li[data-id=\"space-1\"] .keys').click();"));
  ASSERT_TRUE(
      base::test::RunUntil([] { return ShortcutSettings::Get().recording(); }));
  content::SimulateKeyPress(contents(), ui::DomKey::ESCAPE, ui::DomCode::ESCAPE,
                            ui::VKEY_ESCAPE,
                            /*control=*/false, /*shift=*/false,
                            /*alt=*/false, /*command=*/false);
  ASSERT_TRUE(base::test::RunUntil(
      [] { return !ShortcutSettings::Get().recording(); }));
}

// compass://settings/links (docs/design/link-routing.md): "?add=" opens the
// form for a domain, saving makes the rule, a rule whose space is gone is
// listed as broken, and Delete removes one.
IN_PROC_BROWSER_TEST_F(SettingsSectionsBrowserTest, LinksSection) {
  SpaceList& spaces = SpaceService::Get(browser()->GetProfile())->space_list();
  SpaceModel* work = spaces.AddSpace(spaces.spaces().size(), u"Work");
  ASSERT_TRUE(spaces.SetLinkRule("gitlab.com", base::Uuid::GenerateRandomV4()));

  OpenSection("links?add=www.GitHub.com");
  EXPECT_EQ(WaitFor("deepQuery('compass-links-page .compass-title')"
                    "?.textContent"),
            "Links from Other Apps");
  EXPECT_EQ(WaitFor("deepQuery('compass-links-page li[data-domain="
                    "\"gitlab.com\"] .links-broken')?.textContent"),
            "Space deleted: opens in a little window");
  EXPECT_EQ(WaitFor("deepQuery('compass-links-page #linkRuleForm')?.hidden === "
                    "false && "
                    "deepQuery('compass-links-page #linkDomain')?.value"),
            "www.GitHub.com");

  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) +
                      "deepQuery('compass-links-page #linkSpace').value = '" +
                      work->id().AsLowercaseString() +
                      "'; deepQuery('compass-links-page #saveLinkRule')"
                      ".click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return spaces.link_rules().Find("github.com"); }));
  EXPECT_EQ(*spaces.link_rules().Find("github.com"), work->id());
  EXPECT_EQ(WaitFor("deepQuery('compass-links-page li[data-domain="
                    "\"github.com\"]')?.textContent.includes('Work')"),
            true);

  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) +
                      "deepQuery('compass-links-page li[data-domain="
                      "\"gitlab.com\"] button:last-child').click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !spaces.link_rules().Find("gitlab.com"); }));
}

// With another profile in the switcher (docs/design/link-routing.md, "Several
// profiles"): its rules are listed too, the picker groups the spaces by
// profile, and a rule moves to the profile of the space picked for it.
IN_PROC_BROWSER_TEST_F(SettingsSectionsBrowserTest, LinksOfEveryProfile) {
  Profile* profile = browser()->GetProfile();
  SpaceList& spaces = SpaceService::Get(profile)->space_list();
  SpaceModel& home = spaces.active_space();
  home.SetName(u"Home");
  ProfileManager* manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      manager, manager->GenerateNextProfileDirectoryPath());
  SpaceDirectory::Get()->List(&other);
  ASSERT_TRUE(
      base::test::RunUntil([] { return SpaceDirectory::Get()->IsLoaded(); }));
  SpaceList& other_spaces = SpaceService::Get(&other)->space_list();
  SpaceModel& work = other_spaces.active_space();
  work.SetName(u"Work");
  ASSERT_TRUE(other_spaces.SetLinkRule("github.com", work.id()));
  ASSERT_TRUE(spaces.SetLinkRule("gitlab.com", home.id()));
  const std::string other_name =
      base::UTF16ToUTF8(SpaceDirectory::GetProfileName(&other));

  OpenSection("links");
  EXPECT_EQ(WaitFor("deepQuery('compass-links-page li[data-domain="
                    "\"github.com\"] .links-space span:nth-of-type(2)')"
                    "?.textContent"),
            "Work");
  EXPECT_EQ(WaitFor("deepQuery('compass-links-page li[data-domain="
                    "\"github.com\"] .links-profile')?.textContent"),
            other_name);

  // Edit gitlab.com's: the picker has a group per profile.
  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) +
                      "deepQuery('compass-links-page li[data-domain="
                      "\"gitlab.com\"] button').click();"));
  EXPECT_EQ(WaitFor("deepQuery('compass-links-page #linkSpace')"
                    "?.querySelectorAll('optgroup').length"),
            2);
  EXPECT_EQ(WaitFor("deepQuery('compass-links-page #linkSpace "
                    "optgroup:last-of-type')?.label"),
            other_name);
  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) +
                      "deepQuery('compass-links-page #linkSpace').value = '" +
                      work.id().AsLowercaseString() +
                      "'; deepQuery('compass-links-page #saveLinkRule')"
                      ".click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return other_spaces.link_rules().Find("gitlab.com"); }));
  EXPECT_FALSE(spaces.link_rules().Find("gitlab.com"));

  // Delete reaches the other profile's rule.
  EXPECT_EQ(WaitFor("deepQuery('compass-links-page li[data-domain="
                    "\"gitlab.com\"] .links-profile')?.textContent"),
            other_name);
  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) +
                      "deepQuery('compass-links-page li[data-domain="
                      "\"github.com\"] button:last-child').click();"));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !other_spaces.link_rules().Find("github.com"); }));
}

// compass://settings/devMode (docs/design/dev-mode.md): adding a site keeps
// its host (no port), one that isn't a site says so, and Remove removes one.
IN_PROC_BROWSER_TEST_F(SettingsSectionsBrowserTest, DevModeSection) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_TRUE(dev_mode::AddHost(prefs, "example.com"));

  OpenSection("devMode");
  EXPECT_EQ(WaitFor("deepQuery('compass-dev-mode-page .compass-title')"
                    "?.textContent"),
            "Development Mode");
  EXPECT_EQ(WaitFor("!!deepQuery('compass-dev-mode-page li[data-host="
                    "\"example.com\"]')"),
            true);

  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) +
                      "deepQuery('compass-dev-mode-page #devModeHost').value ="
                      " 'http://localhost:3000/app';"
                      "deepQuery('compass-dev-mode-page #addDevModeHost')"
                      ".click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return dev_mode::IsEnabledFor(prefs, GURL("http://localhost:5173/"));
  }));
  EXPECT_EQ(WaitFor("!!deepQuery('compass-dev-mode-page li[data-host="
                    "\"localhost\"]')"),
            true);

  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) +
                      "deepQuery('compass-dev-mode-page #devModeHost').value ="
                      " 'chrome://settings';"
                      "deepQuery('compass-dev-mode-page #addDevModeHost')"
                      ".click();"));
  EXPECT_EQ(WaitFor("deepQuery('compass-dev-mode-page #devModeNote')?.hidden "
                    "=== false"),
            true);

  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) +
                      "deepQuery('compass-dev-mode-page li[data-host="
                      "\"example.com\"] button').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !dev_mode::IsEnabledFor(prefs, GURL("https://example.com/"));
  }));
}

// compass://settings/boosts (docs/design/boosts.md): "?add=" opens the
// editor on a host, saving makes the Boost (the user's), a Boost Claude made
// has its badge, the switch turns one off, and Delete removes one.
IN_PROC_BROWSER_TEST_F(SettingsSectionsBrowserTest, BoostsSection) {
  boosts::BoostStore* store = boosts::BoostStore::Get(browser()->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return store->loaded(); }));
  boosts::Boost claudes;
  claudes.match = "gitlab.com";
  claudes.css = "a {}";
  claudes.author = boosts::kAuthorClaude;
  ASSERT_TRUE(store->Save(claudes).has_value());

  OpenSection("boosts?add=www.GitHub.com");
  EXPECT_EQ(WaitFor("deepQuery('compass-boosts-page .compass-title')"
                    "?.textContent"),
            "Boosts");
  EXPECT_EQ(WaitFor("deepQuery('compass-boosts-page .boosts-badge')"
                    "?.textContent"),
            "by AI");
  EXPECT_EQ(WaitFor("deepQuery('compass-boosts-page #boostForm')?.hidden === "
                    "false && "
                    "deepQuery('compass-boosts-page #boostMatch')?.value"),
            "www.GitHub.com");

  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) +
                      "deepQuery('compass-boosts-page #boostCss').value = "
                      "'header { display: none }';"
                      "deepQuery('compass-boosts-page #saveBoost').click();"));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return store->boosts().size() == 2u; }));
  const boosts::Boost& mine = store->boosts()[1];
  EXPECT_EQ(mine.match, "github.com");
  EXPECT_EQ(mine.author, boosts::kAuthorUser);
  EXPECT_TRUE(mine.enabled);
  const std::string id = mine.id;
  const std::string row =
      "deepQuery('compass-boosts-page li[data-id=\"" + id + "\"]";
  EXPECT_EQ(WaitFor(row + "')?.textContent.includes('CSS')"), true);

  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) + row + " input').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] { return !store->Find(id)->enabled; }));

  ASSERT_TRUE(content::ExecJs(contents(), std::string(kDeepQuery) + row +
                                              " button:last-child').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] { return !store->Find(id); }));

  // Run Boosts in Incognito: off until turned on.
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  EXPECT_FALSE(prefs->GetBoolean(prefs::kBoostsInIncognito));
  ASSERT_TRUE(content::ExecJs(
      contents(),
      std::string(kDeepQuery) +
          "const incognito = "
          "deepQuery('compass-boosts-page #boostsInIncognito');"
          "if (incognito.checked) throw new Error('on');"
          "incognito.click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return prefs->GetBoolean(prefs::kBoostsInIncognito); }));
}

// compass://settings/sync shows sync's status (off in a new profile).
IN_PROC_BROWSER_TEST_F(SettingsSectionsBrowserTest, SyncSection) {
  OpenSection("sync");
  EXPECT_EQ(WaitFor("deepQuery('compass-sync-page #status')"
                    "?.textContent.startsWith('Sync is off')"),
            true);
  EXPECT_EQ(WaitFor("!deepQuery('compass-sync-page #off')?.hidden"), true);
}

// compass://settings/importArc looks for other browsers and Arc, and says
// what it found.
IN_PROC_BROWSER_TEST_F(SettingsSectionsBrowserTest, ArcImportSection) {
  OpenSection("importArc");
  EXPECT_EQ(WaitFor("deepQuery('compass-arc-import-page #loading')?.hidden"),
            true);
  EXPECT_EQ(WaitFor("deepQuery('compass-arc-import-page #browsersLoading')"
                    "?.hidden"),
            true);
  // The list first.
  EXPECT_EQ(WaitFor("deepQuery('compass-arc-import-page #listView') && "
                    "!deepQuery('compass-arc-import-page #listView').hidden"),
            true);
}

// The pages have Compass UI's tokens (third_party/compass_ui), from
// /compass_tokens.css: the corner radii and the space colors.
IN_PROC_BROWSER_TEST_F(SettingsSectionsBrowserTest, PagesHaveTheTokens) {
  OpenSection("importArc");
  EXPECT_EQ(WaitFor("getComputedStyle(document.documentElement)"
                    ".getPropertyValue('--radius-md').trim()"),
            "12px");
  EXPECT_EQ(WaitFor("getComputedStyle(document.documentElement)"
                    ".getPropertyValue('--space-color-blue').trim()"),
            "rgb(59, 130, 246)");
}

// compass://settings/claude asks for a key in a new profile.
IN_PROC_BROWSER_TEST_F(SettingsSectionsBrowserTest, ClaudeSection) {
  OpenSection("claude");
  EXPECT_EQ(WaitFor("deepQuery('compass-claude-page .compass-title')"
                    "?.textContent"),
            "AI");
  EXPECT_EQ(WaitFor("deepQuery('compass-claude-page #keySaved')?.hidden"),
            true);
  EXPECT_EQ(WaitFor("deepQuery('compass-claude-page #model')?.value"),
            "claude-opus-5-5");
}

// compass://settings/plugins (docs/design/settings.md, "Plugins"): the
// built-ins with what they do, and a preview's switches write its settings.
IN_PROC_BROWSER_TEST_F(SettingsSectionsBrowserTest, PluginsSection) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  OpenSection("plugins");
  EXPECT_EQ(WaitFor("deepQuery('compass-plugins-page .compass-title')"
                    "?.textContent"),
            "Plugins");
  // GitHub fills live folders, previews tabs and counts on them; RSS only
  // fills folders.
  EXPECT_EQ(WaitFor("[...deepQuery('compass-plugins-page "
                    "li[data-id=\"compass.github\"]').querySelectorAll("
                    "'.plugin-chip')].map(c => c.textContent).join(',')"),
            "Live folder,Tab preview,Badge");
  EXPECT_EQ(WaitFor("[...deepQuery('compass-plugins-page "
                    "li[data-id=\"compass.rss\"]').querySelectorAll("
                    "'.plugin-chip')].map(c => c.textContent).join(',')"),
            "Live folder");
  // Gmail only previews tabs and counts on them.
  EXPECT_EQ(WaitFor("[...deepQuery('compass-plugins-page "
                    "li[data-id=\"compass.gmail\"]').querySelectorAll("
                    "'.plugin-chip')].map(c => c.textContent).join(',')"),
            "Tab preview,Badge");

  // Built-ins' previews are on; turning GitHub's off is kept.
  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) +
                      "deepQuery('compass-plugins-page "
                      "#plugin-toggle-preview-compass\\\\.github').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    const base::DictValue* github =
        prefs->GetDict(prefs::kTabPreviewPlugins).FindDict("compass.github");
    return github && github->FindBool("enabled") == false;
  }));

  // A built-in's session is on without asking; turning it off is kept, and
  // on again is granted for the hosts it lists.
  const std::string session_toggle =
      std::string(kDeepQuery) +
      "deepQuery('compass-plugins-page "
      "#plugin-toggle-session-compass\\\\.github')";
  EXPECT_EQ(true, content::EvalJs(contents(), session_toggle + ".checked"));
  ASSERT_TRUE(content::ExecJs(contents(), session_toggle + ".click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    const base::DictValue* github =
        prefs->GetDict(prefs::kTabPreviewPlugins).FindDict("compass.github");
    return github && github->FindBool("session_granted") == false;
  }));
  ASSERT_TRUE(content::ExecJs(contents(), session_toggle + ".click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    const base::DictValue* github =
        prefs->GetDict(prefs::kTabPreviewPlugins).FindDict("compass.github");
    const base::ListValue* hosts =
        github ? github->FindList("session_hosts") : nullptr;
    return github && github->FindBool("session_granted") == true && hosts &&
           hosts->size() == 1 &&
           (*hosts)[0] == base::Value("avatars.githubusercontent.com");
  }));

  // Hover cards' previews, all at once.
  ASSERT_TRUE(content::ExecJs(
      contents(), std::string(kDeepQuery) + "deepQuery('compass-plugins-page "
                                            "#tabPreviewsEnabled').click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !prefs->GetBoolean(prefs::kTabPreviewsEnabled); }));
}

}  // namespace
}  // namespace compass
