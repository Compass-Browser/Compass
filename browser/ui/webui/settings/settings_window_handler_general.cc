// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The settings window's General and Profiles panes (phase 2,
// docs/design/settings-window.md): what upstream's settings handlers
// (DefaultBrowserHandler, SearchEnginesHandler, DownloadsHandler,
// FontHandler, SystemHandler, ProfileInfoHandler, ManageProfileHandler) do
// for chrome://settings, over the window's Mojo interface.

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/i18n/language_tag.h"
#include "base/i18n/tag_converters.h"
#include "base/memory/raw_ptr.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/search_engines/ui_thread_search_terms_data.h"
#include "chrome/browser/translate/chrome_translate_client.h"
#include "chrome/browser/ui/search_engines/edit_search_engine_controller.h"
#include "chrome/browser/ui/search_engines/keyword_editor_controller.h"
#include "chrome/browser/ui/select_file_policy/chrome_select_file_policy.h"
#include "chrome/browser/ui/webui/settings/settings_utils.h"
#include "chrome/common/pref_names.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "compass/browser/ui/reports/feedback_dialog.h"
#include "compass/browser/ui/reports/reports_service.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "compass/components/compass_reports/report_format.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/translate/translation_manifest.h"
#include "compass/browser/translate/translation_pack_installer.h"
#include "compass/browser/ui/new_tab/new_tab_page.h"
#include "compass/browser/ui/webui/settings/settings_window_handler.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/on_device_translation/component_manager.h"
#include "components/on_device_translation/public/language_pack.h"
#include "components/on_device_translation/public/supported_languages.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/choice_made_location.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_starter_pack_data.h"
#include "components/translate/core/browser/translate_pref_names.h"
#include "components/translate/core/browser/translate_prefs.h"
#include "content/public/browser/font_list_async.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/shell_dialogs/selected_file_info.h"
#include "url/gurl.h"

namespace compass {

namespace {

bool DefaultBrowserDisabledByPolicy() {
  const PrefService::Preference* pref =
      g_browser_process->local_state()->FindPreference(
          ::prefs::kDefaultBrowserSettingEnabled);
  return pref && pref->IsManaged() && !pref->GetValue()->GetBool();
}

}  // namespace

// Default browser -------------------------------------------------------------

void SettingsWindowHandler::OnDefaultBrowserState(
    base::OnceCallback<void(sidebar::mojom::DefaultBrowserStatePtr)> callback,
    shell_integration::DefaultWebClientState state) {
  std::move(callback).Run(sidebar::mojom::DefaultBrowserState::New(
      state == shell_integration::IS_DEFAULT,
      shell_integration::CanSetAsDefaultBrowser(),
      state == shell_integration::UNKNOWN_DEFAULT,
      DefaultBrowserDisabledByPolicy()));
}

void SettingsWindowHandler::GetDefaultBrowser(
    GetDefaultBrowserCallback callback) {
  base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
      ->StartCheckIsDefault(
          base::BindOnce(&SettingsWindowHandler::OnDefaultBrowserState,
                         weak_factory_.GetWeakPtr(), std::move(callback)));
}

void SettingsWindowHandler::SetAsDefaultBrowser() {
  CountChange();
  if (DefaultBrowserDisabledByPolicy()) {
    return;
  }
  // Tells the page the state once the system has answered.
  base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
      ->StartSetAsDefault(base::BindOnce(
          &SettingsWindowHandler::OnDefaultBrowserState,
          weak_factory_.GetWeakPtr(),
          base::BindOnce(
              [](base::WeakPtr<SettingsWindowHandler> handler,
                 sidebar::mojom::DefaultBrowserStatePtr state) {
                if (handler) {
                  handler->page_->DefaultBrowserChanged(std::move(state));
                }
              },
              weak_factory_.GetWeakPtr())));
}

// Search engines --------------------------------------------------------------

sidebar::mojom::SearchEnginesPtr
SettingsWindowHandler::DescribeSearchEngines() {
  auto result = sidebar::mojom::SearchEngines::New();
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile_);
  if (!service || !service->loaded()) {
    if (service) {
      service->Load();
    }
    return result;
  }
  const TemplateURL* default_engine = service->GetDefaultSearchProvider();
  result->managed =
      service->is_default_search_managed() ||
      (default_engine &&
       default_engine->type() == TemplateURL::NORMAL_CONTROLLED_BY_EXTENSION);
  for (TemplateURL* engine : service->GetTemplateURLs()) {
    const bool is_default = engine == default_engine;
    // The ones upstream's search settings offer: those in the default list
    // that can be the default.
    if (!is_default && (!service->ShowInDefaultList(engine) ||
                        !service->CanMakeDefault(engine))) {
      continue;
    }
    result->engines.push_back(sidebar::mojom::SearchEngine::New(
        base::NumberToString(engine->id().value()),
        base::UTF16ToUTF8(engine->short_name()), is_default));
  }
  return result;
}

