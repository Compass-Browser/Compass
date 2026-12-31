// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/reports/reports_service.h"
#include "compass/browser/ui/views/little_window/little_window.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/uuid.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/command_observer.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/startup/startup_tab.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/themed_background.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/toolbar/back_forward_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/common/webui_url_constants.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/link_rules.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/ui/views/sidebar/compass_sidebar_view.h"
#include "compass/browser/ui/views/sidebar/sidebar_tint.h"
#include "compass/browser/ui/views/sidebar/space_icon_image.h"
#include "compass/browser/window_sync/leave_page.h"
#include "compass/browser/window_sync/link_routing.h"
#include "compass/browser/window_sync/move_entry_to_profile.h"
#include "compass/browser/window_sync/move_tab.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/startup_space.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/prefs/pref_service.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/base_window.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_WIN)
#include <windows.h>

#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/display/win/screen_win.h"
#endif

#if BUILDFLAG(IS_MAC)
#include "compass/browser/ui/views/little_window/little_window_mac.h"
#endif

namespace compass {

#if !BUILDFLAG(IS_MAC)
struct OpenerWindow {
  gfx::Rect bounds;
  int number = 0;
  int pid = 0;
};
std::optional<OpenerWindow> FindOpenerWindow() {
  return std::nullopt;
}
void KeepOtherWindowsBehind(views::Widget* little,
                            const OpenerWindow& opener) {}
void ReturnToOpenerOnClose(views::Widget* little, const OpenerWindow& opener) {
}
#endif

gfx::Rect FitLittleWindowBounds(const gfx::Rect& bounds,
                                const gfx::Rect& from,
                                const gfx::Rect& to) {
  gfx::Rect fitted = bounds + (to.origin() - from.origin());
  fitted.AdjustToFit(to);
  return fitted;
}

namespace {

// The bar: the traffic lights, back, the address and "Open in", centered on
// one row at the top of the frame.
constexpr int kBarHeight = 40;
#if BUILDFLAG(IS_MAC)
// Room for the traffic lights before the bar's controls.
constexpr int kTrafficLightsWidth = 78;
#endif

bool g_creating_little_window = false;

// Somewhat larger than Arc's Little Arc.
constexpr gfx::Size kWindowSize(900, 940);
// "Open in <space>", the shape of the sidebar header's URL pill.
constexpr int kPillHeight = 28;
constexpr int kPillHorizontalPadding = 12;

bool IsLittleWindowURL(const GURL& url) {
  return url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile();
}

// The size of a new little window on |display|: at most 90% of its work area.
gfx::Size GetNewWindowSize(const display::Display& display) {
  const gfx::Rect work_area = display.work_area();
  gfx::Size size = kWindowSize;
  size.SetToMin(gfx::Size(work_area.width() * 9 / 10,
                          work_area.height() * 9 / 10));
  return size;
}

// Where the user left the last little window (prefs::kLittleWindowBounds), if
// they want the next one there.
std::optional<gfx::Rect> GetSavedBounds(const PrefService& prefs) {
  if (!prefs.GetBoolean(prefs::kLittleWindowRememberBounds)) {
    return std::nullopt;
  }
  const base::DictValue& saved = prefs.GetDict(prefs::kLittleWindowBounds);
  const gfx::Rect bounds(
      saved.FindInt("x").value_or(0), saved.FindInt("y").value_or(0),
      saved.FindInt("width").value_or(0), saved.FindInt("height").value_or(0));
  if (bounds.IsEmpty()) {
    return std::nullopt;
  }
  return bounds;
}

// On the display of |near_bounds| (the window the link came from, or the one
// Cmd+Option+N was typed in), else the pointer's: as |saved|, where the last
// one was left, if there's one, else centered.
gfx::Rect GetNewWindowBounds(const std::optional<gfx::Rect>& near_bounds,
                             const std::optional<gfx::Rect>& saved) {
  display::Screen* screen = display::Screen::Get();
  const display::Display display =
      near_bounds
          ? screen->GetDisplayMatching(*near_bounds)
          : screen->GetDisplayNearestPoint(screen->GetCursorScreenPoint());
  const gfx::Rect work_area = display.work_area();
  if (saved) {
    return FitLittleWindowBounds(
        *saved, screen->GetDisplayMatching(*saved).work_area(), work_area);
  }
  const gfx::Size size = GetNewWindowSize(display);
  gfx::Rect bounds(size);
  bounds.set_origin(work_area.CenterPoint() -
                    gfx::Vector2d(size.width() / 2, size.height() / 2));
  return bounds;
}

// Centered on |point|'s display: for a tab dragged out, whatever the user
// chose for links.
gfx::Rect GetNewWindowBoundsAt(const gfx::Point& point) {
  return GetNewWindowBounds(gfx::Rect(point, gfx::Size(1, 1)),
                            /*saved=*/std::nullopt);
}

// Saves where the user moves or resizes a little window, for the next one.
// Deletes itself with the window.
class BoundsSaver : public views::WidgetObserver {
 public:
  BoundsSaver(views::Widget* widget, PrefService* prefs)
      : prefs_(prefs), opened_at_(widget->GetWindowBoundsInScreen()) {
    observation_.Observe(widget);
  }

