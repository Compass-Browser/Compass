// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/empty/compass_empty_ui.h"

#include <memory>
#include <utility>

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/webui/theme_source.h"
#include "chrome/common/webui_url_constants.h"
#include "components/strings/grit/components_strings.h"
#include "compass/browser/ui/webui/localized_strings/localized_strings.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/common/referrer.h"
#include "content/public/browser/url_data_source.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "compass/browser/ui/views/command_bar/command_bar.h"
#include "components/prefs/pref_service.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/new_tab/new_tab_page.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/ui/views/sidebar/sidebar_tint.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/empty_tab.h"
#include "compass/grit/compass_sidebar_resources.h"
#include "compass/grit/compass_sidebar_resources_map.h"
#include "ui/base/page_transition_types.h"
#include "ui/webui/webui_util.h"

namespace compass {

namespace {

constexpr char kStartPageImageHost[] = "compass-start-page";

// chrome://compass-start-page/<file>: the start page's picture
// (prefs::kNewTabImage), from the profile's folder. Only the current one.
class StartPageImageSource : public content::URLDataSource {
 public:
  explicit StartPageImageSource(Profile* profile)
      : profile_(profile->GetWeakPtr()) {}

  // content::URLDataSource:
  std::string GetSource() override { return kStartPageImageHost; }
  void StartDataRequest(const GURL& url,
                        const content::WebContents::Getter& wc_getter,
                        GotDataCallback callback) override {
    const base::FilePath path =
        profile_ ? GetNewTabImagePath(profile_.get()) : base::FilePath();
    const std::string requested = url.path().size() > 1
                                      ? base::UnescapeBinaryURLComponent(
                                            url.path().substr(1))
                                      : std::string();
    if (path.empty() || requested != path.BaseName().AsUTF8Unsafe()) {
      std::move(callback).Run(nullptr);
      return;
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(
            [](const base::FilePath& path)
                -> scoped_refptr<base::RefCountedMemory> {
              std::string data;
              if (!base::ReadFileToString(path, &data)) {
                return nullptr;
              }
              return base::MakeRefCounted<base::RefCountedString>(
                  std::move(data));
            },
            path),
        std::move(callback));
  }
  std::string GetMimeType(const GURL& url) override {
    const std::string extension = base::ToLowerASCII(
        base::FilePath(
            base::FilePath::FromUTF8Unsafe(url.path()).FinalExtension())
            .MaybeAsASCII());
    if (extension == ".png") {
      return "image/png";
    }
    if (extension == ".webp") {
      return "image/webp";
    }
    if (extension == ".gif") {
      return "image/gif";
    }
    if (extension == ".avif") {
      return "image/avif";
    }
    return "image/jpeg";
  }

 private:
  const base::WeakPtr<Profile> profile_;
};

}  // namespace

CompassEmptyUIConfig::CompassEmptyUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kEmptyHost) {}

CompassEmptyUI::CompassEmptyUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui) {
  Profile* profile = Profile::FromWebUI(web_ui);
  content::WebUIDataSource* source =
      content::WebUIDataSource::CreateAndAdd(profile, kEmptyHost);
  // Shares the sidebar's resource pak; only the default page differs.
  webui::SetupWebUIDataSource(source, kCompassSidebarResources,
                              IDR_COMPASS_SIDEBAR_EMPTY_HTML);
  AddSidebarPakLocalizedStrings(source);
  // A New Tab entry's title ("New Tab opens a tab").
  source->AddLocalizedString("emptyPageNewTabTitle", IDS_NEW_TAB_TITLE);
  content::URLDataSource::Add(profile, std::make_unique<ThemeSource>(profile));
  // The start page's picture (StartPageImageSource).
  content::URLDataSource::Add(profile,
                              std::make_unique<StartPageImageSource>(profile));
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ImgSrc,
      "img-src 'self' chrome://resources chrome://theme "
      "chrome://compass-start-page data:;");
}

CompassEmptyUI::~CompassEmptyUI() = default;

void CompassEmptyUI::BindInterface(
    mojo::PendingReceiver<sidebar::mojom::EmptyPageHandler> receiver) {
  receiver_.reset();
  receiver_.Bind(std::move(receiver));
}

void CompassEmptyUI::ShowCommandBar(bool clicked) {
  content::WebContents* contents = web_ui()->GetWebContents();
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  BrowserWindowInterface* browser =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (!browser || browser->GetActiveTabInterface() != tab) {
    return;
  }
  // With the toolbar shown, its address field is where the bar opens: the
  // empty pane opens nothing, as it comes into view (at startup, say) or on
  // a click. New Tab still opens it, from the command.
  if (HasToolbarInCard(BrowserView::GetBrowserViewForBrowser(browser))) {
    return;
  }
  // A New Tab entry is a tab like any other: the bar opened over it as it
  // opened (OpenStartPage()), and comes back on a click, loading what's
  // picked in place.
  const bool entry = IsEntry();
  if (entry && !clicked) {
    return;
  }
  if (CommandBar* bar = CommandBar::From(browser)) {
    if (!bar->IsShowing()) {
      bar->Show(entry ? command_bar::mojom::Mode::kCurrentEntry
                      : command_bar::mojom::Mode::kNewEntry);
    }
    return;
  }
  // A window without a command bar (a little window): upstream's new tab
  // page, with its search box, is the way to go somewhere.
  contents->GetController().LoadURL(
      GURL(chrome::kChromeUINewTabPageURL), content::Referrer(),
      ui::PAGE_TRANSITION_AUTO_TOPLEVEL, std::string());
}

