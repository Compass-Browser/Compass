// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_COMMAND_BAR_COMMAND_BAR_PAGE_HANDLER_H_
#define COMPASS_BROWSER_UI_WEBUI_COMMAND_BAR_COMMAND_BAR_PAGE_HANDLER_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "compass/browser/claude/claude_quick.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "ui/base/window_open_disposition.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/site_search/site_search_service.h"
#include "compass/browser/ui/webui/command_bar/command_bar.mojom.h"
#include "compass/browser/ui/webui/command_bar/other_device_tabs.h"

class BrowserWindowInterface;
class TopChromeWebUIController;

namespace compass {

class SidebarNode;
class SpaceModel;
class WindowFeatures;

// What a command result does. See docs/design/command-bar.md, "Results".
enum class CommandBarCommand {
  kNewSpace,
  // A space that stays on this device (docs/design/sync.md, "Spaces that
  // don't sync").
  kNewLocalSpace,
  // docs/design/spaces.md, "Blank windows".
  kNewBlankWindow,
  kPinEntry,
  kUnpinEntry,
  kAddFavorite,
  kRemoveFavorite,
  kCopyUrl,
  kReload,
  kHistory,
  kDownloads,
  kExtensions,
  kSettings,
  // Opens compass://settings/importArc, "Import from Another Browser"
  // (docs/design/browser-import.md, docs/design/arc-import.md).
  kImportFromArc,
  // Opens compass://settings/shortcuts (docs/design/shortcuts.md).
  kKeyboardShortcuts,
  // Opens compass://settings/links making a rule for the current tab's
  // domain (docs/design/link-routing.md): only for a page with a domain,
  // never off the record.
  kRouteSiteToSpace,
  // Opens compass://settings/boosts with the editor on the current tab's
  // host (docs/design/boosts.md): only for a web page, never off the record.
  kBoostSite,
  // Puts Zap's bar on the active tab's page (docs/design/boosts.md, "Zap"):
  // a web page, never off the record.
  kZapSite,
  // Asks Claude to group the window's Today into folders
  // (docs/design/ai-sidebar.md, "Tidy Today"): only while "Tidy Today" is on
  // and Today has 5 loose entries or more.
  kTidyToday,
  // Makes a board with its tab pinned in the space (docs/design/easels.md,
  // "In the sidebar"): never off the record.
  kNewEasel,
  // Puts Capture to Easel's overlay on the active tab's page
  // (docs/design/easels.md, "Captures"): a web page, never off the record.
  kCaptureToEasel,
  // Puts Capture Screenshot's overlay on the active tab's page
  // (docs/design/screenshots.md): a web page or file.
  kCaptureScreenshot,
  // Enters Reader in the active tab, an article, or leaves it
  // (docs/design/reader-mode.md).
  kReaderMode,
  kLeaveReaderMode,
  // Upstream's translate bubble, translating the page into the user's
  // language, and back (docs/design/translation.md, "What the user sees").
  kTranslatePage,
  kShowOriginal,
  // Turns development mode on for the active tab's site, or off
  // (docs/design/dev-mode.md): a web page.
  kDevMode,
  kLeaveDevMode,
  // Darkens the active tab's site, or stops (docs/design/dark-mode.md): a
  // web page.
  kDarkMode,
  kLeaveDarkMode,
  // Opens the chat with Claude, asking it the typed text if any
  // (docs/design/claude.md, "Chat panel"). Not in the commands' list: its
  // row comes last, for any text.
  kAskClaude,
};

// Serves the command bar page its results and acts on the chosen one. Merges
// omnibox suggestions with the profile's sidebar entries, its spaces and a
// list of commands. See docs/design/command-bar.md.
class CommandBarPageHandler : public command_bar::mojom::PageHandler,
                              public AutocompleteController::Observer {
 public:
  // |controller| is the page's, to show and close its bubble; null in tests.
  CommandBarPageHandler(
      mojo::PendingReceiver<command_bar::mojom::PageHandler> receiver,
      mojo::PendingRemote<command_bar::mojom::Page> page,
      BrowserWindowInterface* browser,
      TopChromeWebUIController* controller);
  CommandBarPageHandler(const CommandBarPageHandler&) = delete;
  CommandBarPageHandler& operator=(const CommandBarPageHandler&) = delete;
  ~CommandBarPageHandler() override;

  // Tells the page the bar is about to show, in |mode|, starting from |text|.
  void Open(command_bar::mojom::Mode mode,
            const std::u16string& text,
            bool compact = false,
            uint32_t width = 0);

  // command_bar::mojom::PageHandler:
  void ShowUI() override;
  void Query(const std::string& text,
             bool prevent_inline_autocomplete,
             const std::string& site_id) override;
  void Accept(uint32_t id, const std::string& text, bool new_entry) override;
  void Close() override;
  void Ask(const std::string& question, bool about_page) override;
  void ContinueInChat() override;

  // AutocompleteController::Observer:
  void OnResultChanged(AutocompleteController* controller,
                       bool default_match_changed) override;

  // Where "Tabs on other devices" come from; by default the profile's
  // SESSIONS type.
  using OtherDeviceTabsGetter =
      base::RepeatingCallback<std::vector<OtherDevice>()>;
  void SetOtherDeviceTabsGetterForTesting(OtherDeviceTabsGetter getter);

 private:
  // One row of the list, and what choosing it does.
  struct Item {
    Item();
    Item(Item&&);
    Item& operator=(Item&&);
    ~Item();

    uint32_t id = 0;
    command_bar::mojom::ResultKind kind;
    std::u16string title;
    std::u16string subtitle;
    std::string action;
    GURL icon_url;
    // Omnibox suggestions: the match and its line in the controller's result.
    std::optional<AutocompleteMatch> match;
    size_t match_line = 0;
    // Entries and spaces. A favorite has no space.
    base::Uuid node_id;
    base::Uuid space_id;
    // Spaces: the space's icon.
    SpaceIcon space_icon;
    bool favorite = false;
    CommandBarCommand command = CommandBarCommand::kNewSpace;
    // Commands and Claude's rows: their symbol (Result.command_symbol).
    std::string command_symbol;
    // Other devices' tabs and searches of a site (docs/design/command-bar.md,
    // "Searching a site"): the page to open.
    GURL url;
  };

  // Rebuilds the list from the controller's result and the local results
  // for |text_|, and sends it.
  void Rebuild();
  Item MatchItem(const AutocompleteMatch& match, size_t line);
  void AddEntryItems(std::vector<Item>& items);
  void AddRecentTodayItems(std::vector<Item>& items);
  void AddSpaceItems(std::vector<Item>& items);
  // Which matching commands AddCommandItems() adds: all of them, those the
  // query names (it's their name's first words, as "settings" or "new
  // space"), which lead the list, or the others.
  enum class CommandRows { kAll, kNamed, kOthers };
  void AddCommandItems(std::vector<Item>& items,
                       CommandRows rows = CommandRows::kAll);
  // "Tabs on other devices", grouped by device.
  void AddOtherDeviceTabItems(std::vector<Item>& items);
  Item EntryItem(const SidebarNode& node, const SpaceModel& space);
  // Searching |site_| for |text_|: the search, the site's search engine's
  // suggestions, and what was searched there before.
  void AddSiteItems(std::vector<Item>& items);
  Item SiteSearchItem(const std::u16string& query);
  // |site| for the page, with its color if known (else asks for it, and
  // sends the list again once it's there).
  command_bar::mojom::SitePtr SiteForPage(const site_search::Site& site);
  site_search::SiteSearchService* GetSiteSearch() const;
  // Gives |item| the ID it had earlier in this query, or a new one.
  void AssignId(Item& item, const std::string& key);

  // |line| is the match's line in the controller's result, for the omnibox
  // log; none for a match that isn't from it.
  void AcceptMatch(const AutocompleteMatch& match,
                   std::optional<size_t> line,
                   bool new_entry);
  // Reports the opening of |match| to the omnibox's listeners, as
  // OmniboxEditModel::OpenMatch() does.
  void LogMatch(const AutocompleteMatch& match,
                size_t line,
                WindowOpenDisposition disposition);
  // Opens |url| as the omnibox's suggestions open (AcceptMatch()), for a
  // search of a site.
  void AcceptSiteSearch(const GURL& url, bool new_entry);
  void AcceptEntry(const Item& item);
  void AcceptSpace(const base::Uuid& space_id);
  // Opens |url| as a new Today entry of the window's space.
  void AcceptOtherDeviceTab(const GURL& url);
  void RunCommand(CommandBarCommand command);
  bool IsCommandAvailable(CommandBarCommand command) const;

  // Ask in the command bar (docs/design/ai-sidebar.md): whether "Answer
  // Questions in the Command Bar" is on (and Claude set up); never in
  // incognito.
  bool IsAskAvailable() const;
  // The current tab's title and host for "About this page", if it shows a
  // web page.
  bool GetAboutPage(std::string* title, std::string* host) const;
  // Drops the answer on its way, if any.
  void CancelAnswer();
  void OnAnswerText(const std::string& text);
  void OnAnswerDone(base::expected<base::DictValue, claude::QuickError> result);

  // The window's features, or null for a window without them, or one that
  // swapped away to another profile's space (SwitchWindowToSpace()): that one
  // has no bridge and closes in a moment, but its page can still call in.
  WindowFeatures *GetFeatures() const;
  // The domain a link rule for the active tab would name
  // (NormalizeLinkRuleDomain()); nullopt for a page without one, and off the
  // record.
  std::optional<std::string> GetActiveRuleDomain() const;
  // The active tab's host for a Boost (an http or https page, not off the
  // record), or null.
  std::optional<std::string> GetActiveBoostHost() const;
  // The sidebar node of the window's active tab, or null.
  SidebarNode* GetActiveNode() const;
  // Whether |node| (or the split or folder holding it) is in Pinned.
  bool IsPinned(const SidebarNode& node) const;
  bool IsFavorite(const SidebarNode& node) const;

  const raw_ptr<BrowserWindowInterface> browser_;
  const raw_ptr<TopChromeWebUIController> controller_;
  mojo::Receiver<command_bar::mojom::PageHandler> receiver_;
  mojo::Remote<command_bar::mojom::Page> page_;
  std::unique_ptr<AutocompleteController> autocomplete_;
  OtherDeviceTabsGetter other_device_tabs_getter_;

  command_bar::mojom::Mode mode_ = command_bar::mojom::Mode::kNewEntry;
  std::u16string text_;
  // The site the field searches, if any; else the one Tab would search for
  // |text_|, if any.
  std::optional<site_search::Site> site_;
  std::optional<site_search::Site> offered_site_;
  // Whether the latest query followed a deletion.
  bool just_deleted_ = false;
  // When the user first changed the text since the bar opened, for the
  // omnibox log; null if they haven't.
  base::TimeTicks first_edit_time_;
  std::vector<Item> items_;
  // IDs given out in this query, by result.
  std::map<std::string, uint32_t> ids_;
  uint32_t next_id_ = 1;
  // Whether the latest list leads with the kAskClaude row.
  bool ask_row_ = false;
  // The question asked (Ask()), the page line sent with it, and the answer
  // so far; the ClaudeQuick request on its way, or 0.
  std::string asked_question_;
  std::string asked_page_line_;
  std::string answer_;
  int answer_request_ = 0;
  base::WeakPtrFactory<CommandBarPageHandler> weak_factory_{this};
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_WEBUI_COMMAND_BAR_COMMAND_BAR_PAGE_HANDLER_H_
