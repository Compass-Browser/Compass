// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/reports/reports_service.h"
#include "compass/browser/ui/views/peek/peek.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/content_settings/page_specific_content_settings_delegate.h"
#include "chrome/browser/extensions/tab_helper.h"
#include "chrome/browser/file_select_helper.h"
#include "chrome/browser/media/webrtc/media_capture_devices_dispatcher.h"
#include "chrome/browser/password_manager/chrome_password_manager_client.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/autofill/autofill_client_provider.h"
#include "chrome/browser/ui/autofill/autofill_client_provider_factory.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/javascript_dialogs/javascript_tab_modal_dialog_manager_delegate_desktop.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/corner_radius.h"
#include "compass/browser/ui/views/sidebar/compass_sidebar_view.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/browser/ui/views/peek/peek_context_menu.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/content_settings/browser/page_specific_content_settings.h"
#include "components/download/public/common/download_url_parameters.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/input/native_web_keyboard_event.h"
#include "components/javascript_dialogs/tab_modal_dialog_manager.h"
#include "components/permissions/permission_recovery_success_rate_tracker.h"
#include "components/permissions/permission_request_manager.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "components/web_modal/web_contents_modal_dialog_manager.h"
#include "components/zoom/zoom_controller.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/file_select_listener.h"
#include "content/public/browser/keyboard_event_processing_result.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "extensions/browser/extension_function_dispatcher.h"
#include "extensions/browser/extension_web_contents_observer.h"
#include "extensions/browser/permissions/active_tab_permission_granter.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/cursor/cursor.h"
#include "ui/base/cursor/mojom/cursor_type.mojom-shared.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size_conversions.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/native/native_view_host.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget_delegate.h"

namespace {

// The helpers a page needs for what a tab does while it is peeked at
// (permissions, autofill and passwords, zoom, dialogs, infobars). Since 159
// there is no TabHelpers::AttachTabHelpers() for a WebContents that isn't a
// tab; when the page becomes one, TabFeatures::Init() adds the rest. Each
// Create*() is a no-op on a WebContents that has the helper already.
//
// Not extensions::TabHelper: it gives the page a tab id (SessionTabHelper),
// and the page isn't in a tab strip, so chrome.tabs can't find it. The PDF
// viewer then treats it as a tab, its chrome.tabs.getZoomSettings() fails
// and it never loads the PDF (issue #22); with no tab id it runs as in a
// <webview>.
void AttachPeekHelpers(content::WebContents* contents) {
  Profile* profile =
      Profile::FromBrowserContext(contents->GetBrowserContext());
  content_settings::PageSpecificContentSettings::CreateForWebContents(
      contents, std::make_unique<PageSpecificContentSettingsDelegate>(contents));
  permissions::PermissionRequestManager::CreateForWebContents(contents);
  permissions::PermissionRecoverySuccessRateTracker::CreateForWebContents(
      contents);
  autofill::AutofillClientProvider& autofill_client_provider =
      autofill::AutofillClientProviderFactory::GetForProfile(profile);
  autofill_client_provider.CreateClientForWebContents(contents);
  if (!autofill_client_provider.uses_platform_autofill()) {
    ChromePasswordManagerClient::CreateForWebContents(contents);
  }
  zoom::ZoomController::CreateForWebContents(contents);
  infobars::ContentInfoBarManager::CreateForWebContents(contents);
  javascript_dialogs::TabModalDialogManager::CreateForWebContents(
      contents,
      std::make_unique<JavaScriptTabModalDialogManagerDelegateDesktop>(
          contents));
  web_modal::WebContentsModalDialogManager::CreateForWebContents(contents);
}

}  // namespace

namespace compass {

namespace {

// The window frame's card radius (docs/design/window-frame.md).
constexpr float kContentCornerRadius = radius::kMd;
constexpr float kCardCornerRadius = radius::kMd;
// The buttons beside the card's top trailing corner, and the title pill
// above its leading corner.
constexpr int kButtonSize = 28;
constexpr int kButtonIconSize = 16;
constexpr int kButtonSpacing = 8;
constexpr int kTitleHorizontalPadding = 12;
// The card's distance from the content area's top (room for the title) and
// bottom, and at least from its sides (more on wide windows, see
// CalculateCardBounds()).
constexpr int kTopInset = kButtonSize + 2 * kButtonSpacing;
constexpr int kBottomInset = 24;
constexpr int kMinHorizontalInset = 48;
// Resizing: how far from the card's edges, outside it (the page takes its own
// clicks), a press grabs them, and how far from a corner it grabs both.
constexpr int kEdgeGrabWidth = kButtonSpacing;
constexpr int kCornerGrabLength = 20;
// The card is never smaller than this: the column of buttons beside it fits,
// and a page is still a page.
constexpr gfx::Size kMinCardSize(280, 240);
// Opening: the card fades in and grows from this scale, around its center.
// Closing runs it backwards, faster.
constexpr base::TimeDelta kOpenDuration = base::Milliseconds(160);
constexpr base::TimeDelta kCloseDuration = base::Milliseconds(120);
constexpr double kOpenStartScale = 0.92;

constexpr int kKeyModifiers =
    blink::WebInputEvent::kShiftKey | blink::WebInputEvent::kControlKey |
    blink::WebInputEvent::kAltKey | blink::WebInputEvent::kMetaKey;
#if BUILDFLAG(IS_MAC)
constexpr int kCommandKey = blink::WebInputEvent::kMetaKey;
#else
constexpr int kCommandKey = blink::WebInputEvent::kControlKey;
#endif

bool IsKeyDown(const input::NativeWebKeyboardEvent& event,
               ui::KeyboardCode key,
               int modifiers) {
  return event.GetType() == blink::WebInputEvent::Type::kRawKeyDown &&
         event.windows_key_code == key &&
         (event.GetModifiers() & kKeyModifiers) == modifiers;
}

BrowserView* GetBrowserView(BrowserWindowInterface* browser) {
  return BrowserView::GetBrowserViewForBrowser(browser);
}

void DownloadLink(content::WebContents* source,
                  const content::OpenURLParams& params) {
  constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
      net::DefineNetworkTrafficAnnotation("compass_option_click_download", R"(
        semantics {
          sender: "Compass Peek"
          description:
            "Downloads a link the user Option+clicked where Compass can't "
            "peek at it (upstream downloads every Option+clicked link)."
          trigger: "Option+click on a link outside a Compass window."
          data: "Only the URL being downloaded."
          destination: WEBSITE
        }
        policy {
          cookies_allowed: YES
          cookies_store: "user"
          setting: "This feature cannot be disabled by settings."
          policy_exception_justification: "Same as a renderer download."
        })");
  content::RenderFrameHost* frame = content::RenderFrameHost::FromID(
      params.source_render_process_id, params.source_render_frame_id);
  if (!frame || content::WebContents::FromRenderFrameHost(frame) != source) {
    frame = source->GetPrimaryMainFrame();
  }
  std::unique_ptr<download::DownloadUrlParameters> download =
      frame->CreateDownloadUrlParameters(params.url, kTrafficAnnotation);
  download->set_referrer(params.referrer.url);
  download->set_referrer_policy(
      content::Referrer::ReferrerPolicyForUrlRequest(params.referrer.policy));
  download->set_has_user_gesture(params.user_gesture);
  download->set_download_source(download::DownloadSource::FROM_RENDERER);
  source->GetBrowserContext()->GetDownloadManager()->DownloadUrl(
      std::move(download));
}

}  // namespace

// The widget's contents: a dimmed content area with the card in it, the
// page's title and host above the card, and the close and open buttons
// beside it. A click on the dimmed part closes.
class PeekView : public views::View, public views::AnimationDelegateViews {
  METADATA_HEADER(PeekView, views::View)

