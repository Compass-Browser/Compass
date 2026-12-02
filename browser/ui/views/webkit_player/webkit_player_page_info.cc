// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/webkit_player/webkit_player_page_info.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/chrome_layout_provider.h"
#include "chrome/browser/ui/views/controls/rich_controls_container_view.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/prefs/pref_service.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/view_class_properties.h"
#include "url/gurl.h"

namespace compass {

namespace {

constexpr int kIconSize = 20;

// Windows' words name Edge and PlayReady (docs/design/present-as-edge.md);
// macOS's, Safari, WebKit and FairPlay.
#if BUILDFLAG(IS_WIN)
constexpr int kTitle = IDS_COMPASS_WEBKIT_PLAYER_PAGE_INFO_TITLE_EDGE;
constexpr int kOn = IDS_COMPASS_WEBKIT_PLAYER_PAGE_INFO_ON_EDGE;
constexpr int kAuto = IDS_COMPASS_WEBKIT_PLAYER_PAGE_INFO_AUTO_EDGE;
#else
constexpr int kTitle = IDS_COMPASS_WEBKIT_PLAYER_PAGE_INFO_TITLE;
constexpr int kOn = IDS_COMPASS_WEBKIT_PLAYER_PAGE_INFO_ON;
constexpr int kAuto = IDS_COMPASS_WEBKIT_PLAYER_PAGE_INFO_AUTO;
#endif

// "Protected video with WebKit" with a switch, laid out as the popup's
// permission rows (RichControlsContainerView): icon, title over a subtitle,
// the control at the end. The site's next page presents as Safari, or stops.
class WebKitPlayerPageInfoRow : public views::View {
  METADATA_HEADER(WebKitPlayerPageInfoRow, views::View)

 public:
  WebKitPlayerPageInfoRow(PrefService* prefs, const GURL& url)
      : prefs_(prefs), url_(url) {
    // RichControlsContainerView, as the permission switches use: it measures
    // the subtitle at the width left beside the icon and the switch, so a
    // subtitle that wraps grows the popup instead of cropping its bottom.
    SetUseDefaultFillLayout(true);
    auto* row = AddChildView(std::make_unique<RichControlsContainerView>());
    row->SetIcon(ui::ImageModel::FromVectorIcon(vector_icons::kVideoLibraryIcon,
                                                ui::kColorIcon, kIconSize));
    row->SetTitle(
        l10n_util::GetStringUTF16(kTitle));
    subtitle_ = row->AddSecondaryLabel(std::u16string());

    auto toggle = std::make_unique<views::ToggleButton>(base::BindRepeating(
        &WebKitPlayerPageInfoRow::OnToggled, base::Unretained(this)));
    toggle->SetPreferredSize(gfx::Size(toggle->GetPreferredSize().width(),
                                       row->GetFirstLineHeight()));
    toggle->SetProperty(
        views::kMarginsKey,
        gfx::Insets::TLBR(0,
                          ChromeLayoutProvider::Get()->GetDistanceMetric(
                              views::DISTANCE_RELATED_LABEL_HORIZONTAL),
                          0, 0));
    toggle_ = row->AddControl(std::move(toggle));
    toggle_->GetViewAccessibility().SetName(
        l10n_util::GetStringUTF16(kTitle));
    Update();
  }

 private:
  void OnToggled() {
    webkit::SetWebKitPlayerFor(prefs_, url_, toggle_->GetIsOn());
    Update();
  }

  void Update() {
    const bool on = webkit::IsWebKitPlayerOnFor(prefs_, url_);
    toggle_->SetIsOn(on);
    int text = on ? kOn : IDS_COMPASS_WEBKIT_PLAYER_PAGE_INFO_OFF;
    // On by itself, after a Widevine failure.
    if (on && !webkit::IsBuiltInProtectedVideoSite(url_) &&
        webkit::IsWebKitPlayerAutoSite(prefs_, url_)) {
      text = kAuto;
    }
    subtitle_->SetText(l10n_util::GetStringUTF16(text));
  }

  raw_ptr<PrefService> prefs_;
  const GURL url_;
  raw_ptr<views::Label> subtitle_ = nullptr;
  raw_ptr<views::ToggleButton> toggle_ = nullptr;
};

BEGIN_METADATA(WebKitPlayerPageInfoRow)
END_METADATA

}  // namespace

void AddWebKitPlayerPageInfoRow(views::View* container,
                                content::WebContents* contents) {
  if (!container || !contents ||
      !webkit::IsWebKitPlayerOn(contents->GetBrowserContext())) {
    return;
  }
  const GURL& url = contents->GetLastCommittedURL();
  if (!webkit::CanChooseWebKitPlayerFor(url)) {
    return;
  }
  container->AddChildView(std::make_unique<WebKitPlayerPageInfoRow>(
      Profile::FromBrowserContext(contents->GetBrowserContext())->GetPrefs(),
      url));
}

}  // namespace compass
