// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_ADBLOCK_COMPASS_SHIELD_H_
#define COMPASS_BROWSER_UI_VIEWS_ADBLOCK_COMPASS_SHIELD_H_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "compass/browser/adblock/adblock_service.h"
#include "compass/browser/adblock/blocking_level.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/view.h"
#include "url/gurl.h"

class BrowserWindowInterface;

namespace content {
class WebContents;
}  // namespace content

namespace views {
class BubbleDialogDelegate;
class Label;
class MdTextButton;
class RadioButton;
class ToggleButton;
class Widget;
}  // namespace views

namespace compass {

class CompassShieldButton;

// Compass Shield's panel (docs/design/ad-blocker.md, "Compass Shield"): the
// site, the ad blocker's switch for it, what it blocked on the page, the
// blocking level, and a way to the ad blocker's settings.
class CompassShieldView : public views::View,
                          public adblock::AdBlockService::Observer {
  METADATA_HEADER(CompassShieldView, views::View)

 public:
  CompassShieldView(BrowserWindowInterface* browser,
                    CompassShieldButton* button);
  CompassShieldView(const CompassShieldView&) = delete;
  CompassShieldView& operator=(const CompassShieldView&) = delete;
  ~CompassShieldView() override;

  // From the button's state: the site, its switch and the count.
  void Update();

  views::ToggleButton* toggle_for_testing() { return toggle_; }
  views::Label* status_for_testing() { return status_; }
  views::RadioButton* level_for_testing(adblock::BlockingLevel level) {
    return levels_[level];
  }
  views::Label* level_description_for_testing(adblock::BlockingLevel level) {
    return level_descriptions_[level];
  }
  views::MdTextButton* settings_for_testing() { return settings_; }

  // views::View:
  void OnThemeChanged() override;

  // adblock::AdBlockService::Observer:
  void OnFilterListsChanged() override;

 private:
  void OnToggled();
  void OnLevelPressed(adblock::BlockingLevel level);
  void OnSettingsPressed();
  // Checks the level the lists match, and shows Custom only for it.
  void UpdateLevels();

  const raw_ptr<BrowserWindowInterface> browser_;
  const raw_ptr<CompassShieldButton> button_;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> host_ = nullptr;
  raw_ptr<views::Label> switch_label_ = nullptr;
  raw_ptr<views::ToggleButton> toggle_ = nullptr;
  raw_ptr<views::Label> status_ = nullptr;
  raw_ptr<views::Label> level_heading_ = nullptr;
  raw_ptr<views::Label> level_note_ = nullptr;
  std::map<adblock::BlockingLevel, raw_ptr<views::RadioButton>> levels_;
  std::map<adblock::BlockingLevel, raw_ptr<views::Label>> level_descriptions_;
  raw_ptr<views::MdTextButton> settings_ = nullptr;
  std::vector<raw_ptr<views::View>> cards_;
  base::ScopedObservation<adblock::AdBlockService,
                          adblock::AdBlockService::Observer>
      service_observation_{this};
  base::WeakPtrFactory<CompassShieldView> weak_factory_{this};
};

// The address pill's Compass Shield button: a shield, with what the ad
// blocker blocked on the page beside it. Shown on web pages while the ad
// blocker is on, dimmed where the user turned it off for the site. Pressed,
// it opens the panel (CompassShieldView). SidebarHeader lays it out.
class CompassShieldButton : public views::LabelButton,
                            public content_settings::Observer {
  METADATA_HEADER(CompassShieldButton, views::LabelButton)

 public:
  // `changed` runs when the button shows or hides, or its width may have
  // changed (the count).
  CompassShieldButton(BrowserWindowInterface* browser,
                      base::RepeatingClosure changed);
  CompassShieldButton(const CompassShieldButton&) = delete;
  CompassShieldButton& operator=(const CompassShieldButton&) = delete;
  ~CompassShieldButton() override;

  // The active tab, or its page changed (SidebarHeader::UpdateForActiveTab()).
  void SetWebContents(content::WebContents* contents);
  // Whether the pill has room for it: not in a narrow sidebar, where the
  // address needs the room (page info still has the site's switch).
  void SetHasRoom(bool has_room);
  // Whether the user pinned it to the address (prefs::kAddressActions);
  // unpinned, site info's tile opens its panel.
  void SetInAddress(bool in_address);

  // Whether it shows: a web page, the ad blocker on, room in the pill, and
  // pinned to the address.
  bool ShouldShow() const { return show_; }
  // Whether the page has it: a web page, the ad blocker on.
  bool IsAvailable() const { return available_; }
  // Whether the user turned the ad blocker off for the page's site.
  bool IsOffForSite() const { return off_for_site_; }
  int count() const { return count_; }
  const GURL& url() const { return url_; }
  content::WebContents* web_contents() const { return contents_.get(); }
  HostContentSettingsMap* settings_map() const { return settings_map_; }

  // Opens the panel, or closes it if it's open: pointing at |anchor|, or
  // at the button.
  void TogglePanel(views::View* anchor = nullptr);
  void ClosePanel();
  CompassShieldView* panel_for_testing() { return panel_view_; }
  views::Widget* panel_widget_for_testing();

  // content_settings::Observer:
  void OnContentSettingChanged(
      const ContentSettingsPattern& primary_pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSettingsTypeSet content_type_set) override;

 private:
  struct Panel;

  void Update();
  void OnPanelClosed();

  const raw_ptr<BrowserWindowInterface> browser_;
  const base::RepeatingClosure changed_;
  base::WeakPtr<content::WebContents> contents_;
  raw_ptr<HostContentSettingsMap> settings_map_ = nullptr;
  base::CallbackListSubscription count_subscription_;
  PrefChangeRegistrar local_state_registrar_;
  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      settings_observation_{this};
  bool show_ = false;
  bool available_ = false;
  bool has_room_ = true;
  bool in_address_ = true;
  bool off_for_site_ = false;
  int count_ = 0;
  GURL url_;
  std::unique_ptr<Panel> panel_;
  raw_ptr<CompassShieldView> panel_view_ = nullptr;
  base::WeakPtrFactory<CompassShieldButton> weak_factory_{this};
};

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_ADBLOCK_COMPASS_SHIELD_H_