 public:
  // What the buttons beside the card run.
  struct Actions {
    base::RepeatingClosure close;
    base::RepeatingClosure open_as_entry;
    base::RepeatingClosure open_in_split;
    base::RepeatingClosure back;
    base::RepeatingClosure forward;
    base::RepeatingClosure copy_link;
    // The user dragged the card or one of its edges: to these bounds, in the
    // content area. |done| once they let go of it.
    base::RepeatingCallback<void(const gfx::Rect& bounds, bool done)> move_card;
  };

  // The card opens at |bounds|, in the content area, if they were chosen
  // before (prefs::kPeekBounds), else centered at the default size.
  PeekView(Actions actions, std::optional<gfx::Rect> bounds)
      : views::AnimationDelegateViews(this),
        close_(actions.close),
        move_card_(std::move(actions.move_card)),
        chosen_bounds_(bounds) {
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);

    auto title = std::make_unique<views::View>();
    title->SetBackground(views::CreateRoundedRectBackground(
        ui::kColorSysSurface, kButtonSize / 2.f));
    title->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::VH(0, kTitleHorizontalPadding), kButtonSpacing,
        /*collapse_margins_spacing=*/false));
    static_cast<views::BoxLayout*>(title->GetLayoutManager())
        ->set_cross_axis_alignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    title_label_ = title->AddChildView(std::make_unique<views::Label>());
    title_label_->SetEnabledColor(ui::kColorSysOnSurface);
    title_label_->SetElideBehavior(gfx::ELIDE_TAIL);
    host_label_ = title->AddChildView(std::make_unique<views::Label>());
    host_label_->SetEnabledColor(ui::kColorSysOnSurfaceSubtle);
    host_label_->SetElideBehavior(gfx::ELIDE_HEAD);
    static_cast<views::BoxLayout*>(title->GetLayoutManager())
        ->SetFlexForView(title_label_, 1);
    title_ = AddChildView(std::move(title));

    auto card = std::make_unique<views::View>();
    card->SetBackground(views::CreateRoundedRectBackground(
        ui::kColorSysSurface, kCardCornerRadius));
    web_view_ = card->AddChildView(std::make_unique<views::WebView>(nullptr));
    web_view_->holder()->SetNativeViewCornerRadii(
        gfx::RoundedCornersF(kCardCornerRadius));
    card_ = AddChildView(std::move(card));

    close_button_ =
        AddButton(close_, vector_icons::kCloseIcon,
                  l10n_util::GetStringUTF16(IDS_COMPASS_PEEK_CLOSE));
    buttons_.push_back(close_button_);
    buttons_.push_back(AddButton(std::move(actions.open_as_entry),
                                 kOpenInFullIcon,
                                 l10n_util::GetStringUTF16(
#if BUILDFLAG(IS_MAC)
                                     IDS_COMPASS_PEEK_OPEN_AS_TAB_MAC
#else
                                     IDS_COMPASS_PEEK_OPEN_AS_TAB
#endif
                                     )));
    // Arc's Peek's too (issue #32): split view with the tab underneath,
    // the page's history, its link.
    buttons_.push_back(AddButton(
        std::move(actions.open_in_split), kSplitSceneIcon,
        l10n_util::GetStringUTF16(IDS_COMPASS_PEEK_OPEN_IN_SPLIT)));
    back_button_ =
        AddButton(std::move(actions.back), vector_icons::kArrowBackIcon,
                  l10n_util::GetStringUTF16(IDS_COMPASS_PEEK_BACK));
    buttons_.push_back(back_button_);
    forward_button_ =
        AddButton(std::move(actions.forward), vector_icons::kArrowForwardIcon,
                  l10n_util::GetStringUTF16(IDS_COMPASS_PEEK_FORWARD));
    buttons_.push_back(forward_button_);
    buttons_.push_back(
        AddButton(std::move(actions.copy_link), vector_icons::kLinkIcon,
                  l10n_util::GetStringUTF16(IDS_COMPASS_PEEK_COPY_LINK)));
    back_button_->SetEnabled(false);
    forward_button_->SetEnabled(false);
  }
  PeekView(const PeekView&) = delete;
  PeekView& operator=(const PeekView&) = delete;
  ~PeekView() override = default;

  views::WebView* web_view() { return web_view_; }
  views::View* card() { return card_; }
  std::u16string title_for_testing() const {
    return std::u16string(title_label_->GetText());
  }
  std::u16string host_for_testing() const {
    return std::u16string(host_label_->GetText());
  }

  gfx::Rect title_bounds_for_testing() const { return title_->bounds(); }

  // Back and Forward, enabled where |contents| can go.
  void UpdateNavigation(content::WebContents* contents) {
    back_button_->SetEnabled(contents->GetController().CanGoBack());
    forward_button_->SetEnabled(contents->GetController().CanGoForward());
  }
  bool can_go_back_for_testing() const { return back_button_->GetEnabled(); }
  bool can_go_forward_for_testing() const {
    return forward_button_->GetEnabled();
  }

  // Shows |contents|'s title and host above the card.
  void UpdateTitle(content::WebContents* contents) {
    UpdateNavigation(contents);
    const GURL& url = contents->GetVisibleURL();
    std::u16string host = base::UTF8ToUTF16(url.host());
    if (base::StartsWith(host, u"www.")) {
      host = host.substr(4);
    }
    std::u16string title = contents->GetTitle();
    // Before the page names itself, the title is its URL.
    if (title == base::UTF8ToUTF16(url.spec()) ||
        title == base::UTF8ToUTF16(url.GetContent())) {
      title.clear();
    }
    title_label_->SetText(title.empty() ? host : title);
    host_label_->SetText(title.empty() ? std::u16string() : host);
    host_label_->SetVisible(!title.empty() && !host.empty());
    title_->SetTooltipText(base::UTF8ToUTF16(url.spec()));
    InvalidateLayout();
  }

  // Fades in and grows to its size, unless animations are off. The page is
  // a native view on macOS, out of reach of layer opacity and transforms, so
  // the whole widget fades and the card's bounds grow (the page lays out
  // again as it does).
  void StartOpening() {
    if (!gfx::Animation::ShouldRenderRichAnimation()) {
      return;
    }
    animation_.SetSlideDuration(kOpenDuration);
    animation_.SetTweenType(gfx::Tween::EASE_OUT);
    GetWidget()->SetOpacity(0);
    animation_.Show();
  }

  // Fades out and shrinks back, then runs |done|; at once if animations are
  // off. Takes no more input meanwhile.
  void StartClosing(base::OnceClosure done) {
    SetCanProcessEventsWithinSubtree(false);
    if (!gfx::Animation::ShouldRenderRichAnimation()) {
      std::move(done).Run();
      return;
    }
    closed_ = std::move(done);
    animation_.SetSlideDuration(kCloseDuration);
    // From wherever opening got to.
    if (!animation_.is_animating()) {
      animation_.Reset(1);
    }
    animation_.Hide();
  }

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override {
    GetWidget()->SetOpacity(static_cast<float>(animation_.GetCurrentValue()));
    InvalidateLayout();
  }

  void AnimationEnded(const gfx::Animation* animation) override {
    if (closed_) {
      GetWidget()->SetOpacity(0);
      std::move(closed_).Run();
      return;
    }
    GetWidget()->SetOpacity(1);
    InvalidateLayout();
  }

  // views::View:
  void Layout(PassKey) override {
    gfx::Rect card = GetCardBounds();
    if (animation_.is_animating()) {
      const double scale = gfx::Tween::DoubleValueBetween(
          animation_.GetCurrentValue(), kOpenStartScale, 1.0);
      const gfx::Point center = card.CenterPoint();
      card.set_size(gfx::ScaleToRoundedSize(card.size(), scale));
      card.set_origin(center - gfx::Vector2d(card.width() / 2,
                                             card.height() / 2));
    }
    card_->SetBoundsRect(card);
    web_view_->SetBoundsRect(card_->GetLocalBounds());
    // The title above the card's leading corner, no wider than the card.
    const int title_width =
        std::min(title_->GetPreferredSize().width(), card.width());
    title_->SetBounds(card.x(), card.y() - kButtonSpacing - kButtonSize,
                      title_width, kButtonSize);
    int y = card.y();
    for (views::View* button : buttons_) {
      button->SetBounds(card.right() + kButtonSpacing, y, kButtonSize,
                        kButtonSize);
      y += kButtonSize + kButtonSpacing;
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetA(SK_ColorBLACK, 0x66));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kContentCornerRadius,
                          flags);
  }

  ui::Cursor GetCursor(const ui::MouseEvent& event) override {
    using ui::mojom::CursorType;
    const Grab grab = drag_ ? drag_->grab : GetGrab(GetPoint(event));
    if ((grab.left && grab.top) || (grab.right && grab.bottom)) {
      return base::i18n::IsRTL() ? CursorType::kNorthEastSouthWestResize
                                 : CursorType::kNorthWestSouthEastResize;
    }
    if ((grab.right && grab.top) || (grab.left && grab.bottom)) {
      return base::i18n::IsRTL() ? CursorType::kNorthWestSouthEastResize
                                 : CursorType::kNorthEastSouthWestResize;
    }
    if (grab.left || grab.right) {
      return CursorType::kEastWestResize;
    }
    if (grab.top || grab.bottom) {
      return CursorType::kNorthSouthResize;
    }
    return views::View::GetCursor(event);
  }

  // The card's edges, and its title, which passes its presses on, are for
  // dragging. The rest is beside the card and the buttons (they take their own
  // presses): it closes.
  bool OnMousePressed(const ui::MouseEvent& event) override {
    const gfx::Point point = GetPoint(event);
    if (card_->bounds().Contains(point)) {
      return false;
    }
    const Grab grab = GetGrab(point);
    if (grab.any() && event.IsOnlyLeftMouseButton() &&
        !animation_.is_animating()) {
      drag_ = Drag{.grab = grab,
                   .pressed = point,
                   .card = GetCardBounds(),
                   .chosen = chosen_bounds_};
    }
    return true;
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    if (!drag_) {
      return true;
    }
    const gfx::Vector2d offset = GetPoint(event) - drag_->pressed;
    if (!drag_->moved && !ExceededDragThreshold(offset)) {
      return true;
    }
    drag_->moved = true;
    ChooseBounds(*drag_, DragCard(*drag_, offset));
    return true;
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (const std::optional<Drag> drag = std::exchange(drag_, std::nullopt)) {
      if (drag->moved) {
        move_card_.Run(*chosen_bounds_, /*done=*/true);
      }
      return;
    }
    const gfx::Point point = GetPoint(event);
    if (!card_->bounds().Contains(point) && !GetGrab(point).any()) {
      close_.Run();
    }
  }

  void OnMouseCaptureLost() override { drag_.reset(); }

  // Where the card goes: where the user put it, moved, and made smaller if it
  // has to be, to fit with its title and buttons, else the default.
  gfx::Rect GetCardBounds() const {
    if (!chosen_bounds_) {
      return CalculateCardBounds(GetLocalBounds());
    }
    gfx::Rect card = *chosen_bounds_;
    card.AdjustToFit(GetCardArea());
    return card;
  }

  static gfx::Rect CalculateCardBounds(const gfx::Rect& area) {
    // Room for the buttons beside the card.
    const int horizontal = std::max(
        {kMinHorizontalInset, area.width() / 12,
         kButtonSize + 2 * kButtonSpacing});
    gfx::Rect card = area;
    card.Inset(gfx::Insets::TLBR(kTopInset, horizontal, kBottomInset,
                                 horizontal));
    return card;
  }

 private:
  // What a press takes hold of: some of the card's edges, or the whole card.
  struct Grab {
    bool any() const { return left || right || top || bottom || card; }

    bool left = false;
    bool right = false;
    bool top = false;
    bool bottom = false;
    bool card = false;
  };

  struct Drag {
    Grab grab;
    gfx::Point pressed;
    // The card's bounds when it was pressed, and those chosen before that.
    gfx::Rect card;
    std::optional<gfx::Rect> chosen;
    // Past the drag threshold.
    bool moved = false;
  };

  // Where |event| is in the terms of the children's bounds, which are painted
  // mirrored in a right-to-left language.
  gfx::Point GetPoint(const ui::MouseEvent& event) const {
    return gfx::Point(GetMirroredXInView(event.x()), event.y());
  }

  Grab GetGrab(const gfx::Point& point) const {
    if (title_->bounds().Contains(point)) {
      return {.card = true};
    }
    const gfx::Rect card = card_->bounds();
    gfx::Rect edges = card;
    edges.Outset(kEdgeGrabWidth);
    if (card.Contains(point) || !edges.Contains(point)) {
      return {};
    }
    const bool beside = point.x() < card.x() || point.x() >= card.right();
    const bool over = point.y() < card.y() || point.y() >= card.bottom();
    // Near a corner, both of its edges.
    const int across = over ? kCornerGrabLength : 0;
    const int along = beside ? kCornerGrabLength : 0;
    return {.left = point.x() < card.x() + across,
            .right = point.x() >= card.right() - across,
            .top = point.y() < card.y() + along,
            .bottom = point.y() >= card.bottom() - along};
  }

  // Where the card can be, leaving room for its title above it and its buttons
  // beside it.
  gfx::Rect GetCardArea() const {
    gfx::Rect area = GetLocalBounds();
    area.Inset(gfx::Insets::TLBR(kTopInset, kButtonSpacing, kButtonSpacing,
                                 kButtonSize + 2 * kButtonSpacing));
    return area;
  }

  // The card's bounds after dragging |drag|'s grab by |offset|, in the area.
  gfx::Rect DragCard(const Drag& drag, const gfx::Vector2d& offset) const {
    const gfx::Rect area = GetCardArea();
    gfx::Rect card = drag.card;
    if (drag.grab.card) {
      card.Offset(offset);
      card.AdjustToFit(area);
      return card;
    }
    // In a window too small for the smallest card, no smaller than it was.
    gfx::Size smallest = kMinCardSize;
    smallest.SetToMin(card.size());
    int left = card.x();
    int right = card.right();
    int top = card.y();
    int bottom = card.bottom();
    if (drag.grab.left) {
      left = std::clamp(left + offset.x(), std::min(area.x(), left),
                        right - smallest.width());
    } else if (drag.grab.right) {
      right = std::clamp(right + offset.x(), left + smallest.width(),
                         std::max(area.right(), right));
    }
    if (drag.grab.top) {
      top = std::clamp(top + offset.y(), std::min(area.y(), top),
                       bottom - smallest.height());
    } else if (drag.grab.bottom) {
      bottom = std::clamp(bottom + offset.y(), top + smallest.height(),
                          std::max(area.bottom(), bottom));
    }
    return gfx::Rect(left, top, right - left, bottom - top);
  }

  // The card goes to |card|, dragged there. What the drag didn't change stays
  // as chosen before, for when the window has room for it again.
  void ChooseBounds(const Drag& drag, const gfx::Rect& card) {
    gfx::Rect chosen = drag.chosen.value_or(card);
    if (card.x() != drag.card.x() || card.width() != drag.card.width()) {
      chosen.set_x(card.x());
      chosen.set_width(card.width());
    }
    if (card.y() != drag.card.y() || card.height() != drag.card.height()) {
      chosen.set_y(card.y());
      chosen.set_height(card.height());
    }
    chosen_bounds_ = chosen;
    DeprecatedLayoutImmediately();
    move_card_.Run(chosen, /*done=*/false);
  }

  views::ImageButton* AddButton(base::RepeatingClosure callback,
                                const gfx::VectorIcon& icon,
                                std::u16string tooltip) {
    auto button = views::CreateVectorImageButton(
        base::BindRepeating([](base::RepeatingClosure callback,
                               const ui::Event&) { callback.Run(); },
                            std::move(callback)));
    views::SetImageFromVectorIconWithColor(
        button.get(), icon, kButtonIconSize,
        views::IconColors(ui::kColorSysOnSurface, ui::kColorSysOnSurface));
    button->SetBackground(views::CreateRoundedRectBackground(
        ui::kColorSysSurface, kButtonSize / 2.f));
    button->SetTooltipText(tooltip);
    button->GetViewAccessibility().SetName(tooltip);
    return AddChildView(std::move(button));
  }

  base::RepeatingClosure close_;
  base::RepeatingCallback<void(const gfx::Rect&, bool)> move_card_;
  // Where the user put the card, in this view; null for the default. It may not
  // fit now: see GetCardBounds().
  std::optional<gfx::Rect> chosen_bounds_;
  std::optional<Drag> drag_;
  // Run when closing ends.
  base::OnceClosure closed_;
  gfx::SlideAnimation animation_{this};
  raw_ptr<views::View> title_ = nullptr;
  raw_ptr<views::Label> title_label_ = nullptr;
  raw_ptr<views::Label> host_label_ = nullptr;
  raw_ptr<views::View> card_ = nullptr;
  raw_ptr<views::WebView> web_view_ = nullptr;
  raw_ptr<views::ImageButton> close_button_ = nullptr;
  raw_ptr<views::ImageButton> back_button_ = nullptr;
  raw_ptr<views::ImageButton> forward_button_ = nullptr;
  // Beside the card, top to bottom.
  std::vector<raw_ptr<views::View>> buttons_;
};

