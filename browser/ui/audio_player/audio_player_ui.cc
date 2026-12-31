// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/audio_player/audio_player_ui.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/number_formatting.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tab_modal_confirm_dialog.h"
#include "chrome/browser/ui/tab_modal_confirm_dialog_delegate.h"
#include "chrome/browser/ui/toasts/toast_controller.h"
#include "chrome/browser/ui/toasts/toast_view.h"
#include "chrome/browser/ui/views/chrome_typography.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "compass/media/webkit/browser/widevine_helper_installer.h"
#include "compass/media/webkit/browser/widevine_helper_offer.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_frame_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace compass {

namespace {

// Between the notice's words and its count.
constexpr int kProgressSpacing = 10;

std::u16string Megabytes(int64_t bytes) {
  return base::FormatNumber(bytes / 1'000'000);
}

class DownloadDialog : public TabModalConfirmDialogDelegate {
 public:
  DownloadDialog(content::WebContents* contents,
                 int64_t size,
                 webkit::WidevineHelperUi::AnswerCallback callback)
      : TabModalConfirmDialogDelegate(contents),
        // To the nearest ten: "about 150 MB".
        size_((size + 5'000'000) / 10'000'000 * 10'000'000),
        callback_(std::move(callback)) {}
  ~DownloadDialog() override { Answer(std::nullopt); }

  std::u16string GetTitle() override {
    return l10n_util::GetStringUTF16(IDS_COMPASS_AUDIO_PLAYER_DOWNLOAD_TITLE);
  }
  std::u16string GetDialogMessage() override {
    return l10n_util::GetStringFUTF16(IDS_COMPASS_AUDIO_PLAYER_DOWNLOAD_MESSAGE,
                                      Megabytes(size_));
  }
  std::u16string GetAcceptButtonTitle() override {
    return l10n_util::GetStringUTF16(IDS_COMPASS_AUDIO_PLAYER_DOWNLOAD_ACCEPT);
  }
  std::u16string GetCancelButtonTitle() override {
    return l10n_util::GetStringUTF16(IDS_COMPASS_AUDIO_PLAYER_DOWNLOAD_CANCEL);
  }

 private:
  void OnAccepted() override { Answer(true); }
  void OnCanceled() override { Answer(false); }
  // Esc, or its page was left: not an answer.
  void OnClosed() override { Answer(std::nullopt); }

  void Answer(std::optional<bool> yes) {
    if (callback_) {
      std::move(callback_).Run(yes);
    }
  }

  const int64_t size_;
  webkit::WidevineHelperUi::AnswerCallback callback_;
};

// Upstream's toast, with a count after its words that changes in place.
class AudioPlayerNotice : public ::toasts::ToastView {
  METADATA_HEADER(AudioPlayerNotice, ::toasts::ToastView)

 public:
  AudioPlayerNotice(views::View* anchor,
                    int text_id,
                    const gfx::VectorIcon& icon,
                    std::optional<std::u16string> progress)
      : ToastView(anchor,
                  l10n_util::GetStringUTF16(text_id),
                  icon,
                  /*image_override=*/std::nullopt,
                  /*should_hide_ui_for_fullscreen=*/false,
                  base::DoNothing()),
        progress_(std::move(progress)) {}

  void SetProgress(const std::u16string& progress) {
    if (progress_label_ && progress_label_->GetText() != progress) {
      progress_label_->SetText(progress);
      SizeToContents();
    }
  }

  // ::toasts::ToastView:
  void Init() override {
    ToastView::Init();
    if (!progress_) {
      return;
    }
    auto label =
        std::make_unique<views::Label>(*progress_, CONTEXT_TOAST_BODY_TEXT);
    label->SetEnabledColor(ui::kColorMenuItemForegroundSecondary);
    label->SetAutoColorReadabilityEnabled(false);
    label->SetProperty(views::kMarginsKey,
                       gfx::Insets::TLBR(0, kProgressSpacing, 0, 0));
    // After its icon and words, before its button.
    progress_label_ = AddChildViewAt(std::move(label), 2);
  }

