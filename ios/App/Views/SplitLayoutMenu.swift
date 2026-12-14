// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
import SwiftUI

/// A split's Layout submenu (docs/design/sidebar.md, "Split layouts"): side
/// by side, stacked, or a grid of three or four panes. Picking one makes
/// the panes' sizes equal. Wide windows only: the phone lays panes out by
/// itself (`AppModel.paneLayout`).
struct SplitLayoutMenu: View {
  @Environment(AppModel.self) private var app
  let split: SidebarNode

  var body: some View {
    Menu {
      Picker(selection: Binding(
        get: { app.chosenLayout(split) },
        set: { layout in withAnimation(.snappy) { app.store.setSplitLayout(split, layout) } }
      )) {
        Label(
          String(localized: "Side by Side", comment: "Split layout menu: the panes in a row."),
          systemImage: "rectangle.split.2x1"
        ).tag(SplitLayout.sideBySide)
        Label(
          String(localized: "Stacked", comment: "Split layout menu: the panes one above the other."),
          systemImage: "rectangle.split.1x2"
        ).tag(SplitLayout.stacked)
        if split.children.filter(\.isPhoneVisible).count >= 3 {
          Label(String(localized: "Grid"), systemImage: "rectangle.split.2x2").tag(SplitLayout.grid)
        }
      } label: {
        EmptyView()
      }
      .pickerStyle(.inline)
    } label: {
      Label(
        String(localized: "Layout", comment: "Menu of a split: how its panes are laid out (side by side, stacked, grid)."),
        systemImage: "rectangle.3.group")
    }
  }
}