BEGIN_METADATA(PeekView)
END_METADATA

DEFINE_USER_DATA(Peek);

Peek::Peek(BrowserWindowInterface* browser)
    : browser_(browser),
      scoped_data_holder_(browser->GetUnownedUserDataHost(), *this) {}

Peek::~Peek() {
  NotifyDialogHostDestroying();
  if (contents_) {
    SetDialogDelegate(contents_.get(), false);
  }
  content_area_observation_.Reset();
  browser_widget_observation_.Reset();
  widget_observation_.Reset();
  active_tab_watcher_.reset();
  if (web_view_) {
    web_view_->SetWebContents(nullptr);
  }
  web_view_ = nullptr;
  // The window is going: nothing is handling an event of the page now.
  widget_.reset();
  widget_delegate_.reset();
  contents_.reset();
}

// static
Peek* Peek::From(BrowserWindowInterface* browser) {
  return Get(browser->GetUnownedUserDataHost());
}

void Peek::Open(content::WebContents* source,
                const content::OpenURLParams& params) {
  content::NavigationController::LoadURLParams load(params);
  load.transition_type = ui::PAGE_TRANSITION_LINK;
  // The page isn't the source's: it opens in its own WebContents.
  load.frame_tree_node_id = content::FrameTreeNodeId();
  load.should_replace_current_entry = false;

  if (closing_) {
    FinishClose();
  }
  // The second click of an Option+double-click.
  if (contents_ && contents_->GetVisibleURL() == params.url) {
    return;
  }
  if (!contents_) {
    content::WebContents::CreateParams create(browser_->GetProfile());
    contents_ = content::WebContents::Create(create);
    AttachPeekHelpers(contents_.get());
    contents_->SetDelegate(this);
    SetDialogDelegate(contents_.get(), true);
  }
  contents_->GetController().LoadURLWithParams(load);

  source_tab_ = tabs::TabInterface::MaybeGetFromContents(source);
  if (!widget_) {
    Show();
  } else if (peek_view_) {
    peek_view_->UpdateTitle(contents_.get());
  }
}