  // views::WidgetObserver:
  void OnWidgetVisibilityChanged(views::Widget* widget, bool visible) override {
    if (visible) {
      opened_at_ = widget->GetWindowBoundsInScreen();
    }
  }
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& bounds) override {
    // Only the user's: not where it opened, which may be the saved bounds
    // made to fit this display, nor the system's (maximized, minimized).
    if (!widget->IsVisible() || widget->IsMaximized() ||
        widget->IsMinimized() || widget->IsFullscreen() ||
        bounds == opened_at_ || bounds.IsEmpty() ||
        !prefs_->GetBoolean(prefs::kLittleWindowRememberBounds)) {
      return;
    }
    opened_at_ = gfx::Rect();
    prefs_->SetDict(prefs::kLittleWindowBounds,
                    base::DictValue()
                        .Set("x", bounds.x())
                        .Set("y", bounds.y())
                        .Set("width", bounds.width())
                        .Set("height", bounds.height()));
  }
  void OnWidgetDestroying(views::Widget* widget) override { delete this; }

 private:
  const raw_ptr<PrefService> prefs_;
  gfx::Rect opened_at_;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
};

// The spaces to open |browser|'s page in, in the switcher's order: its
// profile's first, then the other listed profiles' that can show the page,
// each profile's together.
std::vector<SpaceDirectory::Entry> GetSpacesToOpenIn(
    BrowserWindowInterface* browser) {
  Profile* own = browser->GetProfile();
  content::WebContents* page =
      browser->GetTabStripModel()->GetActiveWebContents();
  const std::vector<SpaceDirectory::Entry> all = GetSwitchableSpaces(browser);
  std::vector<Profile*> profiles = {own};
  for (const SpaceDirectory::Entry& entry : all) {
    if (page && !std::ranges::contains(profiles, entry.profile.get()) &&
        CanReopenInProfile(page->GetVisibleURL(), entry.profile)) {
      profiles.push_back(entry.profile);
    }
  }
  std::vector<SpaceDirectory::Entry> spaces;
  for (Profile* profile : profiles) {
    std::ranges::copy_if(all, std::back_inserter(spaces),
                         [&](const SpaceDirectory::Entry& entry) {
                           return entry.profile == profile;
                         });
  }
  return spaces;
}

// A space's name, or "Space <n>" for one without a name, as the switcher.
std::u16string GetSpaceName(const SpaceModel& space, size_t index) {
  return space.name().empty()
             ? l10n_util::GetStringFUTF16(IDS_COMPASS_UNNAMED_SPACE,
                                          base::NumberToString16(index + 1))
             : space.name();
}

// The space "Open in" goes to: the last active window's.
const SpaceModel* GetTargetSpace(Profile* profile) {
  BrowserWindowInterface* target = FindLastActiveWindow(profile);
  WindowFeatures* features = target ? WindowFeatures::From(target) : nullptr;
  return features ? &features->space_model() : nullptr;
}

// The frame around the page, in the target space's color, as the main
// window's (SidebarTint): the browser view's first child, which covers the
// whole window (no native title bar), with the window's theme seeded from
// the same color.
class LittleWindowFrame : public views::View, public views::ViewObserver {
  METADATA_HEADER(LittleWindowFrame, views::View)

 public:
  explicit LittleWindowFrame(BrowserView* browser_view)
      : browser_view_(browser_view) {
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    SetCanProcessEventsWithinSubtree(false);
    GetViewAccessibility().SetIsIgnored(true);
    observation_.Observe(browser_view);
  }
  LittleWindowFrame(const LittleWindowFrame&) = delete;
  LittleWindowFrame& operator=(const LittleWindowFrame&) = delete;
  ~LittleWindowFrame() override = default;

  void SetSpaceColor(std::optional<SpaceColor> color) {
    const SkColor tint =
        color ? GetSpaceFrameTint(*color) : SK_ColorTRANSPARENT;
    if (tint != tint_) {
      tint_ = tint;
      SchedulePaint();
    }
    views::Widget* widget = GetWidget();
    if (!widget) {
      return;
    }
    // Off the record keeps its grey; an extension theme paints its own.
    Profile* profile = browser_view_->browser()->GetProfile();
    const ThemeService* theme_service =
        ThemeServiceFactory::GetForProfile(profile);
    const bool keep_theme =
        profile->IsOffTheRecord() ||
        (theme_service && theme_service->UsingExtensionTheme());
    widget->SetUserColorOverride(keep_theme || !color ? std::nullopt
                                                      : GetSpaceTint(*color));
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    ThemedBackground::PaintBackground(canvas, this, browser_view_,
                                      ThemedBackground::kFrameTheme);
    if (SkColorGetA(tint_)) {
      canvas->FillRect(GetLocalBounds(), tint_);
    }
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    SetBoundsRect(observed_view->GetLocalBounds());
  }

 private:
  const raw_ptr<BrowserView> browser_view_;
  SkColor tint_ = SK_ColorTRANSPARENT;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
};

BEGIN_METADATA(LittleWindowFrame)
END_METADATA

// Back, enabled when the page can go back. No forward, as in Arc.
class LittleBackButton : public BackForwardButton, public CommandObserver {
  METADATA_HEADER(LittleBackButton, BackForwardButton)

