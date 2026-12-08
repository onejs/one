import SwiftUI
import UIKit

// the remote image behind iOS.Image's uri. SwiftUI's AsyncImage stays custom content
// in a toolbar, while a view that draws the SDK's Image(uiImage:) becomes the bar item's
// image (the Duo's edge dock takes it into its pill), so the bytes load here and the
// view draws Image(uiImage:). mounted views own their loader even if the shared
// cache evicts it.
final class OneNativeRemoteImageLoader: ObservableObject {
  private static let decodedBudget = 64 * 1024 * 1024
  private static let cache: NSCache<NSString, OneNativeRemoteImageLoader> = {
    let cache = NSCache<NSString, OneNativeRemoteImageLoader>()
    cache.totalCostLimit = decodedBudget
    cache.countLimit = 128
    return cache
  }()
  private static let decodeQueue = DispatchQueue(
    label: "one.ios.remote-image.decode", qos: .userInitiated, attributes: .concurrent)

  static func loader(_ uri: String) -> OneNativeRemoteImageLoader {
    if let hit = cache.object(forKey: uri as NSString) { return hit }
    let loader = OneNativeRemoteImageLoader(uri)
    cache.setObject(loader, forKey: uri as NSString, cost: uri.utf8.count)
    return loader
  }

  static func prefetch(_ uri: String) {
    guard !uri.isEmpty, URL(string: uri) != nil else { return }
    _ = loader(uri)
  }

  @Published private(set) var image: UIImage?

  private init(_ uri: String) {
    guard let url = URL(string: uri) else {
      preconditionFailure("iOS.Image uri is not a URL: \(uri)")
    }
    if url.isFileURL || url.scheme == "data" {
      Self.decodeQueue.async { [weak self] in
        guard self != nil else { return }
        let data = try? Data(contentsOf: url)
        let raw = data.flatMap { UIImage(data: $0) }
        let prepared = raw?.preparingForDisplay() ?? raw
        DispatchQueue.main.async { [weak self] in
          self?.finish(prepared, uri: uri)
        }
      }
      return
    }
    URLSession.shared.dataTask(with: url) { [weak self] data, _, _ in
      Self.decodeQueue.async { [weak self] in
        guard self != nil else { return }
        let raw = data.flatMap { UIImage(data: $0) }
        let prepared = raw?.preparingForDisplay() ?? raw
        DispatchQueue.main.async { [weak self] in
          self?.finish(prepared, uri: uri)
        }
      }
    }.resume()
  }

  private func finish(_ image: UIImage?, uri: String) {
    let key = uri as NSString
    if Self.cache.object(forKey: key) === self {
      let cost = image?.cgImage.map { $0.bytesPerRow * $0.height * 2 + uri.utf8.count }
      // updating the same cached object leaves its original cost in place.
      Self.cache.removeObject(forKey: key)
      if let cost, cost <= Self.decodedBudget {
        Self.cache.setObject(self, forKey: key, cost: cost)
      }
    }
    self.image = image
  }
}

// a clear image holds the bar item's place while the bytes load, so the bar takes the
// item as an image from its first frame and only its pixels change when the load lands.
private let loadingImage = UIGraphicsImageRenderer(size: CGSize(width: 1, height: 1)).image { _ in }

// fills the frame it is given, like a React Native Image's default cover resize mode. it
// keeps the image's own colors where a bar would template it, unless it is drawn as a
// template for the bar to tint.
struct OneNativeRemoteImage: View {
  @ObservedObject private var loader: OneNativeRemoteImageLoader
  private let template: Bool

  init(uri: String, template: Bool) {
    loader = .loader(uri)
    self.template = template
  }

  var body: some View {
    Image(uiImage: loader.image ?? loadingImage)
      .renderingMode(template ? .template : .original).resizable().scaledToFill()
  }
}
