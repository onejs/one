import SwiftUI
#if !arch(wasm64)
import QuartzCore
#if os(iOS)
import UIKit
private typealias SourceView = UIView
#elseif os(macOS)
import AppKit
private typealias SourceView = NSView
#endif

@MainActor private final class LayerSource: ObservableObject {
  weak var view: SourceView?
  @Published private(set) var frame: (image: CGImage, date: Date)?
  private var link: CADisplayLink?
  #if os(iOS)
  private var renderer: UIGraphicsImageRenderer?
  private var renderSize = CGSize.zero
  private var renderScale: CGFloat = 0
  #endif

  func start() {
    guard link == nil, let view else { return }
    #if os(iOS)
    let clock = CADisplayLink(target: self, selector: #selector(sample))
    #else
    let clock = view.displayLink(target: self, selector: #selector(sample))
    #endif
    clock.add(to: .main, forMode: .common)
    link = clock
  }

  func stop() {
    link?.invalidate()
    link = nil
  }

  @objc private func sample() {
    if let pixels = image() { frame = (pixels, Date()) }
  }

  private func image() -> CGImage? {
    guard let view, let window = view.window, !view.bounds.isEmpty else { return nil }
    #if os(iOS)
    let scale = window.screen.scale
    if renderSize != view.bounds.size || renderScale != scale {
      let format = UIGraphicsImageRendererFormat()
      format.scale = scale
      renderSize = view.bounds.size
      renderScale = scale
      renderer = UIGraphicsImageRenderer(bounds: view.bounds, format: format)
    }
    return renderer?.image { _ in
      view.drawHierarchy(in: view.bounds, afterScreenUpdates: false)
    }.cgImage
    #else
    guard let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { return nil }
    view.cacheDisplay(in: view.bounds, to: bitmap)
    return bitmap.cgImage
    #endif
  }
}

#if os(iOS)
private struct LayerContent<Content: View>: UIViewControllerRepresentable {
  let source: LayerSource
  let content: Content
  func makeUIViewController(context: Context) -> UIHostingController<Content> {
    let host = UIHostingController(rootView: content)
    host.safeAreaRegions = []
    source.view = host.view
    return host
  }
  func updateUIViewController(_ host: UIHostingController<Content>, context: Context) {
    host.rootView = content
  }
}
#elseif os(macOS)
private struct LayerContent<Content: View>: NSViewControllerRepresentable {
  let source: LayerSource
  let content: Content
  func makeNSViewController(context: Context) -> NSHostingController<Content> {
    let host = NSHostingController(rootView: content)
    source.view = host.view
    return host
  }
  func updateNSViewController(_ host: NSHostingController<Content>, context: Context) {
    host.rootView = content
  }
}
#endif

private struct LayerOutput: View {
  @ObservedObject var source: LayerSource
  let shader: (Date) -> Shader
  let maxSampleOffset: CGSize
  var body: some View {
    GeometryReader { geometry in
      if let frame = source.frame {
        Image(decorative: frame.image, scale: 1)
          .resizable().frame(width: geometry.size.width, height: geometry.size.height)
          .layerEffect(shader(frame.date), maxSampleOffset: maxSampleOffset)
      }
    }
    .allowsHitTesting(false).accessibilityHidden(true)
    .onAppear { source.start() }
    .onDisappear { source.stop() }
  }
}
#endif

struct LiveLayer<Content: View>: View {
  let shader: (Date) -> Shader
  let maxSampleOffset: CGSize
  let content: Content
  #if !arch(wasm64)
  @State private var source = LayerSource()
  #endif

  init(maxSampleOffset: CGSize, shader: @escaping (Date) -> Shader, @ViewBuilder content: () -> Content) {
    self.maxSampleOffset = maxSampleOffset
    self.shader = shader
    self.content = content()
  }

  var body: some View {
    #if arch(wasm64)
    TimelineView(.animation) { frame in
      content.layerEffect(shader(frame.date), maxSampleOffset: maxSampleOffset)
    }
    #else
    LayerContent(source: source, content: content)
      .overlay { LayerOutput(source: source, shader: shader, maxSampleOffset: maxSampleOffset) }
    #endif
  }
}