 public:
  explicit LittleBackButton(BrowserWindowInterface* browser)
      : BackForwardButton(
            BackForwardButton::Direction::kBack,
            base::BindRepeating(
                [](BrowserWindowInterface* browser, const ui::Event& event) {
                  chrome::ExecuteCommand(browser, IDC_BACK);
                },
                browser),
            browser),
        browser_(browser) {
    chrome::AddCommandObserver(browser_, IDC_BACK, this);
    SetEnabled(chrome::IsCommandEnabled(browser_, IDC_BACK));
  }
  LittleBackButton(const LittleBackButton&) = delete;
  LittleBackButton& operator=(const LittleBackButton&) = delete;
  ~LittleBackButton() override {
    chrome::RemoveCommandObserver(browser_, IDC_BACK, this);
  }

  // CommandObserver:
  void EnabledStateChangedForCommand(int id, bool enabled) override {
    SetEnabled(enabled);
  }

 private:
  const raw_ptr<BrowserWindowInterface> browser_;
};

BEGIN_METADATA(LittleBackButton)
END_METADATA

// "Open in <space>", a pill at the end of the toolbar. Marks the window as a
// little one (LittleWindowButton::From()) for as long as the toolbar lives,
// and keeps the frame on the target space's color.
class LittleWindowButton : public views::LabelButton,
                           public views::WidgetObserver {
  METADATA_HEADER(LittleWindowButton, views::LabelButton)

 public:
  DECLARE_USER_DATA(LittleWindowButton);

  LittleWindowButton(BrowserWindowInterface* browser, LittleWindowFrame* frame)
      : views::LabelButton(base::BindRepeating(
            [](BrowserWindowInterface* browser, const ui::Event& event) {
              OpenLittleWindowInSpace(browser);
            },
            browser)),
        browser_(browser),
        frame_(frame),
        scoped_data_holder_(browser->GetUnownedUserDataHost(), *this) {
    SetHorizontalAlignment(gfx::ALIGN_CENTER);
    UpdateBackground();
    SetEnabledTextColors(kColorOmniboxText);
    SetBorder(views::CreateEmptyBorder(
        gfx::Insets::VH(0, kPillHorizontalPadding)));
    SetMinSize(gfx::Size(0, kPillHeight));
    SetTooltipText(l10n_util::GetStringUTF16(
#if BUILDFLAG(IS_MAC)
        IDS_COMPASS_LITTLE_WINDOW_MOVE_TO_TAB_MAC
#else
        IDS_COMPASS_LITTLE_WINDOW_MOVE_TO_TAB
#endif
        ));
    Update();
  }
  LittleWindowButton(const LittleWindowButton&) = delete;
  LittleWindowButton& operator=(const LittleWindowButton&) = delete;
  ~LittleWindowButton() override = default;

  static LittleWindowButton* From(BrowserWindowInterface* browser) {
    return Get(browser->GetUnownedUserDataHost());
  }

  // The target space can change while the window is open.
  void Update() {
    const SpaceModel* space = GetTargetSpace(browser_->GetProfile());
    const std::u16string name = space ? space->name() : std::u16string();
    SetText(name.empty() ? l10n_util::GetStringUTF16(
                               IDS_COMPASS_LITTLE_WINDOW_OPEN_IN_COMPASS)
                         : l10n_util::GetStringFUTF16(
                               IDS_COMPASS_LITTLE_WINDOW_OPEN_IN_SPACE, name));
    if (auto* frame = static_cast<LittleWindowFrame*>(frame_.view())) {
      frame->SetSpaceColor(space ? std::optional(space->color())
                                 : std::nullopt);
    }
  }

  // views::LabelButton:
  void StateChanged(ButtonState old_state) override {
    views::LabelButton::StateChanged(old_state);
    UpdateBackground();
  }
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    gfx::Size size = views::LabelButton::CalculatePreferredSize(available_size);
    size.set_height(kPillHeight);
    return size;
  }
  void AddedToWidget() override {
    widget_observation_.Observe(GetWidget());
    Update();
  }
  void RemovedFromWidget() override { widget_observation_.Reset(); }

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    if (active) {
      Update();
    }
  }

 private:
  // The location bar's colors: lighter while hovered or pressed.
  void UpdateBackground() {
    const bool hovered =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    SetBackground(views::CreateRoundedRectBackground(
        hovered ? kColorLocationBarBackgroundHovered
                : kColorLocationBarBackground,
        kPillHeight / 2.f));
  }

  const raw_ptr<BrowserWindowInterface> browser_;
  views::ViewTracker frame_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  ui::ScopedUnownedUserData<LittleWindowButton> scoped_data_holder_;
};

DEFINE_USER_DATA(LittleWindowButton);

BEGIN_METADATA(LittleWindowButton)
END_METADATA

