// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/context_menu/context_menu_icons.h"

#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "compass/browser/ui/easels/easel_context_menu.h"
#include "compass/browser/ui/text_from_image/text_from_image_menu.h"
#include "compass/browser/ui/views/peek/peek_context_menu.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/menus/simple_menu_model.h"

namespace compass {

namespace {

const gfx::VectorIcon* GetIcon(int command_id) {
  switch (command_id) {
    // The page.
    case IDC_BACK:
      return &vector_icons::kArrowBackIcon;
    case IDC_FORWARD:
      return &vector_icons::kArrowForwardIcon;
    case IDC_RELOAD:
    case IDC_CONTENT_CONTEXT_RELOADFRAME:
      return &vector_icons::kRefreshIcon;
    case IDC_SAVE_PAGE:
      return &kFileSaveIcon;
    case IDC_PRINT:
      return &vector_icons::kPrintIcon;
    case IDC_VIEW_SOURCE:
    case IDC_CONTENT_CONTEXT_VIEWFRAMESOURCE:
    case IDC_CONTENT_CONTEXT_INSPECTELEMENT:
    case IDC_CONTENT_CONTEXT_INSPECTBACKGROUNDPAGE:
      return &vector_icons::kCodeIcon;
    case IDC_SEND_TAB_TO_SELF:
      return &vector_icons::kDevicesIcon;
    case IDC_QRCODE_GENERATOR:
    case IDC_CONTENT_CONTEXT_GENERATE_QR_CODE:
      return &kQrCodeIcon;
    case IDC_ROUTE_MEDIA:
      return &vector_icons::kCastIcon;
    case IDC_CONTENT_CONTEXT_OPEN_IN_READING_MODE:
      return &kMenuBookIcon;
    case IDC_CONTENT_CONTEXT_TRANSLATE:
    case IDC_CONTENT_CONTEXT_PARTIAL_TRANSLATE:
      return &vector_icons::kGlobeIcon;

    // Links.
    case IDC_CONTENT_CONTEXT_OPENLINKNEWTAB:
    case IDC_CONTENT_CONTEXT_GOTOURL:
    case IDC_CONTENT_CONTEXT_OPENIMAGENEWTAB:
    case IDC_CONTENT_CONTEXT_OPEN_ORIGINAL_IMAGE_NEW_TAB:
    case IDC_CONTENT_CONTEXT_OPENAVNEWTAB:
      return &kOpenInNewIcon;
    case IDC_CONTENT_CONTEXT_OPENLINKNEWWINDOW:
      return &kNewWindowIcon;
    case IDC_CONTENT_CONTEXT_OPENLINKOFFTHERECORD:
      return &kIncognitoIcon;
    case IDC_CONTENT_CONTEXT_SAVELINKAS:
    case IDC_CONTENT_CONTEXT_SAVEIMAGEAS:
    case IDC_CONTENT_CONTEXT_SAVEAVAS:
    case IDC_CONTENT_CONTEXT_SAVEVIDEOFRAMEAS:
    case IDC_CONTENT_CONTEXT_SAVEPLUGINAS:
      return &vector_icons::kDownloadIcon;
    case IDC_CONTENT_CONTEXT_COPYLINKLOCATION:
    case IDC_CONTENT_CONTEXT_COPYIMAGELOCATION:
    case IDC_CONTENT_CONTEXT_COPYAVLOCATION:
    case IDC_CONTENT_CONTEXT_COPYLINKTOTEXT:
    case IDC_CONTENT_CONTEXT_RESHARELINKTOTEXT:
      return &vector_icons::kLinkIcon;

    // Text and images.
    case IDC_CONTENT_CONTEXT_COPY:
    case IDC_CONTENT_CONTEXT_COPYLINKTEXT:
    case IDC_CONTENT_CONTEXT_COPYIMAGE:
    case IDC_CONTENT_CONTEXT_COPYVIDEOFRAME:
      return &vector_icons::kContentCopyIcon;
    case IDC_CONTENT_CONTEXT_CUT:
      return &kContentCutIcon;
    case IDC_CONTENT_CONTEXT_PASTE:
    case IDC_CONTENT_CONTEXT_PASTE_AND_MATCH_STYLE:
      return &vector_icons::kContentPasteIcon;
    case IDC_CONTENT_CONTEXT_UNDO:
      return &vector_icons::kUndoIcon;
    case IDC_CONTENT_CONTEXT_SEARCHWEBFOR:
    case IDC_CONTENT_CONTEXT_SEARCHWEBFORNEWTAB:
    case IDC_CONTENT_CONTEXT_SEARCHWEBFORIMAGE:
    case IDC_CONTENT_CONTEXT_SEARCHWEBFORVIDEOFRAME:
      return &vector_icons::kSearchIcon;
    case IDC_CONTENT_CONTEXT_EMOJI:
    case IDC_CONTENT_CONTEXT_DICTATION:
      return &vector_icons::kKeyboardIcon;
    case IDC_CONTENT_CONTEXT_LOAD_IMAGE:
      return &kImageIcon;

    // Audio and video.
    case IDC_CONTENT_CONTEXT_PICTUREINPICTURE:
      return &vector_icons::kPictureInPictureAltIcon;

    // Compass's own.
    case easels::kCaptureToEaselContextCommand:
    case easels::kCaptureScreenshotContextCommand:
      return &kImageIcon;
    case peek::kOpenLinkInPeekContextCommand:
      return &vector_icons::kVisibilityIcon;
    case text_from_image::kCopyTextFromImageContextCommand:
      return &vector_icons::kTextSelectEndIcon;
  }
  return nullptr;
}

}  // namespace

void AddContextMenuIcons(ui::SimpleMenuModel* model) {
  for (size_t i = 0; i < model->GetItemCount(); ++i) {
    const ui::MenuModel::ItemType type = model->GetTypeAt(i);
    if (type == ui::MenuModel::TYPE_SEPARATOR ||
        type == ui::MenuModel::TYPE_TITLE || !model->GetIconAt(i).IsEmpty()) {
      continue;
    }
    if (const gfx::VectorIcon* icon = GetIcon(model->GetCommandIdAt(i))) {
      model->SetIcon(i, ui::ImageModel::FromVectorIcon(
                            *icon, ui::kColorMenuIcon,
                            ui::SimpleMenuModel::kDefaultIconSize));
    }
  }
}

}  // namespace compass
