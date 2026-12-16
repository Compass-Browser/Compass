// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_CORNER_RADIUS_H_
#define COMPASS_BROWSER_UI_VIEWS_CORNER_RADIUS_H_

// The corner radius scale (docs/design/corner-radius.md), as
// the pages have it in resources/sidebar/radius.css. Nested, the inner
// radius is the outer one minus the gap. A pill, switch or round button
// takes half its height.
namespace compass::radius {

// Keycaps, badges, checkboxes, small buttons (24 DIP or less) inside a
// control.
inline constexpr int kXs = 4;
// Buttons, fields, rows, menu items, icon buttons, controls under about
// 40 DIP high.
inline constexpr int kSm = 8;
// Cards, groups, popups, tiles, toasts, menus, segmented-control tracks,
// the page's card.
inline constexpr int kMd = 12;
// Windows, large dialogs and cards.
inline constexpr int kLg = 20;

}  // namespace compass::radius

#endif  // COMPASS_BROWSER_UI_VIEWS_CORNER_RADIUS_H_
