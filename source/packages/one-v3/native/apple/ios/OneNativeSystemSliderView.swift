import UIKit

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
  // takes where the control stands, from 0 to 1, and gives the width of the thumb the page draws, below 0 where the
  // input runs from the right
  public var onPosition: ((Double) -> Double)?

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
    hidesTrack: Bool, hidesThumb: Bool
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
    if hidesThumb != (control.pageThumb != nil) {
      // a slider keeps the size of an image its thumb once had
      if hidesThumb { control.pageThumb = 0 } else { renewControl() }
    }
    control.isEnabled = !disabled
    let filled = hidesTrack ? .clear : tint, empty = hidesTrack ? UIColor.clear : nil
    if control.minimumTrackTintColor != filled { control.minimumTrackTintColor = filled }
    if control.maximumTrackTintColor != empty { control.maximumTrackTintColor = empty }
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
    placeThumb()
  }

  // the page can move its thumb without a word to this view, by a direction or a width, and a finger finds the control's
  // where the page's is
  public override func hitTest(_ point: CGPoint, with event: UIEvent?) -> UIView? {
    placeThumb()
    return super.hitTest(point, with: event)
  }

  private func configureTrack() {
    guard #available(iOS 26.0, *) else { return }
    // dense ranges still snap without allocating one tick per step.
    guard showsTicks, lastStep >= 1, lastStep <= 10_000 else {
      // setting trackConfiguration = nil on iOS 26/27 breaks value reads and finger drags
      guard hasTrackConfiguration else { return }
      renewControl()
      return
    }
    let ticks = (0...Int(lastStep)).map {
      UISlider.TrackConfiguration.Tick(position: Float(Double($0) / stepCount))
    }
    control.trackConfiguration = .init(ticks: ticks)
    hasTrackConfiguration = true
  }

  private func renewControl() {
    let frame = control.frame
    control.removeFromSuperview()
    control = SystemSlider()
    control.frame = frame
    hasTrackConfiguration = false
    attachControl()
  }

  private func snappedStep(at position: Double) -> Double {
    min(lastStep, max(0, (position * stepCount).rounded()))
  }

  private func updateValue() {
    let normalized = (controlled.value - minimumValue) / span
    let position = stepCount.isFinite && lastStep > 0 ? snappedStep(at: normalized) / stepCount : normalized
    let value = Float(min(1, max(0, position)))
    if control.value != value { control.value = value }
    placeThumb()
  }

  private func placeThumb() {
    guard control.pageThumb != nil, let width = onPosition?(Double(control.value)) else { return }
    // a thumb without a width of its own is as wide as its track, which leaves a finger no way to go
    control.pageThumb = abs(width) < control.bounds.width ? abs(width) : 0
    let direction: UISemanticContentAttribute = width.sign == .minus ? .forceRightToLeft : .forceLeftToRight
    if control.semanticContentAttribute != direction { control.semanticContentAttribute = direction }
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
  // the width of the thumb the page draws in place of the platform's, 0 while it has none. a clear one of that width
  // keeps a finger on the values the page's shows
  var pageThumb: CGFloat? {
    didSet {
      guard let pageThumb, pageThumb != oldValue else { return }
      let size = CGSize(width: pageThumb > 0 ? pageThumb : 31, height: 31)
      setThumbImage(UIGraphicsImageRenderer(size: size).image { _ in }, for: .normal)
    }
  }
  override func accessibilityIncrement() { if isEnabled { adjustStep?(1) } }
  override func accessibilityDecrement() { if isEnabled { adjustStep?(-1) } }
}