std::u16string Peek::GetTitleForTesting() const {
  return peek_view_ ? peek_view_->title_for_testing() : std::u16string();
}

std::u16string Peek::GetHostForTesting() const {
  return peek_view_ ? peek_view_->host_for_testing() : std::u16string();
}

gfx::Rect Peek::GetCardBoundsForTesting() const {
  return peek_view_ ? peek_view_->card()->bounds() : gfx::Rect();
}

gfx::Rect Peek::GetTitleBoundsForTesting() const {
  return peek_view_ ? peek_view_->title_bounds_for_testing() : gfx::Rect();
}

void Peek::Adopt(content::WebContents* source,
                 std::unique_ptr<content::WebContents> contents) {
  if (closing_) {
    FinishClose();
  }
  if (contents_) {
    if (web_view_) {
      web_view_->SetWebContents(nullptr);
    }
    contents_->SetDelegate(nullptr);
    SetDialogDelegate(contents_.get(), false);
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(contents_));
  }
  contents_ = std::move(contents);
  // The window gave the new page a SessionTabHelper when it created it
  // (BrowserWebContentsDelegate::WebContentsCreated()): its tab id, for a
  // page in no tab strip, made the PDF viewer look for the tab with
  // chrome.tabs and never load the PDF (issue #22), as extensions::TabHelper's
  // did. Removed; TabFeatures gives the page a new one if it becomes a tab.
  // A page prerendered for a new tab has the latter already
  // (PrerenderWebContentsDelegateImpl), which needs the tab id at its next
  // frame (a crash without it), so what has the id goes too. The page's
  // dispatcher has to forget extensions::TabHelper, its delegate, first.
  if (extensions::TabHelper::FromWebContents(contents_.get())) {
    extensions::ExtensionWebContentsObserver::GetForWebContents(contents_.get())
        ->dispatcher()
        ->set_delegate(nullptr);
    contents_->RemoveUserData(extensions::TabHelper::UserDataKey());
    contents_->RemoveUserData(
        extensions::ActiveTabPermissionGranter::UserDataKey());
  }
  contents_->RemoveUserData(sessions::SessionTabHelper::UserDataKey());
  // Safe on a WebContents that has them already.
  AttachPeekHelpers(contents_.get());
  contents_->SetDelegate(this);
  SetDialogDelegate(contents_.get(), true);

  source_tab_ = tabs::TabInterface::MaybeGetFromContents(source);
  if (!widget_) {
    Show();
    return;
  }
  web_view_->SetWebContents(contents_.get());
  peek_view_->UpdateTitle(contents_.get());
  web_view_->RequestFocus();
}

