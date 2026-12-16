// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/adblock/compass_shield.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/number_formatting.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "compass/browser/adblock/adblock_prefs.h"
#include "compass/browser/adblock/blocked_counter.h"
#include "compass/browser/adblock/page_activation_throttle.h"
#include "compass/browser/ui/views/bubble_look.h"
#include "compass/browser/ui/views/corner_radius.h"
#include "compass/browser/ui/views/frame/sidebar_side.h"
#include "compass/browser/ui/views/settings_window/settings_window.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/prefs/pref_service.h"
#include "components/url_formatter/url_formatter.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/color/color_id.h"
#include "ui/color/color_variant.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/button/radio_button.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/style/typography.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"

namespace compass {

namespace {

// As the site information popup's cards (page_info_look.cc).
constexpr int kBubbleWidth = 320;
constexpr int kInset = 12;
constexpr int kCardPadding = 12;
constexpr int kCardRadius = radius::kMd;
constexpr int kCardGap = 8;
constexpr int kRowGap = 6;
// How far a level's description moves up, toward its name.
constexpr int kDescriptionPull = -4;
constexpr int kTitleIconSize = 20;
// The pill's icons (sidebar_header.cc's kSiteInfoIconSize).
constexpr int kPillIconSize = 16;
constexpr int kLabelSpacing = 4;
// Past this the button says "99+"; its tooltip and the panel have the count.
constexpr int kMaxShownCount = 99;

constexpr adblock::BlockingLevel kLevels[] = {
    adblock::BlockingLevel::kStandard,
    adblock::BlockingLevel::kStrict,
    adblock::BlockingLevel::kStrictest,
    adblock::BlockingLevel::kCustom,
};

std::pair<int, int> LevelStrings(adblock::BlockingLevel level) {
  switch (level) {
    case adblock::BlockingLevel::kStandard:
      return {IDS_COMPASS_SHIELD_LEVEL_STANDARD,
              IDS_COMPASS_SHIELD_LEVEL_STANDARD_DESC};
    case adblock::BlockingLevel::kStrict:
      return {IDS_COMPASS_SHIELD_LEVEL_STRICT,
              IDS_COMPASS_SHIELD_LEVEL_STRICT_DESC};
    case adblock::BlockingLevel::kStrictest:
      return {IDS_COMPASS_SHIELD_LEVEL_STRICTEST,
              IDS_COMPASS_SHIELD_LEVEL_STRICTEST_DESC};
    case adblock::BlockingLevel::kCustom:
      return {IDS_COMPASS_SHIELD_LEVEL_CUSTOM,
              IDS_COMPASS_SHIELD_LEVEL_CUSTOM_DESC};
  }
}

std::u16string HostOf(const GURL& url) {
  return base::UTF8ToUTF16(url_formatter::StripWWW(std::string(url.host())));
}

constexpr int kLevelGroup = 1;

}  // namespace

// The panel's bubble, owned by the button (as SiteActionsBubble).
struct CompassShieldButton::Panel {
  std::unique_ptr<views::BubbleDialogDelegate> delegate;
  std::unique_ptr<views::Widget> widget;
};

// CompassShieldView ----------------------------------------------------------

CompassShieldView::CompassShieldView(BrowserWindowInterface* browser,
                                     CompassShieldButton* button)
    : browser_(browser), button_(button) {
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(kInset), kCardGap));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  // The shield, the title and the site.
  auto* header = AddChildView(std::make_unique<views::BoxLayoutView>());
  header->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
  header->SetBetweenChildSpacing(kInset);
  header->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
  header->SetInsideBorderInsets(gfx::Insets::TLBR(0, 4, 4, 4));
  header->AddChildView(std::make_unique<views::ImageView>(
      ui::ImageModel::FromVectorIcon(vector_icons::kShieldIcon,
                                     ui::kColorSysPrimary, kTitleIconSize)));
  auto* titles = header->AddChildView(std::make_unique<views::BoxLayoutView>());
  titles->SetOrientation(views::BoxLayout::Orientation::kVertical);
  titles->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStart);
  header->SetFlexForView(titles, 1);
  title_ = titles->AddChildView(std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_COMPASS_SHIELD_TITLE),
      views::style::CONTEXT_DIALOG_TITLE));
  title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  host_ = titles->AddChildView(std::make_unique<views::Label>(
      std::u16string(), views::style::CONTEXT_DIALOG_BODY_TEXT,
      views::style::STYLE_SECONDARY));
  host_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  host_->SetElideBehavior(gfx::ELIDE_HEAD);

  // The site's switch, and the count.
  auto* site = AddChildView(std::make_unique<views::BoxLayoutView>());
  site->SetOrientation(views::BoxLayout::Orientation::kVertical);
  site->SetBetweenChildSpacing(kRowGap);
  site->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
  cards_.push_back(site);
  auto* switch_row = site->AddChildView(std::make_unique<views::BoxLayoutView>());
  switch_row->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
  switch_row->SetBetweenChildSpacing(kInset);
  switch_row->SetCrossAxisAlignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  switch_label_ = switch_row->AddChildView(std::make_unique<views::Label>(
      std::u16string(), views::style::CONTEXT_DIALOG_BODY_TEXT,
      views::style::STYLE_PRIMARY));
  switch_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  switch_label_->SetMultiLine(true);
  switch_row->SetFlexForView(switch_label_, 1);
  toggle_ = switch_row->AddChildView(
      std::make_unique<views::ToggleButton>(base::BindRepeating(
          &CompassShieldView::OnToggled, base::Unretained(this))));
  status_ = site->AddChildView(std::make_unique<views::Label>(
      std::u16string(), views::style::CONTEXT_DIALOG_BODY_TEXT,
      views::style::STYLE_SECONDARY));
  status_->SetHorizontalAlignment(gfx::ALIGN_LEFT);

  // The blocking level.
  auto* level = AddChildView(std::make_unique<views::BoxLayoutView>());
  level->SetOrientation(views::BoxLayout::Orientation::kVertical);
  level->SetBetweenChildSpacing(2);
  level->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
  cards_.push_back(level);
  level_heading_ = level->AddChildView(std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_COMPASS_SHIELD_LEVEL),
      views::style::CONTEXT_DIALOG_BODY_TEXT, views::style::STYLE_SECONDARY));
  level_heading_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  level_heading_->SetProperty(views::kMarginsKey,
                              gfx::Insets::TLBR(0, 0, kRowGap, 0));
  for (adblock::BlockingLevel each : kLevels) {
    const auto [name, description] = LevelStrings(each);
    auto* radio = level->AddChildView(std::make_unique<views::RadioButton>(
        l10n_util::GetStringUTF16(name), kLevelGroup));
    // A size above its description's.
    radio->SetLabelStyle(views::style::STYLE_BODY_2_MEDIUM);
    radio->SetCallback(base::BindRepeating(&CompassShieldView::OnLevelPressed,
                                           base::Unretained(this), each));
    levels_[each] = radio;
    auto* label = level->AddChildView(std::make_unique<views::Label>(
        l10n_util::GetStringUTF16(description),
        views::style::CONTEXT_DIALOG_BODY_TEXT, views::style::STYLE_SECONDARY));
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label->SetMultiLine(true);
    level_descriptions_[each] = label;
  }
  // Custom is chosen in settings, not here.
  levels_[adblock::BlockingLevel::kCustom]->SetEnabled(false);
  level_note_ = level->AddChildView(std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_COMPASS_SHIELD_LEVEL_NOTE),
      views::style::CONTEXT_DIALOG_BODY_TEXT, views::style::STYLE_SECONDARY));
  level_note_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  level_note_->SetMultiLine(true);

  for (views::View* card : cards_) {
    card->SetBorder(views::CreateEmptyBorder(gfx::Insets(kCardPadding)));
  }

  auto* footer = AddChildView(std::make_unique<views::BoxLayoutView>());
  footer->SetMainAxisAlignment(views::BoxLayout::MainAxisAlignment::kEnd);
  settings_ = footer->AddChildView(std::make_unique<views::MdTextButton>(
      base::BindRepeating(&CompassShieldView::OnSettingsPressed,
                          base::Unretained(this)),
      l10n_util::GetStringUTF16(IDS_COMPASS_SHIELD_SETTINGS)));

  if (adblock::AdBlockService* service = adblock::AdBlockService::Get()) {
    service_observation_.Observe(service);
  }
  Update();
  UpdateLevels();
}

