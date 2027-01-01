// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/command_bar/command_bar_page_handler.h"

#include <set>

#include <algorithm>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/autocomplete/autocomplete_classifier_factory.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_provider_client.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_scheme_classifier.h"
#include "chrome/browser/autocomplete/shortcuts_backend_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/predictors/autocomplete_action_predictor.h"
#include "chrome/browser/predictors/autocomplete_action_predictor_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sync/session_sync_service_factory.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/webui/top_chrome/top_chrome_web_ui_controller.h"
#include "compass/browser/claude/ai_provider.h"
#include "compass/browser/claude/claude_prefs.h"
#include "compass/browser/easels/easel_store.h"
#include "compass/browser/sidebar/link_rules.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/claude/today_tidier.h"
#include "compass/browser/ui/easels/easel_capture.h"
#include "compass/browser/ui/views/claude/claude_panel.h"
#include "compass/browser/dark_mode/dark_mode.h"
#include "compass/browser/ui/views/dark_mode/dark_mode_page_info.h"
#include "compass/browser/ui/views/dev_mode/dev_mode_controller.h"
#include "compass/browser/ui/views/reader/reader_mode.h"
#include "chrome/browser/translate/chrome_translate_client.h"
#include "components/translate/core/browser/translate_manager.h"
#include "compass/browser/ui/webui/settings/settings_sections.h"
#include "compass/browser/ui/zap/zap_session.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/common/compass_url.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/omnibox/browser/autocomplete_classifier.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_provider.h"
#include "components/omnibox/browser/autocomplete_result.h"
#include "components/omnibox/browser/omnibox_event_global_tracker.h"
#include "components/omnibox/browser/omnibox_log.h"
#include "components/omnibox/browser/omnibox_popup_selection.h"
#include "components/omnibox/browser/shortcuts_backend.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sync_sessions/session_sync_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"
#include "compass/browser/ui/reports/reports_service.h"
#include "compass/components/compass_reports/analytics_prefs.h"