void Peek::Show() {
  BrowserView* browser_view = GetBrowserView(browser_);
  if (!browser_view || !browser_view->GetWidget()) {
    return;
  }
  CountFeatureUse(reports::kFeaturePeekOpens);

  auto action = [&](void (Peek::*method)()) {
    return base::BindRepeating(&Peek::PostAction, weak_factory_.GetWeakPtr(),
                               method);
  };
  auto view = std::make_unique<PeekView>(
      PeekView::Actions{
          .close = action(&Peek::Close),
          .open_as_entry = action(&Peek::OpenAsEntry),
          .open_in_split = action(&Peek::OpenInSplit),
          .back = action(&Peek::GoBack),
          .forward = action(&Peek::GoForward),
          .copy_link = action(&Peek::CopyLink),
          .move_card = base::BindRepeating(&Peek::OnCardMoved,
                                           weak_factory_.GetWeakPtr()),
      },
      GetSavedBounds());
  widget_delegate_ = std::make_unique<views::WidgetDelegate>();
  PeekView* peek_view = widget_delegate_->SetContentsView(std::move(view));

  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
  params.delegate = widget_delegate_.get();
  params.parent = browser_view->GetWidget()->GetNativeView();
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.shadow_type = views::Widget::InitParams::ShadowType::kNone;
  params.activatable = views::Widget::InitParams::Activatable::kYes;
  params.name = "CompassPeek";
  params.bounds = browser_view->contents_container()->GetBoundsInScreen();
  widget_ = std::make_unique<views::Widget>(std::move(params));
  widget_observation_.Observe(widget_.get());

  peek_view_ = peek_view;
  web_view_ = peek_view->web_view();
  web_view_->SetWebContents(contents_.get());
  peek_view->UpdateTitle(contents_.get());

  content_area_observation_.Observe(browser_view->contents_container());
  browser_widget_observation_.Observe(browser_view->GetWidget());
  active_tab_watcher_ = std::make_unique<ActiveTabWatcher>(
      browser_, base::BindRepeating(&Peek::OnActiveTabChanged,
                                    base::Unretained(this)));

  // Transparent from the first frame.
  peek_view->StartOpening();
  widget_->Show();
  web_view_->RequestFocus();
}