void SettingsWindowHandler::GetSearchEngines(
    GetSearchEnginesCallback callback) {
  std::move(callback).Run(DescribeSearchEngines());
}

void SettingsWindowHandler::SetDefaultSearchEngine(const std::string& id) {
  CountChange();
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile_);
  int64_t engine_id = 0;
  if (!service || !base::StringToInt64(id, &engine_id)) {
    return;
  }
  TemplateURL* engine =
      service->GetTemplateURLForId(TemplateURLID::FromUnsafeValue(engine_id));
  if (!engine || !service->CanMakeDefault(engine)) {
    return;
  }
  service->SetUserSelectedDefaultSearchProvider(
      engine, search_engines::ChoiceMadeLocation::kSearchSettings);
}

// Manage search engines -------------------------------------------------------

namespace {

// Saves an add or an edit as upstream's SearchEnginesHandler does: through
// the keyword editor, with the URL EditSearchEngineController fixed up.
class SaveSearchEngineDelegate : public EditSearchEngineControllerDelegate {
 public:
  explicit SaveSearchEngineDelegate(KeywordEditorController* editor)
      : editor_(editor) {}
  ~SaveSearchEngineDelegate() override = default;

  void OnEditedKeyword(TemplateURL* template_url,
                       const std::u16string& title,
                       const std::u16string& keyword,
                       const std::string& fixed_up_url) override {
    if (template_url) {
      editor_->ModifyTemplateURL(template_url, title, keyword, fixed_up_url);
    } else {
      editor_->AddTemplateURL(title, keyword, fixed_up_url);
    }
  }

 private:
  raw_ptr<KeywordEditorController> editor_;
};

std::optional<TemplateURLID> ParseEngineId(const std::string& id) {
  int64_t value = 0;
  if (!base::StringToInt64(id, &value)) {
    return std::nullopt;
  }
  return TemplateURLID::FromUnsafeValue(value);
}

}  // namespace

KeywordEditorController* SettingsWindowHandler::GetKeywordEditor() {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile_);
  if (!service || !service->loaded()) {
    if (service) {
      service->Load();
    }
    return nullptr;
  }
  if (!keyword_editor_) {
    keyword_editor_ = std::make_unique<KeywordEditorController>(profile_);
  }
  return keyword_editor_.get();
}

void SettingsWindowHandler::GetSearchEngineDetails(
    GetSearchEngineDetailsCallback callback) {
  std::vector<sidebar::mojom::SearchEngineDetailsPtr> engines;
  KeywordEditorController* editor = GetKeywordEditor();
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile_);
  if (!editor || !service) {
    std::move(callback).Run(std::move(engines));
    return;
  }
  const TemplateURL* default_engine = service->GetDefaultSearchProvider();
  UIThreadSearchTermsData search_terms_data;
  for (TemplateURL* engine : service->GetTemplateURLs()) {
    // Not the command bar's built-in shortcuts (@tabs, @history...), nor
    // extensions' omnibox keywords.
    if (engine->starter_pack_id() !=
            template_url_starter_pack_data::StarterPackId::kNone ||
        engine->type() == TemplateURL::OMNIBOX_API_EXTENSION) {
      continue;
    }
    const bool is_default = engine == default_engine;
    std::string url =
        base::UTF16ToUTF8(engine->url_ref().DisplayURL(search_terms_data));
    // %s for the query, as the user types it.
    base::ReplaceSubstringsAfterOffset(&url, 0, "{searchTerms}", "%s");
    engines.push_back(sidebar::mojom::SearchEngineDetails::New(
        base::NumberToString(engine->id().value()),
        base::UTF16ToUTF8(engine->short_name()),
        base::UTF16ToUTF8(engine->keyword()), url, is_default,
        engine->prepopulate_id() == 0 && !is_default,
        engine->is_active() == TemplateURLData::ActiveStatus::kTrue,
        editor->CanEdit(engine), editor->CanRemove(engine),
        editor->CanMakeDefault(engine), editor->CanActivate(engine),
        editor->CanDeactivate(engine), editor->IsManaged(engine)));
  }
  std::move(callback).Run(std::move(engines));
}