void CompassEmptyUI::SetPage(
    mojo::PendingRemote<sidebar::mojom::EmptyPage> page) {
  page_.reset();
  page_.Bind(std::move(page));
  tabs::TabInterface* tab =
      tabs::TabInterface::MaybeGetFromContents(web_ui()->GetWebContents());
  if (tab) {
    // Into another window, or the first one if the page came first.
    did_insert_subscription_ = tab->RegisterDidInsert(base::BindRepeating(
        &CompassEmptyUI::ObserveWindow, base::Unretained(this)));
    will_detach_subscription_ = tab->RegisterWillDetach(base::BindRepeating(
        &CompassEmptyUI::OnTabWillDetach, base::Unretained(this)));
  }
  ObserveWindow(tab);
  PrefService* prefs = Profile::FromWebUI(web_ui())->GetPrefs();
  pref_change_registrar_.Reset();
  pref_change_registrar_.Init(prefs);
  pref_change_registrar_.Add(
      prefs::kShowToolbar,
      base::BindRepeating(&CompassEmptyUI::SendToolbarShown,
                          base::Unretained(this)));
  for (const char* pref :
       {prefs::kNewTabOpensTab, prefs::kNewTabPage, prefs::kNewTabImage}) {
    pref_change_registrar_.Add(
        pref, base::BindRepeating(&CompassEmptyUI::SendStartPage,
                                  base::Unretained(this)));
  }
  SendToolbarShown();
  SendStartPage();
}

bool CompassEmptyUI::IsEntry() {
  tabs::TabInterface* tab =
      tabs::TabInterface::MaybeGetFromContents(web_ui()->GetWebContents());
  return tab && features_ && features_->has_tab_strip_bridge() &&
         features_->tab_strip_bridge().GetNode(tab);
}

void CompassEmptyUI::SendStartPage() {
  if (!page_) {
    return;
  }
  Profile* profile = Profile::FromWebUI(web_ui());
  std::string image_url;
  if (GetNewTabPage(profile) == prefs::NewTabPage::kImage) {
    image_url = base::StrCat(
        {content::kChromeUIScheme, "://", kStartPageImageHost, "/",
         base::EscapeAllExceptUnreserved(
             GetNewTabImagePath(profile).BaseName().AsUTF8Unsafe())});
  }
  page_->SetStartPage(IsEntry(), image_url);
}

void CompassEmptyUI::SendToolbarShown() {
  if (page_) {
    page_->SetToolbarShown(Profile::FromWebUI(web_ui())->GetPrefs()->GetBoolean(
        prefs::kShowToolbar));
  }
}

void CompassEmptyUI::ObserveWindow(tabs::TabInterface* tab) {
  features_observation_.Reset();
  space_list_observation_.Reset();
  BrowserWindowInterface* browser =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  features_ = browser ? WindowFeatures::From(browser) : nullptr;
  if (features_) {
    features_observation_.Observe(features_.get());
    space_list_observation_.Observe(&features_->service().space_list());
  }
  SendTint();
  SendStartPage();
}

// Before the window (and its features) can go.
void CompassEmptyUI::OnTabWillDetach(tabs::TabInterface* tab,
                                     tabs::TabInterface::DetachReason reason) {
  features_observation_.Reset();
  space_list_observation_.Reset();
  features_ = nullptr;
}

void CompassEmptyUI::OnSpaceSwitched() {
  SendTint();
}

// The window's space can go from now on; the window empties and closes.
void CompassEmptyUI::OnSwappedAway() {
  features_observation_.Reset();
  space_list_observation_.Reset();
  features_ = nullptr;
}

void CompassEmptyUI::OnSpaceUpdated(const SpaceModel& space) {
  if (features_ && &space == &features_->space_model()) {
    SendTint();
  }
}

void CompassEmptyUI::SendTint() {
  if (!page_) {
    return;
  }
  SpaceTintLook look;
  if (features_) {
    look = GetSpaceTintLook(features_->space_model(), TintSurface::kPane);
  }
  page_->SetTint(std::vector<uint32_t>(look.stops.begin(), look.stops.end()),
                 look.grain_opacity);
}

WEB_UI_CONTROLLER_TYPE_IMPL(CompassEmptyUI)

}  // namespace compass