void Peek::Close() {
  if (closing_ || (!widget_ && !contents_)) {
    return;
  }
  if (!widget_ || widget_->IsClosed() || !peek_view_) {
    FinishClose();
    return;
  }
  // The page stays in the card while it fades out; nothing else closes or
  // moves it meanwhile.
  closing_ = true;
  StopFollowing();
  FocusActiveTab();
  peek_view_->StartClosing(
      base::BindOnce(&Peek::FinishClose, weak_factory_.GetWeakPtr()));
}

void Peek::FinishClose() {
  closing_ = false;
  if (!widget_ && !contents_) {
    return;
  }
  std::unique_ptr<content::WebContents> contents = std::move(contents_);
  Teardown();
  if (contents) {
    contents->SetDelegate(nullptr);
    SetDialogDelegate(contents.get(), false);
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(contents));
  }
}

void Peek::OpenAsEntry() {
  if (!contents_ || closing_) {
    return;
  }
  std::unique_ptr<content::WebContents> contents = std::move(contents_);
  Teardown();
  contents->SetDelegate(nullptr);
  // The window takes over its dialogs.
  SetDialogDelegate(contents.get(), false);
  // The strip's bridge makes it a Today entry, as for any new tab.
  browser_->GetTabStripModel()->AddWebContents(
      std::move(contents), TabStripModel::kNoTab, ui::PAGE_TRANSITION_LINK,
      AddTabTypes::ADD_ACTIVE);
}

void Peek::OpenInSplit() {
  if (!contents_ || closing_) {
    return;
  }
  WindowFeatures* features = WindowFeatures::From(browser_);
  tabs::TabInterface* under = browser_->GetActiveTabInterface();
  content::WebContents* page = contents_.get();
  OpenAsEntry();
  if (!features || !under) {
    return;
  }
  // The page's new entry beside the entry the window showed under the card
  // (or its pane).
  TabStripBridge& bridge = features->tab_strip_bridge();
  SpaceModel& space = features->space_model();
  SidebarNode* shown = bridge.GetShownNode(under);
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(page);
  SidebarNode* node = tab ? bridge.GetNode(tab) : nullptr;
  if (!shown || !node || shown == node || !space.Contains(shown) ||
      !space.Contains(node) || !space.CanSplit(shown, node)) {
    return;
  }
  space.Split(shown, node);
  CountFeatureUse(reports::kFeatureSplitViewOpens);
  // Brings the other pane: the bridge splits the window.
  if (tabs::TabInterface* opened = bridge.OpenNode(node)) {
    TabStripModel* strip = browser_->GetTabStripModel();
    strip->ActivateTabAt(strip->GetIndexOfTab(opened));
  }
}

void Peek::GoBack() {
  if (contents_ && !closing_ && contents_->GetController().CanGoBack()) {
    contents_->GetController().GoBack();
  }
}

void Peek::GoForward() {
  if (contents_ && !closing_ && contents_->GetController().CanGoForward()) {
    contents_->GetController().GoForward();
  }
}

void Peek::CopyLink() {
  if (contents_ && !closing_) {
    chrome::CopyURL(browser_, contents_.get());
  }
}

bool Peek::CanGoBackForTesting() const {
  return peek_view_ && peek_view_->can_go_back_for_testing();
}

bool Peek::CanGoForwardForTesting() const {
  return peek_view_ && peek_view_->can_go_forward_for_testing();
}

void Peek::PostAction(void (Peek::*action)()) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(action, weak_factory_.GetWeakPtr()));
}

void Peek::UpdateBounds() {
  BrowserView* browser_view = GetBrowserView(browser_);
  if (!widget_ || !browser_view) {
    return;
  }
  widget_->SetBounds(browser_view->contents_container()->GetBoundsInScreen());
  NotifyPositionRequiresUpdate();
}

std::optional<gfx::Rect> Peek::GetSavedBounds() const {
  const PrefService* prefs = browser_->GetProfile()->GetPrefs();
  if (!prefs->GetBoolean(prefs::kPeekRememberBounds)) {
    return std::nullopt;
  }
  const base::DictValue& saved = prefs->GetDict(prefs::kPeekBounds);
  const gfx::Rect bounds(
      saved.FindInt("x").value_or(0), saved.FindInt("y").value_or(0),
      saved.FindInt("width").value_or(0), saved.FindInt("height").value_or(0));
  if (bounds.IsEmpty()) {
    return std::nullopt;
  }
  return bounds;
}

void Peek::OnCardMoved(const gfx::Rect& bounds, bool done) {
  // The page's dialogs show at the card's top.
  NotifyPositionRequiresUpdate();
  PrefService* prefs = browser_->GetProfile()->GetPrefs();
  if (done && prefs->GetBoolean(prefs::kPeekRememberBounds)) {
    prefs->SetDict(prefs::kPeekBounds, base::DictValue()
                                           .Set("x", bounds.x())
                                           .Set("y", bounds.y())
                                           .Set("width", bounds.width())
                                           .Set("height", bounds.height()));
  }
}

void Peek::StopFollowing() {
  content_area_observation_.Reset();
  browser_widget_observation_.Reset();
  active_tab_watcher_.reset();
  source_tab_ = nullptr;
}