void SettingsWindowHandler::SaveSearchEngine(
    const std::string& id,
    const std::string& name,
    const std::string& keyword,
    const std::string& url,
    SaveSearchEngineCallback callback) {
  KeywordEditorController* editor = GetKeywordEditor();
  if (!editor) {
    std::move(callback).Run(
        l10n_util::GetStringUTF8(IDS_COMPASS_SETTINGS_SEARCH_ENGINES_LOADING));
    return;
  }
  TemplateURL* engine = nullptr;
  if (!id.empty()) {
    std::optional<TemplateURLID> engine_id = ParseEngineId(id);
    engine = engine_id ? editor->GetTemplateURL(*engine_id) : nullptr;
    if (!engine || !editor->CanEdit(engine)) {
      std::move(callback).Run(l10n_util::GetStringUTF8(
          IDS_COMPASS_SETTINGS_SEARCH_ENGINE_NOT_EDITABLE));
      return;
    }
  }
  SaveSearchEngineDelegate delegate(editor);
  EditSearchEngineController controller(engine, &delegate, profile_);
  const std::u16string title = base::UTF8ToUTF16(name);
  const std::u16string shortcut = base::UTF8ToUTF16(keyword);
  if (!controller.IsTitleValid(title)) {
    std::move(callback).Run(
        l10n_util::GetStringUTF8(IDS_COMPASS_SETTINGS_SEARCH_ENGINE_NO_NAME));
    return;
  }
  if (!controller.IsKeywordValid(shortcut)) {
    std::move(callback).Run(l10n_util::GetStringUTF8(
        IDS_COMPASS_SETTINGS_SEARCH_ENGINE_BAD_KEYWORD));
    return;
  }
  if (!controller.IsURLValid(url)) {
    std::move(callback).Run(
        l10n_util::GetStringUTF8(IDS_COMPASS_SETTINGS_SEARCH_ENGINE_BAD_URL));
    return;
  }
  controller.AcceptAddOrEdit(title, shortcut, url);
  std::move(callback).Run(std::string());
}

void SettingsWindowHandler::RemoveSearchEngine(const std::string& id) {
  KeywordEditorController* editor = GetKeywordEditor();
  std::optional<TemplateURLID> engine_id = ParseEngineId(id);
  TemplateURL* engine =
      editor && engine_id ? editor->GetTemplateURL(*engine_id) : nullptr;
  if (engine && editor->CanRemove(engine)) {
    editor->RemoveTemplateURL(*engine_id);
  }
}

void SettingsWindowHandler::SetSearchEngineActive(const std::string& id,
                                                  bool active) {
  CountChange();
  KeywordEditorController* editor = GetKeywordEditor();
  std::optional<TemplateURLID> engine_id = ParseEngineId(id);
  TemplateURL* engine =
      editor && engine_id ? editor->GetTemplateURL(*engine_id) : nullptr;
  if (engine &&
      (active ? editor->CanActivate(engine) : editor->CanDeactivate(engine))) {
    editor->SetIsActiveTemplateURL(*engine_id, active);
  }
}

void SettingsWindowHandler::OnTemplateURLServiceChanged() {
  page_->SearchEnginesChanged(DescribeSearchEngines());
}

// Languages -------------------------------------------------------------------

void SettingsWindowHandler::GetLanguages(GetLanguagesCallback callback) {
  std::vector<::translate::TranslateLanguageInfo> infos;
  ::translate::TranslatePrefs::GetLanguageInfoList(
      g_browser_process->GetApplicationLocale(),
      profile_->GetPrefs()->GetBoolean(
          ::translate::prefs::kOfferTranslateEnabled),
      &infos);
  std::vector<sidebar::mojom::LanguageInfoPtr> catalog;
  for (const ::translate::TranslateLanguageInfo& info : infos) {
    catalog.push_back(sidebar::mojom::LanguageInfo::New(
        info.code, info.display_name, info.native_display_name,
        info.supports_translate));
  }
  std::unique_ptr<::translate::TranslatePrefs> translate_prefs =
      ChromeTranslateClient::CreateTranslatePrefs(profile_->GetPrefs());
  std::vector<sidebar::mojom::PreferredLanguagePtr> preferred;
  for (const base::i18n::LanguageTag& tag :
       translate_prefs->GetUserSelectedLanguageList()) {
    const std::string code(tag.tag_string());
    preferred.push_back(sidebar::mojom::PreferredLanguage::New(
        code, !translate_prefs->IsBlockedLanguage(code)));
  }
  std::move(callback).Run(std::move(catalog), std::move(preferred));
}

