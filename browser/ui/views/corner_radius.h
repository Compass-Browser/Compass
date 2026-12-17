// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_CORNER_RADIUS_H_
#define COMPASS_BROWSER_UI_VIEWS_CORNER_RADIUS_H_

#include "compass/third_party/compass_ui/generated/cpp/compass_ui/tokens.h"

// The corner radius scale (docs/design/corner-radius.md): Compass UI's
// tokens (third_party/compass_ui, tokens/tokens.json), as the pages have
// them in --radius-xs ... --radius-full. Nested, the inner radius is the
// outer one minus the gap. A pill, switch or round button takes half its
// height.
namespace compass::radius {

// Keycaps, badges, checkboxes, small buttons (24 DIP or less) inside a
// control.
inline constexpr int kXs = compass_ui::radius::kXs;
// Buttons, fields, rows, menu items, icon buttons, controls under about
// 40 DIP high.
inline constexpr int kSm = compass_ui::radius::kSm;
// Cards, groups, popups, tiles, toasts, menus, segmented-control tracks,
// the page's card.
inline constexpr int kMd = compass_ui::radius::kMd;
// Windows, large dialogs and cards.
inline constexpr int kLg = compass_ui::radius::kLg;

}  // namespace compass::radius

#endif  // COMPASS_BROWSER_UI_VIEWS_CORNER_RADIUS_H_