void Peek::FocusActiveTab() {
  if (BrowserView* browser_view = GetBrowserView(browser_)) {
    if (content::WebContents* active = browser_view->GetActiveWebContents()) {
      active->Focus();
    }
  }
}

void Peek::Teardown() {
  NotifyDialogHostDestroying();
  card_had_focus_ = false;
  StopFollowing();
  widget_observation_.Reset();
  peek_view_ = nullptr;
  if (web_view_) {
    web_view_->SetWebContents(nullptr);
    web_view_ = nullptr;
  }
  if (widget_) {
    if (!widget_->IsClosed()) {
      widget_->Hide();
    }
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(widget_));
    // After the widget (tasks run in order).
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(widget_delegate_));
  }
  // Back to the page underneath.
  FocusActiveTab();
}

void Peek::OnActiveTabChanged(const tabs::TabInterface* tab) {
  // Also called with the current tab when the watcher starts.
  if (tab != source_tab_) {
    Close();
  }
}

content::WebContents* Peek::OpenURLFromTab(
    content::WebContents* source,
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>
        navigation_handle_callback) {
  // Plain clicks, and Option+clicks, stay in the card.
  if (params.disposition == WindowOpenDisposition::kCurrentTab ||
      params.disposition == WindowOpenDisposition::kSaveToDisk) {
    content::NavigationController::LoadURLParams load(params);
    if (params.disposition == WindowOpenDisposition::kSaveToDisk) {
      load.frame_tree_node_id = content::FrameTreeNodeId();
    }
    base::WeakPtr<content::NavigationHandle> handle =
        source->GetController().LoadURLWithParams(load);
    if (handle && navigation_handle_callback) {
      std::move(navigation_handle_callback).Run(*handle);
    }
    return source;
  }
  // New tabs and windows open in the window, as from the tab underneath.
  NavigateParams navigate(browser_, params.url, params.transition);
  navigate.FillNavigateParamsFromOpenURLParams(params);
  navigate.source_contents = nullptr;
  base::WeakPtr<content::NavigationHandle> handle = Navigate(&navigate);
  if (handle && navigation_handle_callback) {
    std::move(navigation_handle_callback).Run(*handle);
  }
  return navigate.navigated_or_inserted_contents;
}

content::WebContents* Peek::AddNewContents(
    content::WebContents* source,
    std::unique_ptr<content::WebContents> new_contents,
    const GURL& target_url,
    WindowOpenDisposition disposition,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture,
    bool* was_blocked) {
  // Pop-ups and window.open() open in the window.
  return chrome::AddWebContents(browser_, nullptr, std::move(new_contents),
                                target_url, disposition, window_features);
}

void Peek::CloseContents(content::WebContents* source) {
  PostAction(&Peek::Close);
}

content::KeyboardEventProcessingResult Peek::PreHandleKeyboardEvent(
    content::WebContents* source,
    const input::NativeWebKeyboardEvent& event) {
  if (IsKeyDown(event, ui::VKEY_W, kCommandKey)) {
    PostAction(&Peek::Close);
    return content::KeyboardEventProcessingResult::HANDLED;
  }
  if (IsKeyDown(event, ui::VKEY_O, kCommandKey)) {
    PostAction(&Peek::OpenAsEntry);
    return content::KeyboardEventProcessingResult::HANDLED;
  }
  // The window's own shortcuts (Cmd+T, Cmd+L, ...) as from the tab.
  BrowserView* browser_view = GetBrowserView(browser_);
  return browser_view ? browser_view->PreHandleKeyboardEvent(event)
                      : content::KeyboardEventProcessingResult::NOT_HANDLED;
}

bool Peek::HandleKeyboardEvent(content::WebContents* source,
                               const input::NativeWebKeyboardEvent& event) {
  // After the page, which may use Esc itself.
  if (IsKeyDown(event, ui::VKEY_ESCAPE, 0)) {
    PostAction(&Peek::Close);
    return true;
  }
  BrowserView* browser_view = GetBrowserView(browser_);
  return browser_view && browser_view->HandleKeyboardEvent(event);
}

void Peek::RunFileChooser(content::RenderFrameHost* render_frame_host,
                          scoped_refptr<content::FileSelectListener> listener,
                          const blink::mojom::FileChooserParams& params) {
  FileSelectHelper::RunFileChooser(render_frame_host, std::move(listener),
                                   params);
}

void Peek::EnumerateDirectory(
    content::WebContents* web_contents,
    scoped_refptr<content::FileSelectListener> listener,
    const base::FilePath& path) {
  FileSelectHelper::EnumerateDirectory(web_contents, std::move(listener),
                                       path);
}

void Peek::RequestMediaAccessPermission(
    content::WebContents* web_contents,
    const content::MediaStreamRequest& request,
    content::MediaResponseCallback callback) {
  MediaCaptureDevicesDispatcher::GetInstance()->ProcessMediaAccessRequest(
      web_contents, request, std::move(callback), nullptr);
}

bool Peek::CheckMediaAccessPermission(
    content::RenderFrameHost* render_frame_host,
    const url::Origin& security_origin,
    blink::mojom::MediaStreamType type) {
  return MediaCaptureDevicesDispatcher::GetInstance()
      ->CheckMediaAccessPermission(render_frame_host, security_origin, type);
}

void Peek::SetDialogDelegate(content::WebContents* contents, bool peek) {
  auto* dialogs =
      web_modal::WebContentsModalDialogManager::FromWebContents(contents);
  if (!dialogs) {
    return;
  }
  if (peek) {
    dialogs->SetDelegate(this);
  } else if (dialogs->delegate() == this) {
    dialogs->SetDelegate(nullptr);
  }
}

void Peek::NotifyDialogHostDestroying() {
  for (web_modal::ModalDialogHostObserver& observer : dialog_observers_) {
    observer.OnHostDestroying();
  }
  dialog_observers_.Clear();
}

void Peek::SetWebContentsBlocked(content::WebContents* web_contents,
                                 bool blocked) {
  // Input works again in the page once its dialog goes.
  if (!blocked && IsShowing() && web_contents == contents_.get()) {
    web_contents->Focus();
  }
}