// Beside "Open in": a menu of the switcher's spaces, to open the page in
// another one than the last active window's. Another profile's are under its
// name; the page loads again there. Hidden while there's only one.
class LittleSpaceMenuButton : public views::ImageButton,
                              public ui::SimpleMenuModel::Delegate,
                              public views::WidgetObserver {
  METADATA_HEADER(LittleSpaceMenuButton, views::ImageButton)

 public:
  explicit LittleSpaceMenuButton(BrowserWindowInterface* browser)
      : views::ImageButton(
            base::BindRepeating(&LittleSpaceMenuButton::ShowMenu,
                                base::Unretained(this))),
        browser_(browser) {
    views::ConfigureVectorImageButton(this);
    views::SetImageFromVectorIconWithColor(
        this, vector_icons::kKeyboardArrowDownIcon, kMenuIconSize,
        views::IconColors(kColorOmniboxText, kColorOmniboxText));
    SetBackground(views::CreateRoundedRectBackground(
        kColorLocationBarBackground, kPillHeight / 2.f));
    SetPreferredSize(gfx::Size(kPillHeight, kPillHeight));
    SetTooltipText(l10n_util::GetStringUTF16(
        IDS_COMPASS_LITTLE_WINDOW_OPEN_IN_ANOTHER_SPACE));
    GetViewAccessibility().SetName(l10n_util::GetStringUTF16(
        IDS_COMPASS_LITTLE_WINDOW_OPEN_IN_ANOTHER_SPACE));
    Update();
  }
  LittleSpaceMenuButton(const LittleSpaceMenuButton&) = delete;
  LittleSpaceMenuButton& operator=(const LittleSpaceMenuButton&) = delete;
  ~LittleSpaceMenuButton() override = default;

  // Shown with more than one space to pick, or a site to make a rule for.
  void Update() {
    SetVisible(GetSpacesToOpenIn(browser_).size() > 1 || GetRuleDomain());
  }

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdChecked(int command_id) const override {
    if (command_id >= kAlwaysOpenCommand) {
      // The space the site's rule already names.
      const size_t index = command_id - kAlwaysOpenCommand;
      const SpaceDirectory::Entry ruled =
          rule_domain_.empty()
              ? SpaceDirectory::Entry()
              : FindLinkRuleSpace(browser_->GetProfile(), rule_domain_);
      return ruled.space && index < space_ids_.size() &&
             ruled.space->id() == space_ids_[index];
    }
    const SpaceModel* target = GetTargetSpace(browser_->GetProfile());
    return target && command_id >= 0 &&
           static_cast<size_t>(command_id) < space_ids_.size() &&
           target->id() == space_ids_[command_id];
  }
  void ExecuteCommand(int command_id, int event_flags) override {
    const bool always = command_id >= kAlwaysOpenCommand;
    const size_t index = always ? command_id - kAlwaysOpenCommand
                                : static_cast<size_t>(command_id);
    if (command_id < 0 || index >= space_ids_.size()) {
      return;
    }
    // "Always Open <domain> in <space>": a link rule
    // (docs/design/link-routing.md), then the page moves there too.
    if (always && !rule_domain_.empty()) {
      SetLinkRule(browser_->GetProfile(), rule_domain_,
                  FindSwitchableSpace(browser_, space_ids_[index]));
    }
    // After the menu: the window closes.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&LittleSpaceMenuButton::OpenIn,
                       weak_factory_.GetWeakPtr(), space_ids_[index]));
  }

  // The menu for the page and the spaces as they are now, or null if there's
  // no space to list.
  ui::SimpleMenuModel* BuildMenu() {
    const std::vector<SpaceDirectory::Entry> spaces =
        GetSpacesToOpenIn(browser_);
    if (spaces.empty()) {
      return nullptr;
    }
    model_ = std::make_unique<ui::SimpleMenuModel>(this);
    always_model_ = std::make_unique<ui::SimpleMenuModel>(this);
    space_ids_.clear();
    rule_domain_ = GetRuleDomain().value_or(std::string());
    // Under their profiles' names, if there's more than one.
    const bool several_profiles =
        spaces.front().profile != spaces.back().profile;
    // A space without a name goes by its place in the switcher.
    const std::vector<SpaceDirectory::Entry> switcher =
        GetSwitchableSpaces(browser_);
    const Profile* group = nullptr;
    for (size_t i = 0; i < spaces.size(); ++i) {
      const SpaceModel& space = *spaces[i].space;
      const std::u16string space_name = GetSpaceName(
          space, std::ranges::find(switcher, spaces[i].space,
                                   &SpaceDirectory::Entry::space) -
                     switcher.begin());
      if (several_profiles && spaces[i].profile != group) {
        group = spaces[i].profile;
        const std::u16string name = SpaceDirectory::GetProfileName(group);
        model_->AddTitle(name);
        always_model_->AddTitle(name);
      }
      space_ids_.push_back(space.id());
      model_->AddCheckItem(static_cast<int>(i), space_name);
      always_model_->AddCheckItem(kAlwaysOpenCommand + static_cast<int>(i),
                                  space_name);
      // Its icon, as the switcher shows it (docs/design/spaces.md).
      ui::ImageModel icon = GetSpaceIconImage(space.icon(), kSpaceIconSize);
      if (!icon.IsEmpty()) {
        model_->SetIcon(model_->GetItemCount() - 1, icon);
        always_model_->SetIcon(always_model_->GetItemCount() - 1, icon);
      }
    }
    if (!rule_domain_.empty()) {
      model_->AddSeparator(ui::NORMAL_SEPARATOR);
      model_->AddSubMenu(
          kAlwaysOpenSubmenuCommand,
          l10n_util::GetStringFUTF16(IDS_COMPASS_LITTLE_WINDOW_ALWAYS_OPEN_IN,
                                     base::UTF8ToUTF16(rule_domain_)),
          always_model_.get());
    }
    return model_.get();
  }

  // views::View:
  void AddedToWidget() override {
    widget_observation_.Observe(GetWidget());
    Update();
  }
  void RemovedFromWidget() override { widget_observation_.Reset(); }

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    if (active) {
      Update();
    }
  }

 private:
  static constexpr int kMenuIconSize = 16;
  static constexpr int kSpaceIconSize = 16;
  // "Always Open <domain> in"'s items: this plus the space's index.
  static constexpr int kAlwaysOpenCommand = 1000;
  static constexpr int kAlwaysOpenSubmenuCommand = 999;

  // The domain a rule for the page would name, if it can have one: not off
  // the record (rules are the profile's), and a web page with a domain.
  std::optional<std::string> GetRuleDomain() const {
    content::WebContents* page =
        browser_->GetTabStripModel()->GetActiveWebContents();
    if (!page || browser_->GetProfile()->IsOffTheRecord()) {
      return std::nullopt;
    }
    return NormalizeLinkRuleDomain(page->GetVisibleURL().spec());
  }

  void ShowMenu() {
    if (!BuildMenu()) {
      return;
    }
    runner_ = std::make_unique<views::MenuRunner>(
        model_.get(), views::MenuRunner::HAS_MNEMONICS);
    runner_->RunMenuAt(GetWidget(), /*button_controller=*/nullptr,
                       GetBoundsInScreen(),
                       views::MenuAnchorPosition::kTopRight,
                       ui::mojom::MenuSourceType::kMouse);
  }

  void OpenIn(const base::Uuid& space_id) {
    const SpaceDirectory::Entry entry = FindSwitchableSpace(browser_, space_id);
    if (entry.space) {
      OpenLittleWindowInSpace(browser_, entry.space, entry.profile);
    }
  }

  const raw_ptr<BrowserWindowInterface> browser_;
  std::unique_ptr<ui::SimpleMenuModel> model_;
  // "Always Open <domain> in", a submenu of |model_|.
  std::unique_ptr<ui::SimpleMenuModel> always_model_;
  std::unique_ptr<views::MenuRunner> runner_;
  // The menu's spaces, by command id.
  std::vector<base::Uuid> space_ids_;
  // The page's domain when the menu opened; empty if it can't have a rule.
  std::string rule_domain_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::WeakPtrFactory<LittleSpaceMenuButton> weak_factory_{this};
};