void SettingsWindowHandler::AddLanguage(const std::string& code) {
  std::optional<base::i18n::LanguageTag> tag =
      base::i18n::GetLanguageTagFromString(code);
  if (tag) {
    ChromeTranslateClient::CreateTranslatePrefs(profile_->GetPrefs())
        ->AddToLanguageList(*tag, /*force_blocked=*/false);
  }
}

void SettingsWindowHandler::RemoveLanguage(const std::string& code) {
  std::unique_ptr<::translate::TranslatePrefs> translate_prefs =
      ChromeTranslateClient::CreateTranslatePrefs(profile_->GetPrefs());
  std::optional<base::i18n::LanguageTag> tag =
      base::i18n::GetLanguageTagFromString(code);
  // Never the last one.
  if (tag && translate_prefs->GetUserSelectedLanguageList().size() > 1) {
    translate_prefs->RemoveFromLanguageList(*tag);
  }
}

void SettingsWindowHandler::MoveLanguage(const std::string& code, bool up) {
  std::unique_ptr<::translate::TranslatePrefs> translate_prefs =
      ChromeTranslateClient::CreateTranslatePrefs(profile_->GetPrefs());
  std::vector<std::string> enabled;
  for (const base::i18n::LanguageTag& tag :
       translate_prefs->GetUserSelectedLanguageList()) {
    enabled.emplace_back(tag.tag_string());
  }
  translate_prefs->RearrangeLanguage(
      code,
      up ? ::translate::TranslatePrefs::kUp : ::translate::TranslatePrefs::kDown,
      /*offset=*/1, enabled);
}

void SettingsWindowHandler::SetTranslateOffered(const std::string& code,
                                                bool offered) {
  CountChange();
  std::unique_ptr<::translate::TranslatePrefs> translate_prefs =
      ChromeTranslateClient::CreateTranslatePrefs(profile_->GetPrefs());
  if (offered) {
    translate_prefs->UnblockLanguage(code);
  } else {
    translate_prefs->BlockLanguage(code);
  }
}

// Translation languages -------------------------------------------------------

namespace {

using on_device_translation::LanguagePackKey;

std::optional<LanguagePackKey> FindPack(const std::string& code) {
  for (const auto& [key, config] :
       on_device_translation::kLanguagePackComponentConfigMap) {
    if (on_device_translation::GetPackageInstallDirName(key) == code) {
      return key;
    }
  }
  return std::nullopt;
}

}  // namespace

void SettingsWindowHandler::GetTranslationPacks(
    GetTranslationPacksCallback callback) {
  PrefService* local_state = g_browser_process->local_state();
  const bool allowed = local_state->GetBoolean(compass::translate::kModelDownloadsAllowed);
  const std::string locale = g_browser_process->GetApplicationLocale();
  std::vector<sidebar::mojom::TranslationPackPtr> packs;
  std::vector<base::FilePath> paths;
  for (LanguagePackKey key :
       on_device_translation::ComponentManager::GetInstalledLanguagePacks()) {
    const auto& config = on_device_translation::GetLanguagePackComponentConfig(key);
    const std::string language = compass::translate::ToModelLanguage(
        on_device_translation::ToLanguageCode(
            on_device_translation::NonEnglishSupportedLanguageFromLanguagePackKey(
                key)));
    packs.push_back(sidebar::mojom::TranslationPack::New(
        on_device_translation::GetPackageInstallDirName(key),
        base::UTF16ToUTF8(
            l10n_util::GetDisplayNameForLocale(language, locale, true)),
        0));
    paths.push_back(local_state->GetFilePath(
        on_device_translation::GetComponentPathPrefName(config)));
  }
  // Their sizes, off the UI thread.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](std::vector<base::FilePath> paths) {
            std::vector<int64_t> sizes;
            for (const base::FilePath& path : paths) {
              sizes.push_back(path.empty() ? 0
                                           : base::ComputeDirectorySize(path));
            }
            return sizes;
          },
          std::move(paths)),
      base::BindOnce(
          [](GetTranslationPacksCallback callback, bool allowed,
             std::vector<sidebar::mojom::TranslationPackPtr> packs,
             std::vector<int64_t> sizes) {
            for (size_t i = 0; i < packs.size(); ++i) {
              packs[i]->size_bytes = sizes[i];
            }
            std::ranges::sort(packs, {}, [](const auto& pack) {
              return pack->name;
            });
            std::move(callback).Run(allowed, std::move(packs));
          },
          std::move(callback), allowed, std::move(packs)));
}