CompassShieldView::~CompassShieldView() = default;

void CompassShieldView::Update() {
  const std::u16string host = HostOf(button_->url());
  host_->SetText(host);
  switch_label_->SetText(
      l10n_util::GetStringFUTF16(IDS_COMPASS_SHIELD_SWITCH, host));
  toggle_->GetViewAccessibility().SetName(
      std::u16string(switch_label_->GetText()));
  const bool on = !button_->IsOffForSite();
  toggle_->SetIsOn(on);
  status_->SetText(
      on ? l10n_util::GetStringFUTF16(IDS_COMPASS_SHIELD_BLOCKED_ON_PAGE,
                                      base::FormatNumber(button_->count()))
         : l10n_util::GetStringUTF16(IDS_COMPASS_SHIELD_OFF_FOR_SITE));
  if (GetWidget()) {
    // A label that wraps differently changes the bubble's height.
    PreferredSizeChanged();
  }
}

void CompassShieldView::UpdateLevels() {
  const adblock::BlockingLevel current =
      adblock::GetBlockingLevel(g_browser_process->local_state());
  for (adblock::BlockingLevel each : kLevels) {
    levels_[each]->SetChecked(each == current);
  }
  const bool custom = current == adblock::BlockingLevel::kCustom;
  levels_[adblock::BlockingLevel::kCustom]->SetVisible(custom);
  level_descriptions_[adblock::BlockingLevel::kCustom]->SetVisible(custom);
}

