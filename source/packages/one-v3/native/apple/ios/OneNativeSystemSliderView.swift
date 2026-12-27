import UIKit

/// The thumb a page draws, in points.
@objcMembers public final class OneNativeSliderThumb: NSObject {
  let size, radius: CGSize
  let borderWidth: CGFloat
  let color, borderColor: UIColor?
  let opacity: CGFloat

  public init(
    size: CGSize, radius: CGSize, borderWidth: CGFloat, color: UIColor?, borderColor: UIColor?, opacity: CGFloat
  ) {
    self.size = size
    self.radius = radius
    self.borderWidth = borderWidth
    self.color = color
    self.borderColor = borderColor
    self.opacity = opacity
  }

  public override func isEqual(_ object: Any?) -> Bool {
    guard let other = object as? OneNativeSliderThumb else { return false }
    return size == other.size && radius == other.radius && borderWidth == other.borderWidth
      && color == other.color && borderColor == other.borderColor && opacity == other.opacity
  }

  private func path(inset: CGFloat) -> CGPath {
    let box = CGRect(origin: .zero, size: size).insetBy(dx: inset, dy: inset)
    // core graphics ends the process for a corner above half its side
    return CGPath(
      roundedRect: box, cornerWidth: min(max(0, radius.width - inset), box.width / 2),
      cornerHeight: min(max(0, radius.height - inset), box.height / 2), transform: nil)
  }

  var image: UIImage {
    // a thumb nobody sees is still held where it stands
    guard size.width > 0, size.height > 0 else {
      return UIGraphicsImageRenderer(size: CGSize(width: 31, height: 31)).image { _ in }
    }
    return UIGraphicsImageRenderer(size: size).image { context in
      let outer = path(inset: 0)
      let drawing = context.cgContext
      // the border fades with the fill below it, as one picture
      drawing.setAlpha(opacity)
      drawing.beginTransparencyLayer(auxiliaryInfo: nil)
      defer { drawing.endTransparencyLayer() }
      // below an opaque border the fill stops short of the edge, which it would tinge
      let covered = borderColor?.cgColor.alpha == 1 ? min(borderWidth, size.width, size.height) / 2 : 0
      drawing.addPath(path(inset: covered))
      drawing.setFillColor((color ?? .clear).cgColor)
      drawing.fillPath()
      guard borderWidth > 0, let borderColor else { return }
      // the half of a stroke of twice the width that lies inside the thumb
      drawing.addPath(outer)
      drawing.clip()
      drawing.addPath(outer)
      drawing.setLineWidth(borderWidth * 2)
      drawing.setStrokeColor(borderColor.cgColor)
      drawing.strokePath()
    }
  }
}

@objcMembers public final class OneNativeSystemSliderView: UIView, OneNativeDirectMeasure {
  // swiftui proposes 31 points even when the liquid glass control's intrinsic height is 34.
  private static let trackHeight: CGFloat = 31
  private var control = SystemSlider()
  private var controlled = OneNativeControlled<Double>(0)
  private var minimumValue = 0.0
  private var maximumValue = 100.0
  private var stepValue = 1.0
  private var showsTicks = false
  private var hasTrackConfiguration = false
  private var span: Double { maximumValue - minimumValue }
  private var stepCount: Double { span / stepValue }
  private var lastStep: Double { stepCount.rounded(.down) }
  public var onChange: ((Double, Int, Int) -> Void)?

  public override init(frame: CGRect) {
    super.init(frame: frame)
    attachControl()
  }