 private:
  const std::optional<std::u16string> progress_;
  raw_ptr<views::Label> progress_label_ = nullptr;
};

BEGIN_METADATA(AudioPlayerNotice)
END_METADATA

class AudioPlayerUi : public webkit::WidevineHelperUi,
                      public views::WidgetObserver {
 public:
  // webkit::WidevineHelperUi:
  void Ask(content::WebContents* contents,
           int64_t size,
           AnswerCallback callback) override {
    TabModalConfirmDialog::Create(
        std::make_unique<DownloadDialog>(contents, size, std::move(callback)),
        contents);
  }

  void ShowProgress(content::WebContents* contents,
                    int64_t received,
                    int64_t total) override {
    const std::u16string progress =
        l10n_util::GetStringFUTF16(IDS_COMPASS_AUDIO_PLAYER_PROGRESS,
                                   Megabytes(received), Megabytes(total));
    if (counting_ && notice_) {
      notice_->SetProgress(progress);
      return;
    }
    // Its window closed: the download goes on without it.
    if (counting_ && received > 0) {
      return;
    }
    counting_ = true;
    Show(contents, IDS_COMPASS_AUDIO_PLAYER_DOWNLOADING,
         vector_icons::kDownloadIcon, progress, IDS_COMPASS_AUDIO_PLAYER_CANCEL,
         base::BindRepeating(
             [] { webkit::WidevineHelperInstaller::Get().Cancel(); }));
  }

  void ShowReady(content::WebContents* contents) override {
    counting_ = false;
    Show(contents, IDS_COMPASS_AUDIO_PLAYER_READY, kCheckIcon, std::nullopt,
         std::nullopt, {});
  }

  void ShowFailed(content::WebContents* contents) override {
    counting_ = false;
    Show(contents, IDS_COMPASS_AUDIO_PLAYER_FAILED, vector_icons::kInfoIcon,
         std::nullopt, IDS_COMPASS_AUDIO_PLAYER_TRY_AGAIN,
         base::BindRepeating(
             [](base::WeakPtr<content::WebContents> contents) {
               if (contents) {
                 webkit::OfferWidevineHelper(contents.get(),
                                             /*user_asked=*/true);
               }
             },
             contents ? contents->GetWeakPtr() : nullptr));
  }

  void Hide() override {
    counting_ = false;
    if (AudioPlayerNotice* notice = notice_) {
      Forget();
      notice->Close(::toasts::ToastCloseReason::kPreempted);
    }
  }

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override { Forget(); }

  ::toasts::ToastView* notice() { return notice_; }

 private:
  // The notice is closing: its widget goes once it has slid out.
  void Forget() {
    notice_ = nullptr;
    widget_observation_.Reset();
    timer_.Stop();
  }

  // In the window of `contents`' tab, instead of the last one. One without
  // a count goes by itself, as a toast does.
  void Show(content::WebContents* contents,
            int text_id,
            const gfx::VectorIcon& icon,
            std::optional<std::u16string> progress,
            std::optional<int> action_id,
            base::RepeatingClosure action) {
    const bool counting = counting_;
    Hide();
    counting_ = counting;
    tabs::TabInterface* tab =
        contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
    BrowserView* window = tab ? BrowserView::GetBrowserViewForBrowser(
                                    tab->GetBrowserWindowInterface())
                              : nullptr;
    if (!window || !window->multi_contents_view()) {
      return;
    }
    auto notice = std::make_unique<AudioPlayerNotice>(
        window->multi_contents_view(), text_id, icon, progress);
    if (action_id) {
      notice->AddActionButton(
          l10n_util::GetStringUTF16(*action_id),
          base::BindRepeating(&AudioPlayerUi::Forget, base::Unretained(this))
              .Then(std::move(action)));
    }
    if (!progress) {
      notice->AddCloseButton(
          base::BindRepeating(&AudioPlayerUi::Forget, base::Unretained(this)));
    }
    notice_ = notice.get();
    views::Widget* widget =
        views::BubbleDialogDelegateView::CreateBubble(std::move(notice));
    notice_->GetBubbleFrameView()->bubble_border()->set_draw_border_stroke(
        false);
    widget_observation_.Observe(widget);
    widget->SetVisibilityChangedAnimationsEnabled(false);
    widget->ShowInactive();
    notice_->AnimateIn();
    if (!progress) {
      timer_.Start(
          FROM_HERE,
          action_id ? ToastController::kToastWithActionTimeout
                    : ToastController::kToastDefaultTimeout,
          base::BindOnce(&AudioPlayerUi::Hide, base::Unretained(this)));
    }
  }

  // The widget's, until it closes.
  raw_ptr<AudioPlayerNotice> notice_ = nullptr;
  bool counting_ = false;
  base::OneShotTimer timer_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
};

AudioPlayerUi& GetUi() {
  static base::NoDestructor<AudioPlayerUi> ui;
  return *ui;
}

}  // namespace

void InstallAudioPlayerUi() {
  webkit::SetWidevineHelperUi(&GetUi());
}

::toasts::ToastView* GetAudioPlayerNoticeForTesting() {
  return GetUi().notice();
}

}  // namespace compass