void CompassShieldView::OnThemeChanged() {
  views::View::OnThemeChanged();
  const BubbleLook look =
      ComputeBubbleLook(GetColorProvider(), GetBubbleTint(browser_));
  for (views::View* card : cards_) {
    card->SetBackground(views::CreateRoundedRectBackground(
        ui::ColorVariant(look.card), kCardRadius));
  }
  for (views::Label* label : {title_.get(), switch_label_.get()}) {
    label->SetEnabledColor(look.text);
  }
  for (views::Label* label :
       {host_.get(), status_.get(), level_heading_.get(), level_note_.get()}) {
    label->SetEnabledColor(look.text_dim);
  }
  for (auto& [level, radio] : levels_) {
    radio->SetEnabledTextColors(look.text);
  }
  for (auto& [level, label] : level_descriptions_) {
    label->SetEnabledColor(look.text_dim);
    // Starts where the level's name does: past the radio's inset, circle
    // and spacing, which the theme sets.
    const views::RadioButton* radio = levels_[level];
    const int indent =
        radio->GetInsets().left() +
        radio->GetImage(views::Button::STATE_NORMAL).width() +
        radio->GetImageLabelSpacing();
    // Close under its name: the radio's own height leaves room around it.
    label->SetProperty(views::kMarginsKey,
                       gfx::Insets::TLBR(kDescriptionPull, indent, kRowGap, 0));
  }
  InvalidateLayout();
}

void CompassShieldView::OnFilterListsChanged() {
  UpdateLevels();
}