void SettingsWindowHandler::SetTranslationDownloadsAllowed(bool allowed) {
  CountChange();
  g_browser_process->local_state()->SetBoolean(
      compass::translate::kModelDownloadsAllowed, allowed);
}

void SettingsWindowHandler::GetAnalyticsPreview(
    GetAnalyticsPreviewCallback callback) {
  std::move(callback).Run(
      reports::ToPrettyJson(ReportsService::Get().NextPing()),
      g_browser_process->local_state()->GetString(
          reports::prefs::kAnalyticsLastPing));
}

void SettingsWindowHandler::OpenFeedback() {
  // The picture the form offers is the settings window, where it was asked.
  ShowFeedbackDialogInNewestWindow(web_contents_
                                       ? web_contents_->GetTopLevelNativeWindow()
                                       : gfx::NativeWindow());
}

void SettingsWindowHandler::RemoveTranslationPack(const std::string& code) {
  // Through upstream's installer (and so Compass's), which tells the
  // service.
  if (std::optional<LanguagePackKey> key = FindPack(code)) {
    on_device_translation::ComponentManager::GetInstance()
        .UninstallTranslateKitLanguagePackComponent(*key);
  }
}

void SettingsWindowHandler::RemoveAllTranslationPacks() {
  for (LanguagePackKey key :
       on_device_translation::ComponentManager::GetInstalledLanguagePacks()) {
    on_device_translation::ComponentManager::GetInstance()
        .UninstallTranslateKitLanguagePackComponent(key);
  }
}

// Downloads -------------------------------------------------------------------

void SettingsWindowHandler::GetDownloadLocation(
    GetDownloadLocationCallback callback) {
  base::FilePath path =
      DownloadPrefs::FromBrowserContext(profile_)->DownloadPath();
  // The home folder as ~, as the system writes it.
  base::FilePath home;
  std::string text = path.AsUTF8Unsafe();
  if (base::PathService::Get(base::DIR_HOME, &home) && home.IsParent(path)) {
    base::FilePath relative;
    home.AppendRelativePath(path, &relative);
    text = "~/" + relative.AsUTF8Unsafe();
  }
  std::move(callback).Run(text);
}

void SettingsWindowHandler::ChooseDownloadLocation() {
  if (folder_dialog_ || !web_contents_) {
    return;
  }
  folder_dialog_ = ui::SelectFileDialog::Create(
      this, std::make_unique<ChromeSelectFilePolicy>(web_contents_.get()));
  ui::SelectFileDialog::FileTypeInfo info;
  info.allowed_paths = ui::SelectFileDialog::FileTypeInfo::NATIVE_PATH;
  folder_dialog_->SelectFile(
      ui::SelectFileDialog::SELECT_FOLDER,
      l10n_util::GetStringUTF16(
          IDS_COMPASS_SETTINGS_DOWNLOAD_LOCATION_DIALOG_TITLE),
      DownloadPrefs::FromBrowserContext(profile_)->DownloadPath(), &info, 0,
      base::FilePath::StringType(), web_contents_->GetTopLevelNativeWindow());
}

