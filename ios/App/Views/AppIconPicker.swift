// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import SwiftUI
import UIKit

private struct AppIconChoice: Identifiable {
  let id: String
  let title: LocalizedStringResource

  // UIKit uses nil to restore the primary Icon Composer icon.
  var alternateName: String? { id == "default" ? nil : "Compass-\(id)" }

  static let all: [AppIconChoice] = [
    .init(id: "default", title: "Default"),
    .init(id: "aquarium", title: "Aquarium"),
    .init(id: "brackets", title: "Brackets"),
    .init(id: "candy", title: "Candy"),
    .init(id: "chalk", title: "Chalk"),
    .init(id: "colorful", title: "Colorful"),
    .init(id: "fluted-glass", title: "Fluted Glass"),
    .init(id: "ink", title: "Ink"),
    .init(id: "midnight", title: "Midnight"),
    .init(id: "monochrome", title: "Monochrome"),
    .init(id: "neon", title: "Neon"),
    .init(id: "pixel-cat", title: "Pixel Cat"),
    .init(id: "schoolbook", title: "Schoolbook"),
  ]
}

/// All iPad windows share one icon. UIKit keeps the choice across launches.
@MainActor @Observable
private final class AppIconSelection {
  static let shared = AppIconSelection()
  private(set) var name = UIApplication.shared.alternateIconName
  private(set) var changing = false

  var current: AppIconChoice? {
    AppIconChoice.all.first { $0.alternateName == name }
  }

  func select(_ icon: AppIconChoice) async throws {
    guard !changing, name != icon.alternateName else { return }
    changing = true
    defer { changing = false }
    try await UIApplication.shared.setAlternateIconName(icon.alternateName)
    name = UIApplication.shared.alternateIconName
  }
}

struct AppIconSettingsLink: View {
  var body: some View {
    if UIApplication.shared.supportsAlternateIcons {
      NavigationLink { AppIconPicker() } label: {
        HStack {
          SettingsLabel("App Icon", "icon.palette", .indigo)
          Spacer()
          if let current = AppIconSelection.shared.current {
            Text(current.title).foregroundStyle(.secondary)
          }
        }
      }
      .accessibilityIdentifier("SettingsAppIcon")
    }
  }
}

private struct AppIconPicker: View {
  private let selection = AppIconSelection.shared
  @State private var failed = false
  @ScaledMetric(relativeTo: .subheadline) private var columnWidth: CGFloat = 96

  var body: some View {
    ScrollView {
      LazyVGrid(columns: [GridItem(.adaptive(minimum: columnWidth), spacing: 12, alignment: .top)], spacing: 24) {
        ForEach(AppIconChoice.all) { icon in
          choice(icon, selected: selection.name == icon.alternateName)
        }
      }
      .padding(.horizontal, 16)
      .padding(.vertical, 24)
      .disabled(selection.changing)
    }
    .navigationTitle("App Icon")
    .navigationBarTitleDisplayMode(.inline)
    .alert("Couldn't Change the App Icon", isPresented: $failed) {
      Button("OK", role: .cancel) {}
    }
  }

  private func choice(_ icon: AppIconChoice, selected: Bool) -> some View {
    let shape = RoundedRectangle(cornerRadius: 18, style: .continuous)
    return Button {
      Task {
        do {
          try await selection.select(icon)
        } catch {
          failed = true
        }
      }
    } label: {
      VStack(spacing: 12) {
        Image(decorative: "preview-\(icon.id)")
          .resizable()
          .frame(width: 76, height: 76)
          .clipShape(shape)
          .overlay { shape.strokeBorder(.primary.opacity(0.1), lineWidth: 1) }
          .overlay {
            if selected {
              shape.inset(by: -5).stroke(Color.accentColor, lineWidth: 3)
            }
          }
          .overlay(alignment: .bottomTrailing) {
            if selected {
              Icon("icon.check-circle.fill")
                .font(.title3)
                .foregroundStyle(Color.accentColor)
                .background(.white, in: Circle())
                .padding(2)
                .background(.background, in: Circle())
                .offset(x: 7, y: 7)
            }
          }
        Text(icon.title)
          .font(.subheadline)
          .fontWeight(selected ? .semibold : .regular)
          .multilineTextAlignment(.center)
          .fixedSize(horizontal: false, vertical: true)
      }
      .frame(maxWidth: .infinity)
      .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
    .accessibilityLabel(Text(icon.title))
    .accessibilityAddTraits(selected ? .isSelected : [])
    .accessibilityIdentifier("AppIcon-\(icon.id)")
  }
}