BEGIN_METADATA(LittleSpaceMenuButton)
END_METADATA

// Gives the popup the frame: its color behind everything, the toolbar on it
// with the back button first and "Open in <space>" last (a horizontal
// FlexLayout in location mode), and the page as a rounded card
// (GetPopupContentFrameInsets()).
void Decorate(BrowserWindowInterface* browser) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  ToolbarView* toolbar = browser_view ? browser_view->toolbar() : nullptr;
  if (!toolbar) {
    return;
  }
  auto* frame = browser_view->AddChildViewAt(
      std::make_unique<LittleWindowFrame>(browser_view), 0);
  frame->SetBoundsRect(browser_view->GetLocalBounds());

  toolbar->SetBackground(nullptr);
  toolbar->SetPreferredSize(gfx::Size(0, kBarHeight));
  toolbar->AddChildViewAt(std::make_unique<LittleBackButton>(browser), 0);
#if BUILDFLAG(IS_MAC)
  // The traffic lights sit on the bar's row, at its start.
  auto traffic_lights = std::make_unique<views::View>();
  traffic_lights->SetPreferredSize(gfx::Size(kTrafficLightsWidth, 1));
  traffic_lights->SetCanProcessEventsWithinSubtree(false);
  toolbar->AddChildViewAt(std::move(traffic_lights), 0);
#endif
  auto open = std::make_unique<LittleWindowButton>(browser, frame);
  open->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 6, 0, 4));
  toolbar->AddChildView(std::move(open));
  auto spaces = std::make_unique<LittleSpaceMenuButton>(browser);
  spaces->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 8));
  toolbar->AddChildView(std::move(spaces));

  browser_view->multi_contents_view()->SetBackgroundRadii(
      gfx::RoundedCornersF(GetContentCornerRadius(browser_view)));
  browser_view->InvalidateLayout();
}

}  // namespace

gfx::Insets GetPopupContentFrameInsets(const views::View* view) {
  // Only read from.
  auto* browser_view =
      views::AsViewClass<BrowserView>(const_cast<views::View*>(view));
  if (!browser_view || !IsLittleWindow(browser_view->browser())) {
    return gfx::Insets();
  }
  const int inset = GetContentFrameInset(browser_view);
  return gfx::Insets::TLBR(0, inset, inset, inset);
}

bool CanOpenInLittleWindows(const std::vector<StartupTab>& tabs) {
  return !tabs.empty() &&
         std::ranges::all_of(tabs, [](const StartupTab& tab) {
           return IsLittleWindowURL(tab.url);
         });
}

bool OpenInLittleWindows(const std::vector<StartupTab>& tabs,
                         Profile* profile) {
  if (!profile || !CanOpenInLittleWindows(tabs)) {
    return false;
  }
  std::vector<GURL> urls;
  for (const StartupTab& tab : tabs) {
    urls.push_back(tab.url);
  }
  // The rules come with the spaces' files: until those are in (a cold start),
  // the links wait for them.
  RunWhenLinkRulesKnown(
      profile, urls,
      base::BindOnce(
          [](base::WeakPtr<Profile> profile, std::vector<GURL> urls) {
            if (profile) {
              for (const GURL& url : urls) {
                OpenLinkFromAnotherApp(profile.get(), url);
              }
            }
          },
          profile->GetWeakPtr(), urls));
  return true;
}

