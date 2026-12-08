import SwiftUI

public struct WaveLab: View {
  @State private var strength = 0.42
  @State private var mode = 0
  @State private var preset = ""
  @State private var trails = true
  @State private var palette = Palette.lagoon
  @State private var saved = ""
  @State private var start = Date()
  @State private var touch = CGPoint.zero
  @State private var touched = Date.distantPast

  private enum Palette: String, CaseIterable {
    case lagoon = "Lagoon", iris = "Iris", coral = "Coral"

    var color: Color {
      switch self {
      case .lagoon: .mint
      case .iris: .purple
      case .coral: .orange
      }
    }
  }

  private let modes = ["Wave", "Fog", "Both"]

  public var body: some View {
    ZStack(alignment: .bottom) {
      LiveLayer(maxSampleOffset: CGSize(width: 15, height: 20), shader: { date in
        ShaderLibrary.default.waveLab(
          .float(date.timeIntervalSince(start)), .float(strength), .float(Float(mode)),
          .float2(touch), .float(min(3, date.timeIntervalSince(touched))), .float(trails ? 1.0 : 0.0),
          .color(palette.color)
        )
      }) {
        ScrollView {
          VStack(alignment: .leading, spacing: 20) {
            Text("Wave Lab").font(.largeTitle.bold())
            TextField("Preset name", text: $preset).textFieldStyle(.roundedBorder)
            Toggle("Trails", isOn: $trails)
            HStack {
              Text("Strength").bold()
              Spacer()
              Text("\(Int((strength * 100).rounded()))%").monospacedDigit()
            }
            Slider(value: $strength)
            Picker("Palette", selection: $palette) {
              ForEach(Palette.allCases, id: \.self) { Text($0.rawValue).tag($0) }
            }
            Button("Save preset") {
              saved = "\(preset.isEmpty ? "Untitled" : preset) · \(palette.rawValue) · \(Int((strength * 100).rounded()))%"
            }.buttonStyle(.glass)
            Text(saved).font(.footnote)
            ForEach(Palette.allCases, id: \.self) { swatch in
              VStack(alignment: .leading, spacing: 28) {
                Text(swatch.rawValue).font(.title2.bold())
                LinearGradient(colors: [swatch.color, .white], startPoint: .leading, endPoint: .trailing)
                  .frame(height: 16).clipShape(Capsule())
              }
              .frame(maxWidth: .infinity, alignment: .leading)
              .padding().background(swatch.color.opacity(0.5), in: RoundedRectangle(cornerRadius: 18))
            }
          }.padding(24).padding(.bottom, 68)
        }
        .background(Color(red: 0.96, green: 0.95, blue: 0.92))
        .simultaneousGesture(
          DragGesture(minimumDistance: 0).onChanged { event in
            let now = Date()
            if event.translation == .zero || now.timeIntervalSince(touched) >= 0.4 {
              touch = event.location
              touched = now
            }
          }
        )
      }
      HStack {
        ForEach(modes.indices, id: \.self) { index in
          Button(modes[index]) { mode = index }
            .fontWeight(mode == index ? .bold : .regular)
            .padding(.horizontal, 10)
        }
      }.padding(12).glassEffect(.regular, in: Capsule()).padding(.bottom, 8)
    }.preferredColorScheme(.light)
  }
}
