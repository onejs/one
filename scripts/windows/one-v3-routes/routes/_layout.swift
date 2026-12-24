import SwiftUI

public struct RouteLayout: View {
  @Environment(LayoutRouteContext.self) private var route

  public var body: some View {
    VStack(spacing: 0) {
      Text("Native root layout")
        .font(.headline)
        .padding(.top, 64)
        .padding()
      OneSlot()
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }
  }
}