BrowserWindowInterface* OpenLinkFromAnotherApp(Profile* profile,
                                               const GURL& url) {
  // Never off the record: that has no rules, and an incognito window is never
  // a target.
  if (const SpaceDirectory::Entry entry = FindRoutedSpace(profile, url);
      entry.space) {
    if (BrowserWindowInterface* routed =
            OpenLinkInSpace(entry.profile, url, *entry.space)) {
      return routed;
    }
  }
  return OpenLittleWindow(profile, url);
}

namespace {

// The window to open something in |space| (one of |profile|'s spaces): the
// last active one showing it, else the last active one switched to it, else
// a new one showing it. Null if none could be made. Never off the record:
// FindLastActiveWindow() takes |profile|'s own windows only.
BrowserWindowInterface* GetWindowForSpace(Profile* profile, SpaceModel* space) {
  BrowserWindowInterface* target =
      space ? FindLastActiveWindowShowing(profile, *space) : nullptr;
  if (!target) {
    target = FindLastActiveWindow(profile);
  }
  if (!target) {
    target = CreateBrowserWindow(
        BrowserWindowCreateParams(profile, /*from_user_gesture=*/true));
    if (!target) {
      return nullptr;
    }
  }
  // Not showing |space|: the window switches to it.
  WindowFeatures* features = WindowFeatures::From(target);
  if (space && features && &features->space_model() != space) {
    target = SwitchWindowToSpace(target, profile, *space);
  }
  return target;
}

}  // namespace

BrowserWindowInterface* OpenLinkInSpace(Profile* profile,
                                        const GURL& url,
                                        SpaceModel& space) {
  if (profile->IsOffTheRecord()) {
    return nullptr;
  }
  KeepSpaceAtStartup();
  BrowserWindowInterface* target =
      FindLastActiveWindowShowing(profile, space);
  if (!target) {
    // The window used last switches to it, whichever profile it's in.
    BrowserWindowInterface* last = FindLastActiveWindowFor(profile);
    if (last && last->GetProfile() != profile) {
      // Before the switch: the window that comes in takes the native window,
      // and must not show on its own.
      last->GetWindow()->Show();
      last->GetWindow()->Activate();
      target = SwitchWindowToSpace(last, profile, space);
      if (target) {
        NavigateParams navigate(target, url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
        navigate.disposition = WindowOpenDisposition::kNewForegroundTab;
        navigate.window_action = NavigateParams::WindowAction::kNoAction;
        Navigate(&navigate);
        return target;
      }
    }
    target = GetWindowForSpace(profile, &space);
  }
  if (!target) {
    return nullptr;
  }
  // A new tab, which the strip's bridge makes a Today entry of the space.
  NavigateParams navigate(target, url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  navigate.disposition = WindowOpenDisposition::kNewForegroundTab;
  navigate.window_action = NavigateParams::WindowAction::kShowWindow;
  Navigate(&navigate);
  target->GetWindow()->Show();
  target->GetWindow()->Activate();
  return target;
}

namespace {

// An empty little window at |bounds|, not shown yet.
BrowserWindowInterface* CreateEmptyLittleWindow(Profile* profile,
                                                const gfx::Rect& bounds) {
  CountFeatureUse(reports::kFeatureLittleWindowOpens);
  BrowserWindowCreateParams params(BrowserWindowInterface::TYPE_POPUP, profile,
                                   /*from_user_gesture=*/true);
  params.initial_bounds = bounds;
  // A little window is for now: it isn't restored, and opening one isn't the
  // start of a session.
  params.omit_from_session_restore = true;
  params.should_trigger_session_restore = false;
  BrowserWindowInterface* browser;
  {
    base::AutoReset<bool> creating(&g_creating_little_window, true);
    base::AutoReset<bool> outside_sidebar = CreatingWindowOutsideSidebar();
    browser = CreateBrowserWindow(std::move(params));
  }
  if (browser) {
    Decorate(browser);
    // Over a full-screen window's Space (another app's, or Compass's), as
    // picture-in-picture: macOS shows it there instead of switching to a
    // desktop. It can't go full screen itself.
    BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser);
    if (view && view->GetWidget()) {
      view->GetWidget()->SetCanAppearInExistingFullscreenSpaces(true);
      new BoundsSaver(view->GetWidget(), profile->GetPrefs());
    }
  }
  return browser;
}

// A little window on |url|, on |near_bounds|'s display (else the pointer's;
// GetNewWindowBounds()). Over |opener|, another app's window, if there's one.
BrowserWindowInterface* CreateLittleWindow(
    Profile* profile,
    const GURL& url,
    const std::optional<gfx::Rect>& near_bounds,
    const std::optional<OpenerWindow>& opener) {
  const std::optional<gfx::Rect> saved = GetSavedBounds(*profile->GetPrefs());
  const gfx::Rect bounds = GetNewWindowBounds(near_bounds, saved);
  BrowserWindowInterface* browser = CreateEmptyLittleWindow(profile, bounds);
  if (!browser) {
    return nullptr;
  }
  if (saved) {
    // A popup's initial bounds are its contents' size, to which upstream adds
    // the frame's; these are the window's.
    if (BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser)) {
      view->GetWidget()->SetBounds(bounds);
    }
  }

  NavigateParams navigate(browser, url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  navigate.disposition = WindowOpenDisposition::kNewForegroundTab;
  navigate.window_action = NavigateParams::WindowAction::kShowWindow;
  Navigate(&navigate);

  // Over the app the link came from, which stays over Compass's other
  // windows, and which closing the window goes back to.
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (opener && browser_view && browser_view->GetWidget()) {
    KeepOtherWindowsBehind(browser_view->GetWidget(), *opener);
    ReturnToOpenerOnClose(browser_view->GetWidget(), *opener);
  }
  return browser;
}

}  // namespace

BrowserWindowInterface* OpenLittleWindow(Profile* profile, const GURL& url) {
  // Before Compass's own windows can come over it.
  const std::optional<OpenerWindow> opener = FindOpenerWindow();
  return CreateLittleWindow(
      profile, url,
      opener ? std::optional<gfx::Rect>(opener->bounds) : std::nullopt,
      opener);
}

namespace {

// A new little window on the new tab page, active and ready to type an
// address.
BrowserWindowInterface* CreateNewLittleWindow(
    Profile* profile,
    const std::optional<gfx::Rect>& near_bounds,
    const std::optional<OpenerWindow>& opener) {
  BrowserWindowInterface* browser = CreateLittleWindow(
      profile, GURL(chrome::kChromeUINewTabPageURL), near_bounds, opener);
  if (browser) {
    browser->GetWindow()->Activate();
    if (BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser)) {
      view->SetFocusToLocationBar(/*is_user_initiated=*/true);
    }
  }
  return browser;
}

}  // namespace

