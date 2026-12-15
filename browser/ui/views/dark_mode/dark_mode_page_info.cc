// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/dark_mode/dark_mode_page_info.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/chrome_layout_provider.h"
#include "chrome/browser/ui/views/controls/rich_controls_container_view.h"
#include "compass/browser/dark_mode/dark_mode.h"
#include "compass/strings/grit/compass_strings.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/view_class_properties.h"
#include "url/gurl.h"

namespace compass {

namespace {

constexpr int kIconSize = 20;

// Solar's "moon-linear" (third_party/solar, CC BY 4.0;
// docs/design/icons.md), as tools/solar_icons.py converts it: drawn here
// since no upstream icon it could replace is a moon. Round joins are
// paint_vector_icon.cc's (patch).
constexpr gfx::PathElement kMoonPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 12, 22,
    gfx::CUBIC_TO, 17.523f, 22, 22, 17.523f, 22, 12,
    gfx::CUBIC_TO, 22, 11.537f, 21.306f, 11.461f, 21.067f, 11.857f,
    gfx::CUBIC_TO, 19.929f, 13.741f, 17.861f, 15, 15.5f, 15,
    gfx::CUBIC_TO, 11.91f, 15, 9, 12.09f, 9, 8.5f,
    gfx::CUBIC_TO, 9, 6.138f, 10.259f, 4.071f, 12.143f, 2.933f,
    gfx::CUBIC_TO, 12.539f, 2.693f, 12.463f, 2, 12, 2,
    gfx::CUBIC_TO, 6.477f, 2, 2, 6.477f, 2, 12,
    gfx::CUBIC_TO, 2, 17.523f, 6.477f, 22, 12, 22,
    gfx::CLOSE,
};
constexpr gfx::VectorIconRep kMoonRep[] = {{kMoonPath}};
constexpr gfx::VectorIcon kMoonIcon(kMoonRep, 1u, "compass_dark_mode");

// "Dark mode" with a switch, laid out as the popup's permission rows
// (RichControlsContainerView), as development mode's row.
class DarkModePageInfoRow : public views::View {
  METADATA_HEADER(DarkModePageInfoRow, views::View)

 public:
  explicit DarkModePageInfoRow(content::WebContents* contents)
      : contents_(contents->GetWeakPtr()) {
    SetUseDefaultFillLayout(true);
    auto* row = AddChildView(std::make_unique<RichControlsContainerView>());
    row->SetIcon(
        ui::ImageModel::FromVectorIcon(kMoonIcon, ui::kColorIcon, kIconSize));
    row->SetTitle(
        l10n_util::GetStringUTF16(IDS_COMPASS_DARK_MODE_PAGE_INFO_TITLE));
    subtitle_ = row->AddSecondaryLabel(std::u16string());

    auto toggle = std::make_unique<views::ToggleButton>(base::BindRepeating(
        &DarkModePageInfoRow::OnToggled, base::Unretained(this)));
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
        l10n_util::GetStringUTF16(IDS_COMPASS_DARK_MODE_PAGE_INFO_TITLE));
    Update();
  }

 private:
  void OnToggled() {
    if (contents_) {
      SetDarkModeForSite(contents_.get(), toggle_->GetIsOn());
    }
    Update();
  }

  void Update() {
    const bool on = dark_mode::IsEnabledFor(contents_.get());
    toggle_->SetIsOn(on);
    subtitle_->SetText(
        l10n_util::GetStringUTF16(on ? IDS_COMPASS_DARK_MODE_PAGE_INFO_ON
                                     : IDS_COMPASS_DARK_MODE_PAGE_INFO_OFF));
  }

  base::WeakPtr<content::WebContents> contents_;
  raw_ptr<views::Label> subtitle_ = nullptr;
  raw_ptr<views::ToggleButton> toggle_ = nullptr;
};

BEGIN_METADATA(DarkModePageInfoRow)
END_METADATA

}  // namespace

void AddDarkModePageInfoRow(views::View* container,
                            content::WebContents* contents) {
  if (!container || !contents ||
      !dark_mode::CanEnable(contents->GetLastCommittedURL())) {
    return;
  }
  container->AddChildView(std::make_unique<DarkModePageInfoRow>(contents));
}

void SetDarkModeForSite(content::WebContents* contents, bool enabled) {
  if (!contents) {
    return;
  }
  Profile* profile =
      Profile::FromBrowserContext(contents->GetBrowserContext());
  dark_mode::SetEnabledFor(profile->GetPrefs(),
                           contents->GetLastCommittedURL(), enabled);
  // Every page of the profile asks again (ChromeContentBrowserClient::
  // OverrideWebPreferences()); only the site's change.
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetProfile() != profile) {
          return true;
        }
        TabStripModel* strip = browser->GetTabStripModel();
        for (int i = 0; strip && i < strip->count(); ++i) {
          strip->GetWebContentsAt(i)->OnWebPreferencesChanged();
        }
        return true;
      });
  contents->OnWebPreferencesChanged();
}

}  // namespace compass
