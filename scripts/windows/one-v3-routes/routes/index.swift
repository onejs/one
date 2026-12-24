import SwiftUI

public struct Home: View {
  @Environment(IndexRouteContext.self) private var route
  public var body: some View {
    VStack(spacing: 24) {
      Text("Swift home").font(.title)
      Button("Open Swift settings") { route.router.push(.settings) }
      Button("Push TypeScript route") { route.router.push(.typescript) }
    }
    .frame(maxWidth: .infinity, maxHeight: .infinity)
    .navigationTitle("Home")
  }
}