BrowserWindowInterface* OpenNewLittleWindow(BrowserWindowInterface* from) {
  BrowserView* from_view = BrowserView::GetBrowserViewForBrowser(from);
  std::optional<gfx::Rect> near_bounds;
  if (from_view && from_view->GetWidget()) {
    near_bounds = from_view->GetWidget()->GetWindowBoundsInScreen();
  }
  return CreateNewLittleWindow(from->GetProfile(), near_bounds,
                               /*opener=*/std::nullopt);
}

BrowserWindowInterface* OpenNewLittleWindowOverOtherApp(Profile* profile) {
  // Before Compass's own windows can come over it.
  const std::optional<OpenerWindow> opener = FindOpenerWindow();
  return CreateNewLittleWindow(
      profile,
      opener ? std::optional<gfx::Rect>(opener->bounds) : std::nullopt,
      opener);
}

namespace {

// The Compass window on top at |point|, or null: the window on top there,
// not every Compass window whose bounds hold the point, as one may be under
// another app's window, or on another desktop.
views::Widget* GetCompassWidgetOnTopAt(const gfx::Point& point) {
#if BUILDFLAG(IS_MAC)
  const gfx::NativeWindow window = GetCompassWindowOnTopAt(point);
#elif BUILDFLAG(IS_WIN)
  // The top-level window: WindowFromPoint() gives the child under the point,
  // which may be a page's, unknown to aura.
  const HWND hwnd = ::WindowFromPoint(
      display::win::GetScreenWin()->DIPToScreenPoint(point).ToPOINT());
  const HWND root = hwnd ? ::GetAncestor(hwnd, GA_ROOT) : nullptr;
  DWORD process = 0;
  if (root) {
    ::GetWindowThreadProcessId(root, &process);
  }
  if (!root || process != ::GetCurrentProcessId() ||
      !::IsWindowVisible(root)) {
    return nullptr;
  }
  aura::WindowTreeHost* host =
      aura::WindowTreeHost::GetForAcceleratedWidget(root);
  const gfx::NativeWindow window = host ? host->window() : nullptr;
#else
  // X11 knows the stacking order; Wayland only the window the pointer is
  // over, if it's one of Compass's.
  const gfx::NativeWindow window =
      display::Screen::Get()->GetWindowAtScreenPoint(point);
#endif
  return window ? views::Widget::GetWidgetForNativeWindow(window) : nullptr;
}

// Whether |view| or one of its descendants is a sidebar that shows at
// |point|.
bool HasSidebarAt(views::View* view, const gfx::Point& point) {
  if (!view->GetVisible()) {
    return false;
  }
  if (views::IsViewClass<CompassSidebarView>(view)) {
    return view->GetBoundsInScreen().Contains(point);
  }
  for (views::View* child : view->children()) {
    if (HasSidebarAt(child, point)) {
      return true;
    }
  }
  return false;
}

}  // namespace

bool IsOverCompassSidebar(const gfx::Point& point) {
  views::Widget* widget = GetCompassWidgetOnTopAt(point);
  return widget && widget->GetRootView() &&
         HasSidebarAt(widget->GetRootView(), point);
}

BrowserWindowInterface* OpenTabInLittleWindowAt(
    Profile* profile,
    std::unique_ptr<tabs::TabModel> tab,
    const gfx::Point& point) {
  if (!tab) {
    return nullptr;
  }
  BrowserWindowInterface* browser =
      CreateEmptyLittleWindow(profile, GetNewWindowBoundsAt(point));
  if (!browser) {
    // Nowhere to go: the tab closes with its model.
    return nullptr;
  }
  browser->GetTabStripModel()->AppendTab(std::move(tab), /*foreground=*/true);
  browser->GetWindow()->Show();
  browser->GetWindow()->Activate();
  return browser;
}