void SettingsWindowHandler::ChooseNewTabImage(
    ChooseNewTabImageCallback callback) {
  if (folder_dialog_ || !web_contents_) {
    std::move(callback).Run(/*failed=*/false);
    return;
  }
  pending_new_tab_image_ = std::move(callback);
  folder_dialog_ = ui::SelectFileDialog::Create(
      this, std::make_unique<ChromeSelectFilePolicy>(web_contents_.get()));
  ui::SelectFileDialog::FileTypeInfo info;
  info.allowed_paths = ui::SelectFileDialog::FileTypeInfo::NATIVE_PATH;
  info.extensions = {{FILE_PATH_LITERAL("jpg"), FILE_PATH_LITERAL("jpeg"),
                      FILE_PATH_LITERAL("png"), FILE_PATH_LITERAL("webp"),
                      FILE_PATH_LITERAL("gif"), FILE_PATH_LITERAL("avif")}};
  info.include_all_files = false;
  folder_dialog_->SelectFile(
      ui::SelectFileDialog::SELECT_OPEN_FILE,
      l10n_util::GetStringUTF16(
          IDS_COMPASS_SETTINGS_WINDOW_GENERAL_NEW_TAB_IMAGE_DIALOG_TITLE),
      base::FilePath(), &info, 1, base::FilePath::StringType(),
      web_contents_->GetTopLevelNativeWindow());
}

void SettingsWindowHandler::GetNewTabExtensions(
    GetNewTabExtensionsCallback callback) {
  std::vector<sidebar::mojom::NewTabExtensionPtr> extensions;
  for (const NewTabExtension& extension :
       compass::GetNewTabExtensions(profile_)) {
    extensions.push_back(
        sidebar::mojom::NewTabExtension::New(extension.id, extension.name));
  }
  std::move(callback).Run(std::move(extensions));
}

void SettingsWindowHandler::SetNewTabUrl(const std::string& text,
                                         SetNewTabUrlCallback callback) {
  CountChange();
  std::optional<GURL> url = FixupNewTabURL(text);
  if (!url) {
    std::move(callback).Run(std::string());
    return;
  }
  PrefService* prefs = profile_->GetPrefs();
  prefs->SetString(prefs::kNewTabURL, url->spec());
  prefs->SetInteger(prefs::kNewTabPage,
                    static_cast<int>(prefs::NewTabPage::kWebsite));
  std::move(callback).Run(url->spec());
}

namespace {

// Export Spaces' file, off the UI thread.
void WriteSpacesExport(const base::FilePath& path, std::string html) {
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](const base::FilePath& path, const std::string& html) {
            if (!base::WriteFile(path, html)) {
              LOG(ERROR) << "Export Spaces: couldn't write " << path;
            }
          },
          path, std::move(html)));
}

}  // namespace

void SettingsWindowHandler::FileSelected(const ui::SelectedFileInfo& file,
                                         int index) {
  folder_dialog_.reset();
  if (pending_new_tab_image_) {
    SetNewTabImage(profile_, file.path(),
                   base::BindOnce([](bool set) { return !set; })
                       .Then(std::move(pending_new_tab_image_)));
    return;
  }
  if (std::optional<std::string> html = std::exchange(pending_export_, {})) {
    WriteSpacesExport(file.path(), std::move(*html));
    return;
  }
  // As upstream's DownloadsHandler: downloads and Save As go there.
  PrefService* prefs = profile_->GetPrefs();
  prefs->SetFilePath(::prefs::kDownloadDefaultDirectory, file.path());
  prefs->SetFilePath(::prefs::kSaveFileDefaultDirectory, file.path());
}

void SettingsWindowHandler::FileSelectionCanceled() {
  folder_dialog_.reset();
  pending_export_.reset();
  if (pending_new_tab_image_) {
    std::move(pending_new_tab_image_).Run(/*failed=*/false);
  }
}

// Fonts and system ------------------------------------------------------------

void SettingsWindowHandler::GetFonts(GetFontsCallback callback) {
  content::GetFontListAsync(base::BindOnce(
      [](GetFontsCallback callback, base::ListValue list) {
        std::vector<std::vector<std::string>> fonts;
        for (const base::Value& font : list) {
          const base::ListValue* entry = font.GetIfList();
          if (entry && entry->size() >= 2 && (*entry)[0].is_string() &&
              (*entry)[1].is_string()) {
            fonts.push_back({(*entry)[0].GetString(), (*entry)[1].GetString()});
          }
        }
        std::move(callback).Run(std::move(fonts));
      },
      std::move(callback)));
}

void SettingsWindowHandler::ShowProxySettings() {
  if (web_contents_) {
    settings_utils::ShowNetworkProxySettings(web_contents_);
  }
}

}  // namespace compass
