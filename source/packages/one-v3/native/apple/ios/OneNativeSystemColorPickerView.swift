import UIKit

@objcMembers public final class OneNativeSystemColorPickerView: UIView, OneNativeDirectMeasure {
  private let well = UIColorWell()
  private var accessibleWell: ColorWellAccessibility!
  private var controlled = OneNativeControlled<String>("#000000")
  private var appliedColor = ""
  public var onChange: ((String, Int, Int) -> Void)?

  public override init(frame: CGRect) {
    super.init(frame: frame)
    well.supportsAlpha = false
    well.accessibilityElementsHidden = true
    well.addTarget(self, action: #selector(valueChanged), for: .valueChanged)
    addSubview(well)
    let element = ColorWellAccessibility(accessibilityContainer: self)
    element.well = well
    element.isAccessibilityElement = true
    element.accessibilityTraits = .button
    accessibleWell = element
    accessibilityElements = [element]
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public func configure(
    _ value: String, acknowledgedEvent: Int, revision: Int, label: String, hint: String,
    identifier: String, disabled: Bool
  ) {
    if let next = controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) {
      controlled = next
    }
    if appliedColor != controlled.value {
      appliedColor = controlled.value
      well.selectedColor = oneNativeDecodeColor(appliedColor)
    }
    well.isEnabled = !disabled
    accessibleWell.accessibilityTraits = disabled ? [.button, .notEnabled] : .button
    accessibleWell.accessibilityLabel = label.isEmpty ? String(localized: "Color") : label
    accessibleWell.accessibilityHint = hint.isEmpty ? nil : hint
    accessibleWell.accessibilityIdentifier = identifier.isEmpty ? nil : identifier
    accessibleWell.accessibilityValue = well.selectedColor?.accessibilityName
  }

  public func directSizeThatFits(_ size: CGSize) -> CGSize? {
    let fit = well.intrinsicContentSize
    let width = size.width < .greatestFiniteMagnitude ? max(size.width, fit.width) : fit.width
    return CGSize(width: width, height: fit.height)
  }

  public override func layoutSubviews() {
    super.layoutSubviews()
    let fit = well.intrinsicContentSize
    let x = effectiveUserInterfaceLayoutDirection == .rightToLeft ? bounds.minX : bounds.maxX - fit.width
    let y = bounds.minY + (max(bounds.height, fit.height) - fit.height) / 2
    let frame = CGRect(origin: CGPoint(x: x, y: y), size: fit)
    well.frame = frame
    accessibleWell.accessibilityFrameInContainerSpace = frame
  }

  @objc private func valueChanged() {
    guard window != nil, let selection = well.selectedColor else { return }
    let value = oneNativeEncodeColor(selection, supportsOpacity: false)
    appliedColor = value
    accessibleWell.accessibilityValue = selection.accessibilityName
    if controlled.change(value) {
      onChange?(value, controlled.eventCount, controlled.revision)
    }
  }
}

// the system well exposes a generated label on its internal accessibility element.
private final class ColorWellAccessibility: UIAccessibilityElement {
  weak var well: UIColorWell?

  override func accessibilityActivate() -> Bool {
    guard let well, well.window != nil, well.isEnabled else { return false }
    if #available(iOS 17.4, *) {
      well.performPrimaryAction()
      return true
    }
    return well.accessibilityActivate()
  }
}

func oneNativeDecodeColor(_ value: String) -> UIColor {
  let hex = String(value.dropFirst())
  let number = UInt64(hex, radix: 16)!
  let hasAlpha = hex.count == 8
  return UIColor(
    red: CGFloat((number >> (hasAlpha ? 24 : 16)) & 0xff) / 255,
    green: CGFloat((number >> (hasAlpha ? 16 : 8)) & 0xff) / 255,
    blue: CGFloat((number >> (hasAlpha ? 8 : 0)) & 0xff) / 255,
    alpha: hasAlpha ? CGFloat(number & 0xff) / 255 : 1
  )
}

func oneNativeEncodeColor(_ color: UIColor, supportsOpacity: Bool) -> String {
  var red: CGFloat = 0
  var green: CGFloat = 0
  var blue: CGFloat = 0
  var alpha: CGFloat = 0
  precondition(color.getRed(&red, green: &green, blue: &blue, alpha: &alpha), "ColorPicker produced a non-RGB color")
  let channels = [red, green, blue] + (supportsOpacity ? [alpha] : [])
  return "#" + channels.map { String(format: "%02X", Int((min(1, max(0, $0)) * 255).rounded())) }.joined()
}
