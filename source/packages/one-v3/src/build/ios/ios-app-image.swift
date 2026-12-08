import AppKit
import ImageIO
import UniformTypeIdentifiers

let arguments = CommandLine.arguments
let source = URL(fileURLWithPath: arguments[1])
let output = arguments[2]
let mode = arguments[3]
let background = arguments[4]
let width = Int(arguments[5]) ?? 0
let colorSpace = CGColorSpace(name: CGColorSpace.sRGB)!

func fail(_ message: String) -> Never {
  FileHandle.standardError.write(Data("\(message): \(source.path)\n".utf8))
  exit(1)
}

func load() -> CGImage {
  if let input = CGImageSourceCreateWithURL(source as CFURL, nil),
    let image = CGImageSourceCreateImageAtIndex(input, 0, nil)
  {
    let fields = CGImageSourceCopyPropertiesAtIndex(input, 0, nil) as? [String: Any]
    if (fields?[kCGImagePropertyOrientation as String] as? Int ?? 1) != 1 {
      let options: [CFString: Any] = [
        kCGImageSourceCreateThumbnailFromImageAlways: true,
        kCGImageSourceCreateThumbnailWithTransform: true,
        kCGImageSourceThumbnailMaxPixelSize: max(image.width, image.height),
      ]
      if let oriented = CGImageSourceCreateThumbnailAtIndex(input, 0, options as CFDictionary) {
        return oriented
      }
    }
    return image
  }
  guard let image = NSImage(contentsOf: source),
    let cgImage = image.cgImage(forProposedRect: nil, context: nil, hints: nil)
  else { fail("could not decode image") }
  return cgImage
}

func bitmap(_ width: Int, _ height: Int, _ alpha: CGImageAlphaInfo) -> CGContext {
  guard let buffer = CGContext(
    data: nil, width: width, height: height, bitsPerComponent: 8,
    bytesPerRow: width * 4, space: colorSpace,
    bitmapInfo: CGBitmapInfo.byteOrder32Big.rawValue | alpha.rawValue
  ) else { fail("could not allocate image") }
  return buffer
}

func store(_ image: CGImage, at path: String) {
  let url = URL(fileURLWithPath: path)
  guard let destination = CGImageDestinationCreateWithURL(url as CFURL, UTType.png.identifier as CFString, 1, nil)
  else { fail("could not create PNG") }
  CGImageDestinationAddImage(destination, image, nil)
  if !CGImageDestinationFinalize(destination) { fail("could not write PNG") }
}

let image = load()
let color = UInt32(background.dropFirst(), radix: 16)
if (mode == "icon" || mode == "mac") && (image.width < 1024 || image.width != image.height) {
  fail("icon must be a square image of at least 1024 pixels")
}
let isIcon = mode == "icon" || mode == "dark" || mode == "tinted" || mode == "preview" || mode == "mac"
let pointWidth = width == 0 ? image.width : width
let pointHeight = isIcon ? Double(pointWidth) : Double(pointWidth) * Double(image.height) / Double(image.width)
let scales = mode == "contain" || mode == "preview" ? [1, 2, 3] : [1]
for scale in scales {
  let w = pointWidth * scale
  let h = max(1, Int((pointHeight * Double(scale)).rounded()))
  // a Mac icon sits on the macOS icon grid: an 824 point rounded square inside 1024
  let unit = Double(w) / 1024
  let bounds = CGRect(x: 0, y: 0, width: w, height: h)
  let area = mode == "mac"
    ? CGRect(x: 100 * unit, y: 100 * unit, width: 824 * unit, height: 824 * unit)
    : bounds
  let flattened = isIcon && color != nil && mode != "mac"
  let buffer = bitmap(w, h, flattened ? .noneSkipLast : .premultipliedLast)
  if mode == "mac" {
    buffer.addPath(CGPath(roundedRect: area, cornerWidth: 185.4 * unit, cornerHeight: 185.4 * unit, transform: nil))
    buffer.clip()
  }
  if let color, isIcon {
    let components = [16, 8, 0].map { CGFloat((color >> $0) & 255) / 255 }
    buffer.setFillColor(red: components[0], green: components[1], blue: components[2], alpha: 1)
    buffer.fill(area)
  }
  buffer.interpolationQuality = .high
  let factor = max(area.width / Double(image.width), area.height / Double(image.height))
  let frame = CGSize(width: Double(image.width) * factor, height: Double(image.height) * factor)
  buffer.draw(image, in: CGRect(x: area.midX - frame.width / 2, y: area.midY - frame.height / 2, width: frame.width, height: frame.height))
  guard var rendered = buffer.makeImage() else { fail("could not render image") }
  if mode == "tinted",
    let gray = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w,
                         space: CGColorSpaceCreateDeviceGray(), bitmapInfo: CGImageAlphaInfo.none.rawValue)
  {
    gray.draw(rendered, in: bounds)
    if let grayImage = gray.makeImage() { rendered = grayImage }
  }
  let suffix = scale == 1 ? "" : "@\(scale)x"
  store(rendered, at: "\(output)\(suffix).png")
}
print("\(pointWidth) \(pointHeight)")