web_modal::WebContentsModalDialogHost* Peek::GetWebContentsModalDialogHost(
    content::WebContents* web_contents) {
  return this;
}

bool Peek::IsWebContentsVisible(content::WebContents* web_contents) {
  return IsShowing() && web_contents == contents_.get();
}

gfx::NativeView Peek::GetHostView() const {
  return widget_ ? widget_->GetNativeView() : gfx::NativeView();
}

gfx::Point Peek::GetDialogPosition(const gfx::Size& size) {
  // Centered at the card's top, as a tab's dialogs at the content area's.
  if (!peek_view_) {
    return gfx::Point();
  }
  const gfx::Rect card = peek_view_->card()->bounds();
  return gfx::Point(card.x() + std::max(0, (card.width() - size.width()) / 2),
                    card.y());
}

gfx::Size Peek::GetMaximumDialogSize() {
  return peek_view_ ? peek_view_->card()->size() : gfx::Size();
}

void Peek::AddObserver(web_modal::ModalDialogHostObserver* observer) {
  dialog_observers_.AddObserver(observer);
}

void Peek::RemoveObserver(web_modal::ModalDialogHostObserver* observer) {
  dialog_observers_.RemoveObserver(observer);
}

void Peek::NotifyPositionRequiresUpdate() {
  for (web_modal::ModalDialogHostObserver& observer : dialog_observers_) {
    observer.OnPositionRequiresUpdate();
  }
}

void Peek::ActivateCard() {
  if (IsShowing() && !widget_->IsClosed()) {
    widget_->Activate();
  }
}

void Peek::OnWidgetActivationChanged(views::Widget* widget, bool active) {
  if (widget == widget_.get()) {
    ++card_focus_changes_;
    if (active) {
      card_had_focus_ = true;
      return;
    }
    // Still true for the rest of this event: the window taking the focus
    // from the card in it is a click on the rest of the window.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<Peek> peek, int changes) {
                         if (peek && peek->card_focus_changes_ == changes) {
                           peek->card_had_focus_ = false;
                         }
                       },
                       weak_factory_.GetWeakPtr(), card_focus_changes_));
    return;
  }
  if (!active || closing_) {
    return;
  }
  // A click on the rest of the window (the sidebar, the frame) takes the
  // focus from the card: Peek closes. The window getting the focus back from
  // another app or a system dialog (Windows Hello after a passkey, issue #24)
  // gives it back to the card instead. Peek's own bubbles and dialogs don't
  // activate the window.
  if (card_had_focus_) {
    PostAction(&Peek::Close);
  } else {
    PostAction(&Peek::ActivateCard);
  }
}

void Peek::OnWidgetDestroying(views::Widget* widget) {
  // Peek's widget closed by the system, or the window's going away: no time
  // for an animation.
  FinishClose();
}

void Peek::OnViewBoundsChanged(views::View* observed_view) {
  UpdateBounds();
}

void Peek::OnViewIsDeleting(views::View* observed_view) {
  content_area_observation_.Reset();
  FinishClose();
}

void Peek::NavigationStateChanged(content::WebContents* source,
                                  content::InvalidateTypes changed_flags) {
  if (peek_view_ && source == contents_.get()) {
    if (changed_flags &
        (content::INVALIDATE_TYPE_URL | content::INVALIDATE_TYPE_TITLE)) {
      peek_view_->UpdateTitle(source);
    } else {
      // Back and Forward follow the history (a load's end, a same-page
      // navigation).
      peek_view_->UpdateNavigation(source);
    }
  }
}

void PeekOrDownload(BrowserWindowInterface* browser,
                    content::WebContents* source,
                    const content::OpenURLParams& params) {
  Peek* peek = browser->GetType() == BrowserWindowInterface::TYPE_NORMAL
                   ? Peek::From(browser)
                   : nullptr;
  if (peek && params.url.SchemeIsHTTPOrHTTPS() && !params.post_data) {
    peek->Open(source, params);
    return;
  }
  DownloadLink(source, params);
}

namespace peek {

void AppendLinkContextMenuItem(BrowserWindowInterface* browser,
                               content::WebContents* source,
                               const GURL& link,
                               ui::SimpleMenuModel* model) {
  if (!browser || browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !Peek::From(browser) || !link.SchemeIsHTTPOrHTTPS() ||
      !tabs::TabInterface::MaybeGetFromContents(source)) {
    return;
  }
  model->AddItemWithStringId(kOpenLinkInPeekContextCommand,
                             IDS_COMPASS_CONTEXT_MENU_OPEN_LINK_IN_PEEK);
}

void OpenLinkFromContextMenu(BrowserWindowInterface* browser,
                             content::WebContents* source,
                             const content::OpenURLParams& params) {
  if (Peek* peek = browser ? Peek::From(browser) : nullptr) {
    peek->Open(source, params);
  }
}

}  // namespace peek

content::WebContents* MaybePeekNewContents(
    BrowserWindowInterface* browser,
    content::WebContents* source,
    std::unique_ptr<content::WebContents>& new_contents,
    WindowOpenDisposition disposition,
    bool user_gesture) {
  if (!source || !user_gesture ||
      disposition != WindowOpenDisposition::kNewForegroundTab ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return nullptr;
  }
  Peek* peek = Peek::From(browser);
  WindowFeatures* features = WindowFeatures::From(browser);
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(source);
  if (!peek || !features || !tab || features->is_parking_window() ||
      features->is_switching()) {
    return nullptr;
  }
  TabStripBridge& bridge = features->tab_strip_bridge();
  const SidebarNode* node = bridge.GetNode(tab);
  if (!node || !bridge.IsPinned(node)) {
    return nullptr;
  }
  content::WebContents* contents = new_contents.get();
  peek->Adopt(source, std::move(new_contents));
  return contents;
}

bool HandlePeekCommand(BrowserWindowInterface* browser, int id) {
  Peek* peek = Peek::From(browser);
  if (!peek || !peek->IsShowing()) {
    return false;
  }
  switch (id) {
    case IDC_CLOSE_TAB:
      peek->Close();
      return true;
    case IDC_OPEN_FILE:
      peek->OpenAsEntry();
      return true;
    case IDC_COPY_URL:
      peek->CopyLink();
      return true;
    default:
      return false;
  }
}

}  // namespace compass