  private func attachControl() {
    control.addTarget(self, action: #selector(sliderChanged), for: .valueChanged)
    control.adjustStep = { [weak self] direction in self?.adjustSlider(direction) }
    addSubview(control)
    accessibilityElements = [control]
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public func configure(
    _ value: Double, acknowledgedEvent: Int, revision: Int, minimum: Double, maximum: Double,
    step: Double, ticks: Bool, label: String, hint: String, disabled: Bool, tint: UIColor?,
    hidesTrack: Bool, thumb: OneNativeSliderThumb?
  ) {
    if let next = controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) {
      controlled = next
    }
    if minimumValue != minimum || maximumValue != maximum || stepValue != step || showsTicks != ticks {
      minimumValue = minimum
      maximumValue = maximum
      stepValue = step
      showsTicks = ticks
      configureTrack()
    }
    control.isEnabled = !disabled
    let filled = hidesTrack ? .clear : tint
    if control.minimumTrackTintColor != filled { control.minimumTrackTintColor = filled }
    let rest: UIColor? = hidesTrack ? .clear : nil
    if control.maximumTrackTintColor != rest { control.maximumTrackTintColor = rest }
    if control.pageThumb != thumb { control.pageThumb = thumb }
    control.accessibilityLabel = label
    control.accessibilityHint = hint.isEmpty ? nil : hint
    updateValue()
  }

  public func directSizeThatFits(_ size: CGSize) -> CGSize? {
    CGSize(width: size.width < .greatestFiniteMagnitude ? max(0, size.width) : 0, height: Self.trackHeight)
  }

  public override func layoutSubviews() {
    super.layoutSubviews()
    let scale = max(1, traitCollection.displayScale)
    let y = ((bounds.midY - Self.trackHeight / 2) * scale).rounded() / scale
    let frame = CGRect(x: bounds.minX, y: y, width: bounds.width, height: Self.trackHeight)
    if control.frame != frame { control.frame = frame }
  }

  private func configureTrack() {
    guard #available(iOS 26.0, *) else { return }
    // dense ranges still snap without allocating one tick per step.
    guard showsTicks, lastStep >= 1, lastStep <= 10_000 else {
      // setting trackConfiguration = nil on iOS 26/27 breaks value reads and finger drags
      guard hasTrackConfiguration else { return }
      let frame = control.frame
      control.removeFromSuperview()
      control = SystemSlider()
      control.frame = frame
      hasTrackConfiguration = false
      attachControl()
      return
    }
    let ticks = (0...Int(lastStep)).map {
      UISlider.TrackConfiguration.Tick(position: Float(Double($0) / stepCount))
    }
    control.trackConfiguration = .init(ticks: ticks)
    hasTrackConfiguration = true
  }

  private func snappedStep(at position: Double) -> Double {
    min(lastStep, max(0, (position * stepCount).rounded()))
  }

  private func updateValue() {
    let normalized = (controlled.value - minimumValue) / span
    let position = stepCount.isFinite && lastStep > 0 ? snappedStep(at: normalized) / stepCount : normalized
    let value = Float(min(1, max(0, position)))
    if control.value != value { control.value = value }
  }

  @objc private func sliderChanged() {
    guard window != nil else { return }
    let position = Double(control.value)
    let offset = stepCount.isFinite && lastStep > 0 ? snappedStep(at: position) * stepValue : position * span
    if controlled.change(min(maximumValue, minimumValue + offset)) {
      onChange?(controlled.value, controlled.eventCount, controlled.revision)
    }
    updateValue()
  }

  private func adjustSlider(_ direction: Double) {
    let increment = lastStep > 0 ? 1 / stepCount : 1
    control.value = Float(min(1, max(0, Double(control.value) + direction * increment)))
    sliderChanged()
  }
}

private final class SystemSlider: UISlider {
  var adjustStep: ((Double) -> Void)?
  var pageThumb: OneNativeSliderThumb? {
    didSet {
      setThumbImage(pageThumb?.image, for: .normal)
      setNeedsLayout()
    }
  }
  override func thumbRect(forBounds bounds: CGRect, trackRect: CGRect, value: Float) -> CGRect {
    let thumb = super.thumbRect(forBounds: bounds, trackRect: trackRect, value: value)
    // css keeps the thumb's edges, not its center, inside the track
    guard pageThumb != nil, maximumValue > minimumValue else { return thumb }
    let position = CGFloat((value - minimumValue) / (maximumValue - minimumValue))
    let travelled = effectiveUserInterfaceLayoutDirection == .rightToLeft ? 1 - position : position
    return CGRect(
      x: bounds.minX + (bounds.width - thumb.width) * travelled, y: thumb.minY, width: thumb.width, height: thumb.height)
  }
  override func accessibilityIncrement() { if isEnabled { adjustStep?(1) } }
  override func accessibilityDecrement() { if isEnabled { adjustStep?(-1) } }
}