namespace compass {

namespace {

using command_bar::mojom::Mode;
using command_bar::mojom::ResultKind;

// How many entries a query shows, and how many recent Today entries an empty
// query in new-entry mode shows.
constexpr size_t kMaxEntries = 5;
constexpr size_t kMaxRecentEntries = 8;
// How many tabs of other devices a query shows.
constexpr size_t kMaxOtherDeviceTabs = 6;

struct CommandInfo {
  CommandBarCommand command;
  // Its name's message ID.
  int name_id;
  // Its symbol in the page's command_icons.ts.
  const char* symbol;
};

constexpr CommandInfo kCommands[] = {
    {CommandBarCommand::kNewSpace, IDS_COMPASS_COMMAND_BAR_NEW_SPACE, "add"},
    {CommandBarCommand::kNewLocalSpace, IDS_COMPASS_COMMAND_BAR_NEW_LOCAL_SPACE,
     "cloud_off"},
    {CommandBarCommand::kNewBlankWindow, IDS_COMPASS_NEW_BLANK_WINDOW, "add"},
    {CommandBarCommand::kPinEntry, IDS_COMPASS_COMMAND_BAR_PIN_TAB, "keep"},
    {CommandBarCommand::kUnpinEntry, IDS_COMPASS_COMMAND_BAR_UNPIN_TAB,
     "keep_off"},
    {CommandBarCommand::kAddFavorite, IDS_COMPASS_COMMAND_BAR_ADD_FAVORITE,
     "star"},
    {CommandBarCommand::kRemoveFavorite,
     IDS_COMPASS_COMMAND_BAR_REMOVE_FAVORITE, "remove"},
    {CommandBarCommand::kRouteSiteToSpace, IDS_COMPASS_COMMAND_BAR_ROUTE_SITE,
     "alt_route"},
    {CommandBarCommand::kBoostSite, IDS_COMPASS_COMMAND_BAR_BOOST_SITE,
     "sparkle"},
    {CommandBarCommand::kZapSite, IDS_COMPASS_COMMAND_BAR_ZAP_SITE, "zap"},
    {CommandBarCommand::kCopyUrl, IDS_COMPASS_COMMAND_BAR_COPY_URL, "link"},
    {CommandBarCommand::kReload, IDS_COMPASS_COMMAND_BAR_RELOAD, "refresh"},
    {CommandBarCommand::kHistory, IDS_COMPASS_COMMAND_BAR_HISTORY, "history"},
    {CommandBarCommand::kDownloads, IDS_COMPASS_COMMAND_BAR_DOWNLOADS,
     "download"},
    {CommandBarCommand::kExtensions, IDS_COMPASS_COMMAND_BAR_EXTENSIONS,
     "extension"},
    {CommandBarCommand::kSettings, IDS_COMPASS_COMMAND_BAR_SETTINGS,
     "settings"},
    {CommandBarCommand::kImportFromArc, IDS_COMPASS_COMMAND_BAR_IMPORT,
     "import"},
    {CommandBarCommand::kKeyboardShortcuts,
     IDS_COMPASS_COMMAND_BAR_KEYBOARD_SHORTCUTS, "keyboard"},
    {CommandBarCommand::kTidyToday, IDS_COMPASS_COMMAND_BAR_TIDY_TODAY, "tidy"},
    {CommandBarCommand::kNewEasel, IDS_COMPASS_COMMAND_BAR_NEW_EASEL, "easel"},
    {CommandBarCommand::kCaptureToEasel,
     IDS_COMPASS_COMMAND_BAR_CAPTURE_TO_EASEL, "capture"},
    {CommandBarCommand::kCaptureScreenshot,
     IDS_COMPASS_COMMAND_BAR_CAPTURE_SCREENSHOT, "screenshot"},
    {CommandBarCommand::kReaderMode, IDS_COMPASS_COMMAND_BAR_READER_MODE,
     "reader"},
    {CommandBarCommand::kLeaveReaderMode,
     IDS_COMPASS_COMMAND_BAR_LEAVE_READER_MODE, "reader"},
    {CommandBarCommand::kTranslatePage, IDS_COMPASS_COMMAND_BAR_TRANSLATE_PAGE,
     "translate"},
    {CommandBarCommand::kShowOriginal, IDS_COMPASS_COMMAND_BAR_SHOW_ORIGINAL,
     "translate"},
    {CommandBarCommand::kDevMode, IDS_COMPASS_COMMAND_BAR_DEV_MODE, "code"},
    {CommandBarCommand::kLeaveDevMode, IDS_COMPASS_COMMAND_BAR_LEAVE_DEV_MODE,
     "code"},
    {CommandBarCommand::kDarkMode, IDS_COMPASS_COMMAND_BAR_DARK_MODE,
     "dark_mode"},
    {CommandBarCommand::kLeaveDarkMode,
     IDS_COMPASS_COMMAND_BAR_LEAVE_DARK_MODE, "dark_mode"},
};

// Claude's rows: the chat's, and Ask in the command bar's.
constexpr char kChatSymbol[] = "chat";
constexpr char kAskSymbol[] = "sparkle";

metrics::OmniboxEventProto::PageClassification GetPageClassification(
    Mode mode) {
  return mode == Mode::kNewEntry
             ? metrics::OmniboxEventProto::
                   INSTANT_NTP_WITH_OMNIBOX_AS_STARTING_FOCUS
             : metrics::OmniboxEventProto::OTHER;
}

// The query's words, lowercased.
std::vector<std::u16string> GetWords(const std::u16string& text) {
  return base::SplitString(base::i18n::ToLower(text), u" ",
                           base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
}

// Whether every one of |words| is in |haystack| (lowercased).
bool ContainsAll(const std::u16string& haystack,
                 const std::vector<std::u16string>& words) {
  return std::ranges::all_of(words, [&](const std::u16string& word) {
    return haystack.find(word) != std::u16string::npos;
  });
}

// Whether |words| are the first words of |name| (lowercased, without a
// trailing ellipsis), whole: "settings" and "new space" name commands, "set"
// and "re" don't.
bool NamesCommand(const std::u16string& name,
                  const std::vector<std::u16string>& words) {
  std::u16string_view trimmed(name);
  if (trimmed.ends_with(u"\u2026")) {
    trimmed.remove_suffix(1);
  }
  const std::vector<std::u16string> name_words =
      GetWords(std::u16string(trimmed));
  return !words.empty() && words.size() <= name_words.size() &&
         std::equal(words.begin(), words.end(), name_words.begin());
}

// Calls |visit| for each tab node under |node|, in tree order.
template <typename Visit>
void ForEachTab(const SidebarNode& node, Visit&& visit) {
  for (const auto& child : node.children()) {
    if (child->type() == SidebarNode::Type::kTab) {
      visit(*child);
    } else {
      ForEachTab(*child, visit);
    }
  }
}

std::u16string GetEntryTitle(const SidebarNode& node) {
  return node.display_title().empty()
             ? base::UTF8ToUTF16(ToCompassURL(node.url()).spec())
             : node.display_title();
}

}  // namespace

CommandBarPageHandler::Item::Item() = default;
CommandBarPageHandler::Item::Item(Item&&) = default;
CommandBarPageHandler::Item& CommandBarPageHandler::Item::operator=(Item&&) =
    default;
CommandBarPageHandler::Item::~Item() = default;

CommandBarPageHandler::CommandBarPageHandler(
    mojo::PendingReceiver<command_bar::mojom::PageHandler> receiver,
    mojo::PendingRemote<command_bar::mojom::Page> page,
    BrowserWindowInterface* browser,
    TopChromeWebUIController* controller)
    : browser_(browser),
      controller_(controller),
      receiver_(this, std::move(receiver)),
      page_(std::move(page)) {
  Profile* profile = browser_->GetProfile();
  autocomplete_ = std::make_unique<AutocompleteController>(
      std::make_unique<ChromeAutocompleteProviderClient>(profile),
      AutocompleteControllerConfig{
          // No bookmark suggestions: pinned tabs are the bookmarks.
          .provider_types =
              AutocompleteClassifier::DefaultOmniboxProviders() &
              ~static_cast<int>(AutocompleteProvider::Type::kBookmark)});
  autocomplete_->AddObserver(this);
  // Read at each query: the other devices' tabs change as they sync.
  other_device_tabs_getter_ = base::BindRepeating(
      [](Profile* profile) {
        sync_sessions::SessionSyncService* sessions =
            SessionSyncServiceFactory::GetForProfile(profile);
        // Null unless Open tabs syncs.
        return GetOtherDeviceTabs(sessions ? sessions->GetOpenTabsUIDelegate()
                                           : nullptr);
      },
      base::Unretained(profile));
}

void CommandBarPageHandler::SetOtherDeviceTabsGetterForTesting(
    OtherDeviceTabsGetter getter) {
  other_device_tabs_getter_ = std::move(getter);
}

CommandBarPageHandler::~CommandBarPageHandler() {
  CancelAnswer();
  autocomplete_->RemoveObserver(this);
}

void CommandBarPageHandler::Open(Mode mode,
                                 const std::u16string& text,
                                 bool compact,
                                 uint32_t width) {
  CancelAnswer();
  mode_ = mode;
  // The page queries |text| first; that isn't an edit.
  text_ = text;
  site_.reset();
  offered_site_.reset();
  ids_.clear();
  first_edit_time_ = base::TimeTicks();
  page_->Open(mode, base::UTF16ToUTF8(text), compact, width);
}

void CommandBarPageHandler::ShowUI() {
  if (controller_ && controller_->embedder()) {
    controller_->embedder()->ShowUI();
  }
}

void CommandBarPageHandler::Query(const std::string& text,
                                  bool prevent_inline_autocomplete,
                                  const std::string& site_id) {
  const std::u16string text16 = base::UTF8ToUTF16(text);
  std::optional<site_search::Site> site;
  if (site_search::SiteSearchService* sites = GetSiteSearch();
      sites && !site_id.empty()) {
    site = sites->GetSite(site_id);
  }
  const bool site_changed =
      (site ? site->id : std::string()) != (site_ ? site_->id : std::string());
  if (text16 != text_ || site_changed) {
    ids_.clear();
    if (first_edit_time_.is_null()) {
      first_edit_time_ = base::TimeTicks::Now();
    }
  }
  text_ = text16;
  site_ = std::move(site);
  offered_site_.reset();
  just_deleted_ = prevent_inline_autocomplete;

  // Searching a site: its search engine's suggestions, if one searches it.
  if (site_) {
    if (site_->keyword.empty() ||
        base::TrimWhitespace(text_, base::TRIM_ALL).empty()) {
      autocomplete_->Stop(AutocompleteStopReason::kClobbered);
      Rebuild();
      return;
    }
    const std::u16string keyword_text = site_->keyword + u" " + text_;
    AutocompleteInput input(
        keyword_text, keyword_text.size(), GetPageClassification(mode_),
        ChromeAutocompleteSchemeClassifier(browser_->GetProfile()));
    input.set_in_keyword_mode(true);
    input.set_prevent_inline_autocomplete(true);
    autocomplete_->Start(input);
    return;
  }

  if (base::TrimWhitespace(text_, base::TRIM_ALL).empty()) {
    autocomplete_->Stop(AutocompleteStopReason::kClobbered);
    Rebuild();
    return;
  }
  AutocompleteInput input(
      text_, text_.size(), GetPageClassification(mode_),
      ChromeAutocompleteSchemeClassifier(browser_->GetProfile()));
  if (mode_ == Mode::kCurrentEntry) {
    if (tabs::TabInterface* tab = browser_->GetActiveTabInterface()) {
      input.set_current_url(tab->GetContents()->GetLastCommittedURL());
    }
  }
  input.set_prevent_inline_autocomplete(prevent_inline_autocomplete);
  // Results come back through OnResultChanged(), the first pass at once.
  autocomplete_->Start(input);
}

void CommandBarPageHandler::Accept(uint32_t id,
                                   const std::string& text,
                                   bool new_entry) {
  auto it = std::ranges::find(items_, id, &Item::id);
  if (it == items_.end() && site_) {
    // The page is behind, or nothing's typed: search the site (its front
    // page for nothing).
    if (site_search::SiteSearchService* sites = GetSiteSearch()) {
      const GURL url = sites->GetSearchURL(
          *site_, base::TrimWhitespace(base::UTF8ToUTF16(text),
                                       base::TRIM_ALL));
      if (url.is_valid()) {
        AcceptSiteSearch(url, new_entry);
      }
    }
    Close();
    return;
  }
  if (it == items_.end()) {
    // The page is behind: act on the text as the omnibox would.
    const std::u16string text16 = base::UTF8ToUTF16(text);
    if (!base::TrimWhitespace(text16, base::TRIM_ALL).empty()) {
      AutocompleteMatch match;
      AutocompleteClassifierFactory::GetForProfile(browser_->GetProfile())
          ->Classify(text16, false, true, GetPageClassification(mode_), &match,
                     nullptr);
      if (match.destination_url.is_valid()) {
        AcceptMatch(match, std::nullopt, new_entry);
      }
    }
    Close();
    return;
  }

  // Acting can switch spaces, which can end up rebuilding |items_|.
  Item item = std::move(*it);
  switch (item.kind) {
    case ResultKind::kNavigate:
    case ResultKind::kSearch:
      if (item.match) {
        AcceptMatch(*item.match, item.match_line, new_entry);
      } else {
        AcceptSiteSearch(item.url, new_entry);
      }
      break;
    case ResultKind::kEntry:
      AcceptEntry(item);
      break;
    case ResultKind::kSpace:
      AcceptSpace(item.space_id);
      break;
    case ResultKind::kCommand:
      if (item.command == CommandBarCommand::kAskClaude) {
        // The question is the row's subtitle; "Chat with Claude" has none.
        if (claude::ClaudePanel* panel = claude::ClaudePanel::From(browser_)) {
          panel->Ask(base::UTF16ToUTF8(item.subtitle));
        }
      } else {
        RunCommand(item.command);
      }
      break;
    case ResultKind::kOtherDeviceTab:
      AcceptOtherDeviceTab(item.url);
      break;
    case ResultKind::kAskClaude:
      // The page asks with Ask(); the bar stays open for the answer.
      Ask(base::UTF16ToUTF8(item.subtitle), /*about_page=*/true);
      return;
  }
  Close();
}

void CommandBarPageHandler::Close() {
  CancelAnswer();
  autocomplete_->Stop(AutocompleteStopReason::kClobbered);
  if (controller_ && controller_->embedder()) {
    controller_->embedder()->CloseUI();
  }
}

void CommandBarPageHandler::Ask(const std::string& question,
                                bool about_page) {
  CancelAnswer();
  const std::string trimmed(
      base::TrimWhitespaceASCII(question, base::TRIM_ALL));
  if (trimmed.empty()) {
    return;
  }
  if (!IsAskAvailable()) {
    claude::ClaudeQuick* quick =
        browser_->GetProfile()->IsOffTheRecord()
            ? nullptr
            : claude::ClaudeQuick::Get(browser_->GetProfile());
    page_->OnAnswerDone(claude::DescribeQuickError(
        quick && quick->IsSetUp() ? claude::QuickError::kOff
                                  : claude::QuickError::kNotSetUp));
    return;
  }
  std::string title;
  std::string host;
  asked_question_ = trimmed;
  asked_page_line_ = about_page && GetAboutPage(&title, &host)
                         ? claude::DescribeAskPage(title, host)
                         : std::string();
  answer_.clear();
  Profile* profile = browser_->GetProfile();
  claude::QuickRequest request = claude::MakeAskRequest(
      asked_question_, asked_page_line_,
      profile->GetPrefs()->GetString(claude::prefs::CurrentPref(
          *profile->GetPrefs(), claude::prefs::kCommandBarAskModel)),
      g_browser_process->GetApplicationLocale());
  answer_request_ = claude::ClaudeQuick::Get(profile)->Stream(
      std::move(request),
      base::BindRepeating(&CommandBarPageHandler::OnAnswerText,
                          weak_factory_.GetWeakPtr()),
      base::BindOnce(&CommandBarPageHandler::OnAnswerDone,
                     weak_factory_.GetWeakPtr()));
}

void CommandBarPageHandler::ContinueInChat() {
  if (asked_question_.empty()) {
    return;
  }
  const std::string question = asked_question_;
  const std::string page_line = asked_page_line_;
  // What came so far, if Claude is still answering.
  const std::string answer = answer_;
  CancelAnswer();
  if (claude::ClaudePanel* panel = claude::ClaudePanel::From(browser_)) {
    if (answer.empty()) {
      panel->Ask(question);
    } else {
      panel->Continue(question, page_line, answer);
    }
  }
  Close();
}

void CommandBarPageHandler::CancelAnswer() {
  if (answer_request_) {
    if (claude::ClaudeQuick* quick =
            claude::ClaudeQuick::Get(browser_->GetProfile())) {
      quick->Cancel(answer_request_);
    }
    answer_request_ = 0;
  }
}

void CommandBarPageHandler::OnAnswerText(const std::string& text) {
  answer_ = text;
  page_->OnAnswer(text);
}

void CommandBarPageHandler::OnAnswerDone(
    base::expected<base::DictValue, claude::QuickError> result) {
  answer_request_ = 0;
  if (!result.has_value()) {
    page_->OnAnswerDone(claude::DescribeQuickError(result.error()));
    return;
  }
  if (const std::string* text = result->FindString("text")) {
    answer_ = std::string(base::TrimWhitespaceASCII(*text, base::TRIM_ALL));
    page_->OnAnswer(answer_);
    CountFeatureUse(reports::kUseCommandBarAnswers);
  }
  page_->OnAnswerDone(answer_.empty() ? l10n_util::GetStringUTF8(
                                            IDS_COMPASS_COMMAND_BAR_NO_ANSWER)
                                      : std::string());
}

bool CommandBarPageHandler::IsAskAvailable() const {
  Profile* profile = browser_->GetProfile();
  if (profile->IsOffTheRecord()) {
    return false;
  }
  claude::ClaudeQuick* quick = claude::ClaudeQuick::Get(profile);
  WindowFeatures* features = WindowFeatures::From(browser_);
  return quick && quick->IsEnabled(claude::prefs::kCommandBarAsk) &&
         (!features ||
          claude::prefs::AiOnIn(*profile->GetPrefs(),
                                features->space_model().id()));
}

bool CommandBarPageHandler::GetAboutPage(std::string* title,
                                         std::string* host) const {
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  if (!tab) {
    return false;
  }
  content::WebContents* contents = tab->GetContents();
  const GURL& url = contents->GetLastCommittedURL();
  // Web pages only: never the browser's own.
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return false;
  }
  *title = base::UTF16ToUTF8(contents->GetTitle());
  *host = std::string(url.host());
  return true;
}

void CommandBarPageHandler::OnResultChanged(AutocompleteController* controller,
                                            bool default_match_changed) {
  Rebuild();
}

void CommandBarPageHandler::Rebuild() {
  std::vector<Item> items;
  std::u16string inline_autocompletion;
  const bool empty = base::TrimWhitespace(text_, base::TRIM_ALL).empty();
  ask_row_ = false;

  if (site_) {
    AddSiteItems(items);
  } else if (empty) {
    if (mode_ == Mode::kNewEntry) {
      AddRecentTodayItems(items);
    }
    AddCommandItems(items);
  } else {
    const AutocompleteResult& result = autocomplete_->result();
    // A question leads, with "Ask Claude" (or GPT, Gemini, AI), when its
    // feature is on.
    ask_row_ = IsAskAvailable() &&
               claude::LooksLikeQuestion(
                   text_, g_browser_process->GetApplicationLocale());
    if (ask_row_) {
      Item item;
      item.kind = ResultKind::kAskClaude;
      item.title = claude::AskTitle(
          claude::prefs::CurrentProvider(*browser_->GetProfile()->GetPrefs()));
      item.subtitle =
          std::u16string(base::TrimWhitespace(text_, base::TRIM_ALL));
      item.action =
          l10n_util::GetStringUTF8(IDS_COMPASS_COMMAND_BAR_ACTION_ANSWER);
      item.command_symbol = kAskSymbol;
      AssignId(item, "a:ask");
      items.push_back(std::move(item));
    }
    // Commands the query names come next: typing "settings" means the
    // command, not a search for it.
    const size_t named_start = items.size();
    AddCommandItems(items, CommandRows::kNamed);
    const bool named_command = items.size() > named_start;
    // Then the default match: it's what Enter takes otherwise.
    size_t first_other = 0;
    if (!result.empty() && result.match_at(0).allowed_to_be_default_match) {
      const AutocompleteMatch& match = result.match_at(0);
      items.push_back(MatchItem(match, 0));
      // Enter asks or runs the command: nothing is completed in the field.
      if (!ask_row_ && !named_command) {
        inline_autocompletion = match.inline_autocompletion;
      }
      first_other = 1;
    }
    AddEntryItems(items);
    for (size_t i = first_other; i < result.size(); ++i) {
      items.push_back(MatchItem(result.match_at(i), i));
    }
    AddOtherDeviceTabItems(items);
    AddSpaceItems(items);
    AddCommandItems(items, CommandRows::kOthers);

    // The site Tab would search: one the text names, preferring where the
    // results lead. Not for a question, whose row Tab asks.
    if (site_search::SiteSearchService* sites = GetSiteSearch();
        sites && !ask_row_) {
      std::vector<GURL> hints;
      for (const AutocompleteMatch& match : result) {
        hints.push_back(match.destination_url);
      }
      offered_site_ = sites->FindSite(text_, hints);
    }
  }

  items_ = std::move(items);
  std::vector<command_bar::mojom::ResultPtr> results;
  for (const Item& item : items_) {
    auto result = command_bar::mojom::Result::New();
    result->id = item.id;
    result->kind = item.kind;
    result->title = base::UTF16ToUTF8(item.title);
    result->subtitle = base::UTF16ToUTF8(item.subtitle);
    result->action = item.action;
    result->icon_url = item.icon_url;
    result->command_symbol = item.command_symbol;
    if (item.match) {
      result->fill_text =
          base::UTF16ToUTF8(ToCompassText(item.match->fill_into_edit));
    } else if (item.kind == ResultKind::kEntry) {
      result->fill_text = ToCompassURL(item.icon_url).spec();
    } else if (item.kind == ResultKind::kOtherDeviceTab) {
      result->fill_text = ToCompassURL(item.url).spec();
    }
    if (item.kind == ResultKind::kAskClaude) {
      std::string title;
      std::string host;
      if (GetAboutPage(&title, &host)) {
        result->about_page = title.empty() ? host : title;
      }
    }
    switch (item.space_icon.kind()) {
      case SpaceIcon::Kind::kNone:
        break;
      case SpaceIcon::Kind::kEmoji:
        result->space_emoji = item.space_icon.value();
        break;
      case SpaceIcon::Kind::kSymbol:
        result->space_symbol = item.space_icon.value();
        break;
    }
    results.push_back(std::move(result));
  }
  command_bar::mojom::SitePtr site;
  if (site_) {
    site = SiteForPage(*site_);
  } else if (offered_site_) {
    site = SiteForPage(*offered_site_);
  }
  page_->SetResults(base::UTF16ToUTF8(text_),
                    site_ ? site_->id : std::string(), std::move(results),
                    base::UTF16ToUTF8(inline_autocompletion), std::move(site));
}

CommandBarPageHandler::Item CommandBarPageHandler::MatchItem(
    const AutocompleteMatch& match,
    size_t line) {
  Item item;
  const bool search = AutocompleteMatch::IsSearchType(match.type);
  item.kind = search ? ResultKind::kSearch : ResultKind::kNavigate;
  item.title = ToCompassText(match.contents);
  item.subtitle = match.description;
  // A search row has no label at its end: the glyph says what it does.
  if (!search) {
    item.action = l10n_util::GetStringUTF8(IDS_COMPASS_OPEN);
    item.icon_url = match.destination_url;
  }
  item.match = match;
  item.match_line = line;
  AssignId(item, "m:" + match.destination_url.spec());
  return item;
}

void CommandBarPageHandler::AddEntryItems(std::vector<Item>& items) {
  WindowFeatures *features = GetFeatures();
  if (!features) {
    return;
  }
  const std::vector<std::u16string> words = GetWords(text_);
  const SpaceModel& own_space = features->space_model();
  std::vector<const SpaceModel*> spaces;
  if (features->is_blank_window()) {
    // It can't show the others.
    spaces = {&own_space};
  } else {
    spaces = {&features->service().space_list().favorites(), &own_space};
    for (const auto& space : features->service().space_list().spaces()) {
      if (space.get() != &own_space) {
        spaces.push_back(space.get());
      }
    }
  }

  size_t count = 0;
  for (const SpaceModel* space : spaces) {
    for (const SidebarNode* root :
         {space->pinned_root(), space->today_root()}) {
      ForEachTab(*root, [&](const SidebarNode& node) {
        if (count == kMaxEntries ||
            !ContainsAll(
                base::i18n::ToLower(
                    node.custom_title() + u" " + node.title() + u" " +
                    base::UTF8ToUTF16(ToCompassURL(node.url()).spec())),
                words)) {
          return;
        }
        items.push_back(EntryItem(node, *space));
        ++count;
      });
    }
  }
}

void CommandBarPageHandler::AddRecentTodayItems(std::vector<Item>& items) {
  WindowFeatures *features = GetFeatures();
  if (!features) {
    return;
  }
  const SpaceModel& space = features->space_model();
  std::vector<const SidebarNode*> nodes;
  ForEachTab(*space.today_root(),
             [&](const SidebarNode& node) { nodes.push_back(&node); });
  std::ranges::stable_sort(nodes, std::ranges::greater(),
                           &SidebarNode::last_active);
  nodes.resize(std::min(nodes.size(), kMaxRecentEntries));
  for (const SidebarNode* node : nodes) {
    items.push_back(EntryItem(*node, space));
  }
}

CommandBarPageHandler::Item CommandBarPageHandler::EntryItem(
    const SidebarNode& node,
    const SpaceModel& space) {
  WindowFeatures *features = GetFeatures();
  const bool favorite = space.kind() == SpaceModel::Kind::kFavorites;
  const bool own_space = &features->space_model() == &space;
  const bool live = features->registry().GetTab(&node);

  Item item;
  item.kind = ResultKind::kEntry;
  item.title = GetEntryTitle(node);
  item.subtitle = base::UTF8ToUTF16(ToCompassURL(node.url()).spec());
  if (favorite) {
    item.subtitle = l10n_util::GetStringFUTF16(
        IDS_COMPASS_COMMAND_BAR_FAVORITE_SUBTITLE, item.subtitle);
    if (const SpaceModel* own =
            features->service().space_list().GetFavoriteSpace(node);
        own && own != &features->space_model()) {
      item.subtitle = own->name() + u" · " + item.subtitle;
    }
  } else if (!own_space) {
    item.subtitle = space.name() + u" · " + item.subtitle;
  }
  item.action = l10n_util::GetStringUTF8(
      live ? IDS_COMPASS_COMMAND_BAR_ACTION_SWITCH_TO_TAB : IDS_COMPASS_OPEN);
  item.icon_url = node.url();
  item.node_id = node.id();
  item.space_id = space.id();
  item.favorite = favorite;
  AssignId(item, "e:" + node.id().AsLowercaseString());
  return item;
}

void CommandBarPageHandler::AddSpaceItems(std::vector<Item>& items) {
  WindowFeatures *features = GetFeatures();
  if (!features) {
    return;
  }
  const std::vector<std::u16string> words = GetWords(text_);
  // Every profile's (docs/design/spaces.md, slice 3).
  for (const SpaceDirectory::Entry& entry : GetSwitchableSpaces(browser_)) {
    const SpaceModel* space = entry.space;
    if (space == &features->space_model() ||
        !ContainsAll(base::i18n::ToLower(space->name()), words)) {
      continue;
    }
    Item item;
    item.kind = ResultKind::kSpace;
    item.title = space->name();
    item.action = entry.profile == browser_->GetProfile()
                      ? l10n_util::GetStringUTF8(
                            IDS_COMPASS_COMMAND_BAR_ACTION_SWITCH_TO_SPACE)
                      : l10n_util::GetStringFUTF8(
                            IDS_COMPASS_COMMAND_BAR_ACTION_SWITCH_TO_SPACE_IN,
                            SpaceDirectory::GetProfileName(entry.profile));
    item.space_id = space->id();
    item.space_icon = space->icon();
    AssignId(item, "s:" + space->id().AsLowercaseString());
    items.push_back(std::move(item));
  }
}

void CommandBarPageHandler::AddCommandItems(std::vector<Item>& items,
                                            CommandRows rows) {
  const std::vector<std::u16string> words = GetWords(text_);
  // Whether |rows| takes a matching command |name|.
  auto takes = [&](const std::u16string& name) {
    switch (rows) {
      case CommandRows::kAll:
        return true;
      case CommandRows::kNamed:
        return NamesCommand(name, words);
      case CommandRows::kOthers:
        return !NamesCommand(name, words);
    }
  };
  for (const CommandInfo& info : kCommands) {
    const std::u16string name = l10n_util::GetStringUTF16(info.name_id);
    if (!IsCommandAvailable(info.command) ||
        !ContainsAll(base::i18n::ToLower(name), words) || !takes(name)) {
      continue;
    }
    Item item;
    item.kind = ResultKind::kCommand;
    item.title = name;
    item.command = info.command;
    item.command_symbol = info.symbol;
    AssignId(item, "c:" + base::NumberToString(static_cast<int>(info.command)));
    items.push_back(std::move(item));
  }

  // The AI, last: "Chat with Claude" (or GPT, Gemini, AI) for no text or
  // text naming it, else "Ask Claude" with the text as the question. Named
  // ("chat"), it leads with the other named commands.
  const claude::AIProvider provider =
      claude::prefs::CurrentProvider(*browser_->GetProfile()->GetPrefs());
  const std::u16string chat = claude::ChatWithTitle(provider);
  if (!IsCommandAvailable(CommandBarCommand::kAskClaude) || !takes(chat)) {
    return;
  }
  const std::u16string question(
      base::TrimWhitespace(text_, base::TRIM_ALL));
  Item item;
  item.kind = ResultKind::kCommand;
  item.command = CommandBarCommand::kAskClaude;
  item.command_symbol = kChatSymbol;
  if (words.empty() || ContainsAll(base::i18n::ToLower(chat), words)) {
    item.title = chat;
    item.action = l10n_util::GetStringUTF8(IDS_COMPASS_OPEN);
  } else if (ask_row_) {
    // "Ask Claude" leads, answering here; this one asks in the chat.
    item.title = l10n_util::GetStringUTF16(IDS_COMPASS_COMMAND_BAR_ASK_IN_CHAT);
    item.subtitle = question;
    item.action = l10n_util::GetStringUTF8(IDS_COMPASS_COMMAND_BAR_ACTION_ASK);
  } else {
    item.title = claude::AskTitle(provider);
    item.subtitle = question;
    item.action = l10n_util::GetStringUTF8(IDS_COMPASS_COMMAND_BAR_ACTION_ASK);
  }
  AssignId(item, "c:claude");
  items.push_back(std::move(item));
}

void CommandBarPageHandler::AddOtherDeviceTabItems(std::vector<Item>& items) {
  if (browser_->GetProfile()->IsOffTheRecord() || !other_device_tabs_getter_) {
    return;
  }
  const std::vector<OtherDevice> devices = other_device_tabs_getter_.Run();
  for (const OtherDeviceTabMatch& match :
       MatchOtherDeviceTabs(devices, text_, kMaxOtherDeviceTabs)) {
    const OtherDevice& device = devices[match.device];
    const OtherDeviceTab& tab = device.tabs[match.tab];
    const std::u16string url = base::UTF8ToUTF16(ToCompassURL(tab.url).spec());
    Item item;
    item.kind = ResultKind::kOtherDeviceTab;
    item.title = tab.title.empty() ? url : tab.title;
    // Grouped by device: the rows of one device are together, each says
    // which.
    item.subtitle = l10n_util::GetStringFUTF16(
        IDS_COMPASS_COMMAND_BAR_OTHER_DEVICE_SUBTITLE, device.name, url);
    item.action = l10n_util::GetStringUTF8(IDS_COMPASS_OPEN);
    item.icon_url = tab.url;
    item.url = tab.url;
    AssignId(item,
             "t:" + base::UTF16ToUTF8(device.name) + " " + tab.url.spec());
    items.push_back(std::move(item));
  }
}

void CommandBarPageHandler::AddSiteItems(std::vector<Item>& items) {
  site_search::SiteSearchService* sites = GetSiteSearch();
  if (!sites) {
    return;
  }
  const std::u16string query(base::TrimWhitespace(text_, base::TRIM_ALL));
  std::set<std::u16string> listed;
  auto fold = [](const std::u16string& text) {
    return base::i18n::ToLower(text);
  };
  // The search itself, which Enter takes.
  if (!query.empty()) {
    items.push_back(SiteSearchItem(query));
    listed.insert(fold(query));
  }
  // Its search engine's suggestions (Query() asked in keyword mode).
  if (!query.empty() && !site_->keyword.empty()) {
    const AutocompleteResult& result = autocomplete_->result();
    size_t suggestions = 0;
    for (size_t i = 0; i < result.size() && suggestions < 6; ++i) {
      const AutocompleteMatch& match = result.match_at(i);
      if (!AutocompleteMatch::IsSearchType(match.type) ||
          match.keyword != site_->keyword ||
          !listed.insert(fold(match.contents)).second) {
        continue;
      }
      Item item = MatchItem(match, i);
      item.subtitle.clear();
      items.push_back(std::move(item));
      ++suggestions;
    }
  }
  // What was searched there before.
  for (const std::u16string& past :
       sites->GetPastQueries(*site_, query, query.empty() ? 8 : 4)) {
    if (listed.insert(fold(past)).second) {
      items.push_back(SiteSearchItem(past));
    }
  }
}

CommandBarPageHandler::Item CommandBarPageHandler::SiteSearchItem(
    const std::u16string& query) {
  Item item;
  item.kind = ResultKind::kSearch;
  item.title = query;
  item.url = GetSiteSearch()->GetSearchURL(*site_, query);
  AssignId(item, "s:" + base::UTF16ToUTF8(query));
  return item;
}

command_bar::mojom::SitePtr CommandBarPageHandler::SiteForPage(
    const site_search::Site& site) {
  auto result = command_bar::mojom::Site::New();
  result->id = site.id;
  result->name = base::UTF16ToUTF8(site.name);
  result->home = site.home;
  if (site_search::SiteSearchService* sites = GetSiteSearch()) {
    // A color worked out later sends the list again.
    std::optional<SkColor> color = sites->GetColor(
        site, base::BindOnce(&CommandBarPageHandler::Rebuild,
                             weak_factory_.GetWeakPtr()));
    if (color) {
      result->has_color = true;
      result->color = *color & 0xffffff;
    }
  }
  return result;
}

site_search::SiteSearchService* CommandBarPageHandler::GetSiteSearch() const {
  return site_search::SiteSearchServiceFactory::GetForProfile(
      browser_->GetProfile());
}

void CommandBarPageHandler::AssignId(Item& item, const std::string& key) {
  auto [it, inserted] = ids_.try_emplace(key, next_id_);
  if (inserted) {
    ++next_id_;
  }
  item.id = it->second;
}

void CommandBarPageHandler::AcceptMatch(const AutocompleteMatch& match,
                                        std::optional<size_t> line,
                                        bool new_entry) {
  // Teach the shortcuts provider, as the omnibox does.
  if (scoped_refptr<ShortcutsBackend> shortcuts =
          ShortcutsBackendFactory::GetForProfile(browser_->GetProfile())) {
    shortcuts->AddOrUpdateShortcut(text_, match);
  }

  const WindowOpenDisposition disposition =
      new_entry || mode_ == Mode::kNewEntry ||
              !browser_->GetActiveTabInterface()
          ? WindowOpenDisposition::kNewForegroundTab
          : WindowOpenDisposition::kCurrentTab;
  if (line) {
    LogMatch(match, *line, disposition);
  }

  NavigateParams params(
      browser_, match.destination_url,
      ui::PageTransitionFromInt(match.transition |
                                ui::PAGE_TRANSITION_FROM_ADDRESS_BAR));
  params.disposition = disposition;
  params.window_action = NavigateParams::WindowAction::kShowWindow;
  Navigate(&params);
}

void CommandBarPageHandler::AcceptSiteSearch(const GURL& url, bool new_entry) {
  const WindowOpenDisposition disposition =
      new_entry || mode_ == Mode::kNewEntry ||
              !browser_->GetActiveTabInterface()
          ? WindowOpenDisposition::kNewForegroundTab
          : WindowOpenDisposition::kCurrentTab;
  NavigateParams params(
      browser_, url,
      ui::PageTransitionFromInt(ui::PAGE_TRANSITION_GENERATED |
                                ui::PAGE_TRANSITION_FROM_ADDRESS_BAR));
  params.disposition = disposition;
  params.window_action = NavigateParams::WindowAction::kShowWindow;
  Navigate(&params);
}

void CommandBarPageHandler::LogMatch(const AutocompleteMatch& match,
                                     size_t line,
                                     WindowOpenDisposition disposition) {
  const AutocompleteInput& input = autocomplete_->input();
  const base::TimeTicks now = base::TimeTicks::Now();
  // As the omnibox does when the user didn't edit: "unknown".
  base::TimeDelta since_first_edit = base::Milliseconds(-1);
  base::TimeDelta since_default_match_changed = base::Milliseconds(-1);
  if (!first_edit_time_.is_null() && !input.IsZeroSuggest()) {
    since_first_edit = now - first_edit_time_;
    since_default_match_changed =
        std::min(now - autocomplete_->last_time_default_match_changed(),
                 since_first_edit);
  }
  Profile* profile = browser_->GetProfile();
  OmniboxLog log(
      input.IsZeroSuggest() ? std::u16string() : text_, just_deleted_,
      input.type(), /*in_keyword_mode=*/false,
      metrics::OmniboxEventProto::INVALID, /*is_popup_open=*/true,
      OmniboxPopupSelection(line), disposition, /*is_paste_and_go=*/false,
      SessionID::InvalidValue(), GetPageClassification(mode_), since_first_edit,
      match.allowed_to_be_default_match ? match.inline_autocompletion.length()
                                        : std::u16string::npos,
      since_default_match_changed, autocomplete_->result(),
      match.destination_url, profile->IsOffTheRecord(), input.IsZeroSuggest(),
      match.session);
  // Only a load in place knows its tab yet.
  if (disposition == WindowOpenDisposition::kCurrentTab) {
    if (tabs::TabInterface* tab = browser_->GetActiveTabInterface()) {
      log.tab_id = sessions::SessionTabHelper::IdForTab(tab->GetContents());
    }
  }
  log.input_state = input.input_state();
  autocomplete_->AddProviderAndTriggeringLogs(&log);

  if (predictors::AutocompleteActionPredictor* predictor =
          predictors::AutocompleteActionPredictorFactory::GetForProfile(
              profile)) {
    predictor->OnOmniboxOpenedUrl(log);
  }
  OmniboxEventGlobalTracker::GetInstance()->OnURLOpened(&log);
}

void CommandBarPageHandler::AcceptEntry(const Item& item) {
  WindowFeatures *features = GetFeatures();
  if (!features) {
    return;
  }
  SpaceList& list = features->service().space_list();
  // Favorites are in every space: no switch, unless one is only in another.
  SpaceModel* space =
      item.favorite ? &list.favorites() : list.FindSpace(item.space_id);
  if (!space) {
    return;
  }
  if (!item.favorite && space != &features->space_model()) {
    features->SwitchToSpace(*space);
  }
  SidebarNode* node = space->FindById(item.node_id);
  if (!node || node->type() != SidebarNode::Type::kTab) {
    return;
  }
  if (SpaceModel* own = list.GetFavoriteSpace(*node);
      own && own != &features->space_model()) {
    features->SwitchToSpace(*own);
  }
  if (!features->has_tab_strip_bridge()) {
    return;
  }
  if (tabs::TabInterface* tab = features->tab_strip_bridge().OpenNode(node)) {
    TabStripModel* model = browser_->GetTabStripModel();
    model->ActivateTabAt(model->GetIndexOfTab(tab));
  }
}

void CommandBarPageHandler::AcceptSpace(const base::Uuid& space_id) {
  if (!GetFeatures()) {
    return;
  }
  // Another profile's swaps the window.
  SpaceDirectory::Entry entry = FindSwitchableSpace(browser_, space_id);
  if (entry.space) {
    SwitchWindowToSpace(browser_, entry.profile, *entry.space);
  }
}

void CommandBarPageHandler::AcceptOtherDeviceTab(const GURL& url) {
  // A new foreground tab is a new Today entry of the window's space
  // (TabStripBridge), whatever the bar's mode.
  NavigateParams params(browser_, url, ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  params.window_action = NavigateParams::WindowAction::kShowWindow;
  Navigate(&params);
}

void CommandBarPageHandler::RunCommand(CommandBarCommand command) {
  if (!IsCommandAvailable(command)) {
    return;
  }
  WindowFeatures *features = GetFeatures();
  switch (command) {
    case CommandBarCommand::kNewSpace:
      features->AddSpaceAndSwitch();
      break;
    case CommandBarCommand::kNewLocalSpace:
      features->AddSpaceAndSwitch(/*synced=*/false);
      break;
    case CommandBarCommand::kNewBlankWindow:
      chrome::ExecuteCommand(browser_, kNewBlankWindowCommand);
      break;
    case CommandBarCommand::kPinEntry: {
      SidebarNode* node = GetActiveNode();
      // A pane moves with its split.
      SidebarNode* entry = node->parent()->type() == SidebarNode::Type::kSplit
                               ? node->parent()
                               : node;
      SpaceModel& space = features->space_model();
      if (space.CanMove(entry, space.pinned_root())) {
        space.Move(entry, space.pinned_root(),
                   space.pinned_root()->children().size());
      }
      break;
    }
    case CommandBarCommand::kUnpinEntry: {
      SidebarNode* node = GetActiveNode();
      SidebarNode* entry = node->parent()->type() == SidebarNode::Type::kSplit
                               ? node->parent()
                               : node;
      SpaceModel& space = features->space_model();
      if (space.CanMove(entry, space.today_root())) {
        space.Move(entry, space.today_root(), 0);
      }
      break;
    }
    case CommandBarCommand::kAddFavorite: {
      SpaceModel& favorites = features->service().space_list().favorites();
      MoveEntry(browser_->GetProfile(), GetActiveNode(), favorites,
                favorites.pinned_root(),
                favorites.pinned_root()->children().size());
      break;
    }
    case CommandBarCommand::kRemoveFavorite: {
      SpaceModel& space = features->space_model();
      MoveEntry(browser_->GetProfile(), GetActiveNode(), space,
                space.today_root(), 0);
      break;
    }
    case CommandBarCommand::kCopyUrl:
      chrome::ExecuteCommand(browser_, IDC_COPY_URL);
      break;
    case CommandBarCommand::kReload:
      chrome::ExecuteCommand(browser_, IDC_RELOAD);
      break;
    case CommandBarCommand::kHistory:
      chrome::ExecuteCommand(browser_, IDC_SHOW_HISTORY);
      break;
    case CommandBarCommand::kDownloads:
      chrome::ExecuteCommand(browser_, IDC_SHOW_DOWNLOADS);
      break;
    case CommandBarCommand::kExtensions:
      chrome::ExecuteCommand(browser_, IDC_MANAGE_EXTENSIONS);
      break;
    case CommandBarCommand::kSettings:
      chrome::ExecuteCommand(browser_, IDC_OPTIONS);
      break;
    case CommandBarCommand::kImportFromArc:
      chrome::ShowSettingsSubPage(browser_, kArcImportSettingsSubPage);
      break;
    case CommandBarCommand::kKeyboardShortcuts:
      chrome::ShowSettingsSubPage(browser_, kShortcutsSettingsSubPage);
      break;
    case CommandBarCommand::kRouteSiteToSpace:
      // The section's form, filled in with the domain (a normalized one is
      // plain ASCII, safe in a query).
      chrome::ShowSettingsSubPage(
          browser_, std::string(kLinksSettingsSubPage) +
                        "?add=" + GetActiveRuleDomain().value_or(""));
      break;
    case CommandBarCommand::kBoostSite:
      // The editor on the host (canonical, so plain ASCII, safe in a query).
      chrome::ShowSettingsSubPage(
          browser_, std::string(kBoostsSettingsSubPage) +
                        "?add=" + GetActiveBoostHost().value_or(""));
      break;
    case CommandBarCommand::kZapSite:
      zap::StartZap(browser_->GetActiveTabInterface()->GetContents());
      break;
    case CommandBarCommand::kTidyToday:
      TodayTidier::Get(browser_->GetProfile())->Tidy(features->space_model());
      break;
    case CommandBarCommand::kNewEasel:
      easels::NewEaselInWindow(browser_);
      break;
    case CommandBarCommand::kCaptureToEasel:
      // The bar closes after this; the overlay takes the page's keys.
      easels::StartCaptureToEasel(
          browser_->GetActiveTabInterface()->GetContents());
      break;
    case CommandBarCommand::kCaptureScreenshot:
      easels::StartCaptureScreenshot(
          browser_->GetActiveTabInterface()->GetContents());
      break;
    case CommandBarCommand::kReaderMode:
    case CommandBarCommand::kLeaveReaderMode:
      if (ReaderMode* reader_mode = ReaderMode::From(browser_)) {
        reader_mode->Toggle();
      }
      break;
    case CommandBarCommand::kTranslatePage:
    case CommandBarCommand::kShowOriginal:
      if (tabs::TabInterface* tab = browser_->GetActiveTabInterface()) {
        if (ChromeTranslateClient* client =
                ChromeTranslateClient::FromWebContents(tab->GetContents())) {
          if (command == CommandBarCommand::kShowOriginal) {
            client->GetTranslateManager()->RevertTranslation();
          } else {
            // As the page's "Translate to …": the bubble, translating.
            client->GetTranslateManager()->ShowTranslateUI(
                /*auto_translate=*/true, /*triggered_from_menu=*/true);
          }
        }
      }
      break;
    case CommandBarCommand::kDevMode:
    case CommandBarCommand::kLeaveDevMode:
      if (DevModeController* dev_mode = DevModeController::From(browser_)) {
        dev_mode->ToggleForActiveTab();
      }
      break;
    case CommandBarCommand::kDarkMode:
    case CommandBarCommand::kLeaveDarkMode:
      if (tabs::TabInterface* tab = browser_->GetActiveTabInterface()) {
        SetDarkModeForSite(tab->GetContents(),
                           command == CommandBarCommand::kDarkMode);
      }
      break;
    case CommandBarCommand::kAskClaude:
      // Handled by Accept(), which has the question.
      break;
  }
}

bool CommandBarPageHandler::IsCommandAvailable(
    CommandBarCommand command) const {
  WindowFeatures *features = GetFeatures();
  switch (command) {
    case CommandBarCommand::kNewSpace:
    case CommandBarCommand::kNewLocalSpace:
      return features && !features->is_parking_window() &&
             !features->is_blank_window();
    case CommandBarCommand::kNewBlankWindow:
      return features && !features->is_parking_window();
    case CommandBarCommand::kPinEntry: {
      const SidebarNode* node = GetActiveNode();
      // Not in incognito, which has no Pinned.
      return node && !IsFavorite(*node) && !IsPinned(*node) &&
             features->space_model().has_pinned();
    }
    case CommandBarCommand::kUnpinEntry: {
      const SidebarNode* node = GetActiveNode();
      return node && IsPinned(*node);
    }
    case CommandBarCommand::kAddFavorite: {
      const SidebarNode* node = GetActiveNode();
      if (!node || IsFavorite(*node) || features->is_blank_window()) {
        return false;
      }
      const SpaceModel& favorites =
          features->service().space_list().favorites();
      return features->space_model().CanMoveToSpace(node, favorites,
                                                    favorites.pinned_root());
    }
    case CommandBarCommand::kRemoveFavorite: {
      const SidebarNode* node = GetActiveNode();
      return node && IsFavorite(*node);
    }
    case CommandBarCommand::kCopyUrl:
    case CommandBarCommand::kReload:
      return browser_->GetActiveTabInterface();
    case CommandBarCommand::kHistory:
    case CommandBarCommand::kDownloads:
    case CommandBarCommand::kExtensions:
    case CommandBarCommand::kSettings:
    case CommandBarCommand::kKeyboardShortcuts:
      return true;
    case CommandBarCommand::kImportFromArc:
      return !browser_->GetProfile()->IsOffTheRecord();
    case CommandBarCommand::kRouteSiteToSpace:
      return features && !features->is_parking_window() &&
             GetActiveRuleDomain().has_value();
    case CommandBarCommand::kBoostSite:
      return GetActiveBoostHost().has_value();
    case CommandBarCommand::kZapSite: {
      tabs::TabInterface* tab = browser_->GetActiveTabInterface();
      return tab && zap::ZapSiteFor(tab->GetContents()).has_value();
    }
    case CommandBarCommand::kTidyToday: {
      // Never in incognito, whose profile has no TodayTidier.
      if (browser_->GetProfile()->IsOffTheRecord() || !features ||
          features->is_parking_window()) {
        return false;
      }
      TodayTidier* tidier = TodayTidier::Get(browser_->GetProfile());
      return tidier && !features->is_blank_window() &&
             tidier->CanTidy(features->space_model());
    }
    case CommandBarCommand::kNewEasel:
      // Boards are the profile's: never off the record.
      return features && !features->is_parking_window() &&
             easels::EaselStore::Get(browser_->GetProfile());
    case CommandBarCommand::kCaptureToEasel: {
      tabs::TabInterface* tab = browser_->GetActiveTabInterface();
      return tab && easels::CanCaptureToEasel(tab->GetContents());
    }
    case CommandBarCommand::kCaptureScreenshot: {
      tabs::TabInterface* tab = browser_->GetActiveTabInterface();
      return tab && easels::CanCaptureScreenshot(tab->GetContents());
    }
    case CommandBarCommand::kReaderMode: {
      ReaderMode* reader_mode = ReaderMode::From(browser_);
      return reader_mode && reader_mode->IsAvailable() &&
             !reader_mode->IsShowing();
    }
    case CommandBarCommand::kLeaveReaderMode: {
      ReaderMode* reader_mode = ReaderMode::From(browser_);
      return reader_mode && reader_mode->IsShowing();
    }
    case CommandBarCommand::kTranslatePage:
    case CommandBarCommand::kShowOriginal: {
      tabs::TabInterface* tab = browser_->GetActiveTabInterface();
      ChromeTranslateClient* client =
          tab ? ChromeTranslateClient::FromWebContents(tab->GetContents())
              : nullptr;
      if (!client) {
        return false;
      }
      const bool translated = client->GetLanguageState().IsPageTranslated();
      if (command == CommandBarCommand::kShowOriginal) {
        return translated;
      }
      return !translated &&
             client->GetTranslateManager()->CanManuallyTranslate();
    }
    case CommandBarCommand::kDevMode: {
      DevModeController* dev_mode = DevModeController::From(browser_);
      return dev_mode && dev_mode->CanToggleForActiveTab() &&
             !dev_mode->IsEnabledForActiveTab();
    }
    case CommandBarCommand::kLeaveDevMode: {
      DevModeController* dev_mode = DevModeController::From(browser_);
      return dev_mode && dev_mode->IsEnabledForActiveTab();
    }
    case CommandBarCommand::kDarkMode:
    case CommandBarCommand::kLeaveDarkMode: {
      tabs::TabInterface* tab = browser_->GetActiveTabInterface();
      if (!tab ||
          !dark_mode::CanEnable(tab->GetContents()->GetLastCommittedURL())) {
        return false;
      }
      return dark_mode::IsEnabledFor(tab->GetContents()) ==
             (command == CommandBarCommand::kLeaveDarkMode);
    }
    case CommandBarCommand::kAskClaude:
      // The key and the settings are the profile's.
      return !browser_->GetProfile()->IsOffTheRecord();
  }
}

std::optional<std::string> CommandBarPageHandler::GetActiveRuleDomain() const {
  // Rules are the profile's: never off the record.
  if (browser_->GetProfile()->IsOffTheRecord()) {
    return std::nullopt;
  }
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  if (!tab || !tab->GetContents()) {
    return std::nullopt;
  }
  return NormalizeLinkRuleDomain(
      tab->GetContents()->GetLastCommittedURL().spec());
}

std::optional<std::string> CommandBarPageHandler::GetActiveBoostHost() const {
  // Boosts are the profile's: never off the record.
  if (browser_->GetProfile()->IsOffTheRecord()) {
    return std::nullopt;
  }
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  if (!tab || !tab->GetContents()) {
    return std::nullopt;
  }
  const GURL& url = tab->GetContents()->GetLastCommittedURL();
  if (!url.SchemeIsHTTPOrHTTPS() || url.host().empty()) {
    return std::nullopt;
  }
  return std::string(url.host());
}

WindowFeatures *CommandBarPageHandler::GetFeatures() const {
  WindowFeatures* features = WindowFeatures::From(browser_);
  return features && !features->swapped_away() ? features : nullptr;
}

SidebarNode *CommandBarPageHandler::GetActiveNode() const {
  WindowFeatures *features = GetFeatures();
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  if (!features || features->is_parking_window() ||
      !features->has_tab_strip_bridge() || !tab) {
    return nullptr;
  }
  return features->tab_strip_bridge().GetNode(tab);
}

bool CommandBarPageHandler::IsPinned(const SidebarNode& node) const {
  return GetFeatures()->space_model().pinned_root()->Contains(&node);
}

bool CommandBarPageHandler::IsFavorite(const SidebarNode& node) const {
  return GetFeatures()->service().space_list().favorites().Contains(&node);
}

}  // namespace compass