BrowserWindowInterface* OpenLittleWindowAt(Profile* profile,
                                           const GURL& url,
                                           const gfx::Point& point) {
  BrowserWindowInterface* browser =
      CreateEmptyLittleWindow(profile, GetNewWindowBoundsAt(point));
  if (!browser) {
    return nullptr;
  }
  NavigateParams navigate(browser, url, ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  navigate.disposition = WindowOpenDisposition::kNewForegroundTab;
  navigate.window_action = NavigateParams::WindowAction::kShowWindow;
  Navigate(&navigate);
  return browser;
}

bool IsLittleWindow(BrowserWindowInterface* browser) {
  return browser && LittleWindowButton::From(browser);
}

bool IsCreatingLittleWindow() {
  return g_creating_little_window;
}

std::optional<int> GetLittleWindowBarHeight(views::View* view) {
  auto* browser_view = views::AsViewClass<BrowserView>(view);
  if (g_creating_little_window ||
      (browser_view && IsLittleWindow(browser_view->browser()))) {
    return kBarHeight;
  }
  return std::nullopt;
}

bool IsOnLittleWindowCaption(views::View* view, const gfx::Point& point) {
  auto* browser_view = views::AsViewClass<BrowserView>(view);
  if (!browser_view || !IsLittleWindow(browser_view->browser()) ||
      !browser_view->GetLocalBounds().Contains(point)) {
    return false;
  }
  // The frame (only the browser view itself is there: the tint takes no
  // events) and the bar's empty space.
  const views::View* target = browser_view->GetEventHandlerForPoint(point);
  return target == browser_view ||
         target == static_cast<views::View*>(browser_view->toolbar()) ||
         target == static_cast<views::View*>(browser_view->top_container());
}

namespace {

// Opens the page of |browser|, a little window, in |space|, another
// profile's, and closes |browser|. A tab can't change profile, so the page
// loads again there. One that asks before it closes asks first: if the user
// stays on it, nothing opens.
void ReopenInProfile(BrowserWindowInterface* browser,
                     const SpaceDirectory::Entry& space) {
  content::WebContents* page =
      browser->GetTabStripModel()->GetActiveWebContents();
  const GURL url = page->GetVisibleURL();
  if (browser->GetProfile()->IsOffTheRecord() ||
      !CanReopenInProfile(url, space.profile)) {
    return;
  }
  LeavePage(
      page,
      base::BindOnce(
          [](base::WeakPtr<content::WebContents> page, const GURL& url,
             base::WeakPtr<Profile> profile, const base::Uuid& space_id,
             LeaveAnswer answer) {
            if (answer == LeaveAnswer::kStaying) {
              return;
            }
            base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                FROM_HERE,
                base::BindOnce(
                    [](base::WeakPtr<content::WebContents> page,
                       const GURL& url, base::WeakPtr<Profile> profile,
                       const base::Uuid& space_id, bool closing) {
                      SpaceModel* space =
                          profile ? SpaceService::Get(profile.get())
                                        ->space_list()
                                        .FindSpace(space_id)
                                  : nullptr;
                      if (!space ||
                          !OpenLinkInSpace(profile.get(), url, *space) ||
                          closing || !page) {
                        return;
                      }
                      page->ClosePage();
                    },
                    std::move(page), url, std::move(profile), space_id,
                    answer == LeaveAnswer::kLeaving));
          },
          page->GetWeakPtr(), url, space.profile->GetWeakPtr(),
          space.space->id()));
}

}  // namespace

BrowserWindowInterface* OpenLittleWindowInSpace(BrowserWindowInterface* browser,
                                                SpaceModel* space,
                                                Profile* profile) {
  if (!IsLittleWindow(browser)) {
    return nullptr;
  }
  TabStripModel* from = browser->GetTabStripModel();
  if (from->empty()) {
    return nullptr;
  }
  if (space && profile && profile != browser->GetProfile()) {
    ReopenInProfile(browser, {profile, space});
    return nullptr;
  }
  BrowserWindowInterface* target =
      GetWindowForSpace(browser->GetProfile(), space);
  if (!target) {
    return nullptr;
  }
  // The strip's bridge makes it a Today entry, as any new tab. The little
  // window, left without tabs, closes.
  MoveTabToWindow(browser, from->active_index(), target,
                  target->GetTabStripModel()->count(),
                  AddTabTypes::ADD_INHERIT_OPENER | AddTabTypes::ADD_ACTIVE);
  target->GetWindow()->Show();
  target->GetWindow()->Activate();
  return target;
}

ui::SimpleMenuModel* BuildLittleWindowSpaceMenuForTesting(
    BrowserWindowInterface* browser) {
  for (views::View* view :
       BrowserView::GetBrowserViewForBrowser(browser)->toolbar()->children()) {
    if (auto* button = views::AsViewClass<LittleSpaceMenuButton>(view)) {
      return button->BuildMenu();
    }
  }
  return nullptr;
}

bool HandleLittleWindowCommand(BrowserWindowInterface* browser, int id) {
  if (id == kNewLittleWindowCommand) {
    OpenNewLittleWindow(browser);
    return true;
  }
  if (id != IDC_OPEN_FILE || !IsLittleWindow(browser)) {
    return false;
  }
  OpenLittleWindowInSpace(browser);
  return true;
}

}  // namespace compass