void CompassShieldView::OnToggled() {
  adblock::SetAdsAllowedOn(button_->settings_map(), button_->url(),
                           !toggle_->GetIsOn());
  // The page's requests went out with the old choice.
  if (content::WebContents* contents = button_->web_contents()) {
    contents->GetController().Reload(content::ReloadType::NORMAL,
                                     /*check_for_repost=*/true);
  }
}

void CompassShieldView::OnLevelPressed(adblock::BlockingLevel level) {
  adblock::AdBlockService* service = adblock::AdBlockService::Get();
  if (!service || level == adblock::BlockingLevel::kCustom) {
    UpdateLevels();
    return;
  }
  adblock::SetBlockingLevel(*service, level);
  UpdateLevels();
}

void CompassShieldView::OnSettingsPressed() {
  // Closes once this press is done (the panel is deleted later).
  GetWidget()->Close();
  // The ad blocker's group in Settings › Privacy.
  SettingsWindow::Show(browser_->GetProfile(), "privacy?focus=adblock");
}

BEGIN_METADATA(CompassShieldView)
END_METADATA

// CompassShieldButton --------------------------------------------------------

CompassShieldButton::CompassShieldButton(BrowserWindowInterface* browser,
                                         base::RepeatingClosure changed)
    : views::LabelButton(
          base::BindRepeating(&CompassShieldButton::TogglePanel,
                              base::Unretained(this), nullptr)),
      browser_(browser),
      changed_(std::move(changed)) {
  SetVisible(false);
  SetBorder(views::CreateEmptyBorder(0));
  SetImageLabelSpacing(kLabelSpacing);
  SetHorizontalAlignment(gfx::ALIGN_CENTER);
  SetEnabledTextColors(kColorOmniboxText);
  settings_map_ =
      HostContentSettingsMapFactory::GetForProfile(browser_->GetProfile());
  if (settings_map_) {
    settings_observation_.Observe(settings_map_.get());
  }
  local_state_registrar_.Init(g_browser_process->local_state());
  local_state_registrar_.Add(
      adblock::prefs::kEnabled,
      base::BindRepeating(&CompassShieldButton::Update,
                          base::Unretained(this)));
  Update();
}

CompassShieldButton::~CompassShieldButton() {
  ClosePanel();
}

void CompassShieldButton::SetWebContents(content::WebContents* contents) {
  if (contents != contents_.get()) {
    ClosePanel();
    contents_ = contents ? contents->GetWeakPtr()
                         : base::WeakPtr<content::WebContents>();
    count_subscription_ = {};
  }
  // The counter comes with the tab's first navigation.
  if (contents && !count_subscription_) {
    if (auto* counter = adblock::BlockedCounter::FromWebContents(contents)) {
      count_subscription_ = counter->RegisterCountChanged(base::BindRepeating(
          &CompassShieldButton::Update, base::Unretained(this)));
    }
  }
  Update();
}

void CompassShieldButton::SetHasRoom(bool has_room) {
  if (has_room == has_room_) {
    return;
  }
  has_room_ = has_room;
  Update();
}

void CompassShieldButton::SetInAddress(bool in_address) {
  if (in_address == in_address_) {
    return;
  }
  in_address_ = in_address;
  Update();
}

