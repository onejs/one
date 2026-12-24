import SwiftUI

public struct Settings: View {
  @Environment(SettingsRouteContext.self) private var route

  public var body: some View {
    VStack(spacing: 24) {
      Text("Swift route")
        .font(.title)
      Button("Push TypeScript route") { route.router.push(.typescript) }
      Button("Back") { route.router.back() }
    }
    .frame(maxWidth: .infinity, maxHeight: .infinity)
    .padding()
    .navigationTitle("Settings")
  }
}