void CompassShieldButton::Update() {
  content::WebContents* contents = contents_.get();
  url_ = contents ? contents->GetLastCommittedURL() : GURL();
  const bool available =
      url_.SchemeIsHTTPOrHTTPS() &&
      g_browser_process->local_state()->GetBoolean(adblock::prefs::kEnabled);
  const bool show = available && has_room_ && in_address_;
  const bool off = available && adblock::AdsAllowedOn(settings_map_, url_);
  const adblock::BlockedCounter* counter =
      contents ? adblock::BlockedCounter::FromWebContents(contents) : nullptr;
  const int count = counter ? counter->count() : 0;

  std::u16string label;
  if (available && !off && count > 0) {
    label = count > kMaxShownCount
                ? base::FormatNumber(kMaxShownCount) + u"+"
                : base::FormatNumber(count);
  }
  const std::u16string tooltip =
      off ? l10n_util::GetStringUTF16(IDS_COMPASS_SHIELD_TOOLTIP_OFF)
          : l10n_util::GetStringFUTF16(IDS_COMPASS_SHIELD_TOOLTIP,
                                       base::FormatNumber(count));
  const bool changed = show != show_ || off != off_for_site_ ||
                       label != GetText() || GetVisible() != show;
  show_ = show;
  available_ = available;
  off_for_site_ = off;
  count_ = count;
  // Off for the site, the shield is dimmed and has no count.
  const ui::ColorId color =
      off ? ui::ColorId(kColorOmniboxTextDimmed) : ui::ColorId(kColorOmniboxText);
  SetImageModel(views::Button::STATE_NORMAL,
                ui::ImageModel::FromVectorIcon(vector_icons::kShieldIcon,
                                               color, kPillIconSize));
  SetText(label);
  SetTooltipText(tooltip);
  GetViewAccessibility().SetName(tooltip);
  SetVisible(show);
  if (!available) {
    ClosePanel();
  } else if (panel_view_) {
    panel_view_->Update();
  }
  if (changed && changed_) {
    changed_.Run();
  }
}

void CompassShieldButton::TogglePanel(views::View* anchor) {
  if (panel_) {
    ClosePanel();
    return;
  }
  // Site info's tile points it at site info while the button isn't in the
  // address.
  if (!anchor) {
    anchor = this;
  }
  if (!available_ || !anchor->GetWidget() ||
      (anchor == this && !show_)) {
    return;
  }
  panel_ = std::make_unique<Panel>();
  panel_->delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, GetArrowTowardPage(anchor, views::BubbleBorder::TOP_LEFT));
  views::BubbleDialogDelegate* delegate = panel_->delegate.get();
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->SetShowCloseButton(false);
  delegate->set_fixed_width(kBubbleWidth);
  delegate->set_margins(gfx::Insets());
  delegate->SetAccessibleTitle(
      l10n_util::GetStringUTF16(IDS_COMPASS_SHIELD_TITLE));
  delegate->set_highlight_button_when_shown(anchor == this);
  if (const ui::ColorProvider* provider = GetColorProvider()) {
    delegate->SetBackgroundColor(ui::ColorVariant(
        ComputeBubbleLook(provider, GetBubbleTint(browser_)).background));
  }
  auto view = std::make_unique<CompassShieldView>(browser_, this);
  panel_view_ = view.get();
  delegate->SetContentsView(std::move(view));
  panel_->widget = views::BubbleDialogDelegate::CreateBubble(
      delegate,
      base::BindOnce(
          [](base::WeakPtr<CompassShieldButton> button,
             views::Widget::ClosedReason) {
            if (button) {
              button->OnPanelClosed();
            }
          },
          weak_factory_.GetWeakPtr()));
  panel_->widget->Show();
}

void CompassShieldButton::ClosePanel() {
  if (!panel_) {
    return;
  }
  panel_view_ = nullptr;
  // Destroying the widget closes it at once (it's the client's).
  std::unique_ptr<Panel> panel = std::move(panel_);
  panel->widget.reset();
}

void CompassShieldButton::OnPanelClosed() {
  panel_view_ = nullptr;
  // Not from inside the widget's own close: delete it later.
  if (panel_) {
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(panel_));
  }
}

views::Widget* CompassShieldButton::panel_widget_for_testing() {
  return panel_ ? panel_->widget.get() : nullptr;
}

void CompassShieldButton::OnContentSettingChanged(
    const ContentSettingsPattern& primary_pattern,
    const ContentSettingsPattern& secondary_pattern,
    ContentSettingsTypeSet content_type_set) {
  if (content_type_set.Contains(ContentSettingsType::ADS)) {
    Update();
  }
}

BEGIN_METADATA(CompassShieldButton)
END_METADATA

}  // namespace compass
