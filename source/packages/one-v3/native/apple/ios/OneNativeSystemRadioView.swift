import UIKit

// uikit has no radio button, so this shows apple's own circle symbols. the page takes its taps.
@objcMembers public final class OneNativeSystemRadioView: UIImageView, OneNativeDirectMeasure {
  private static let configuration = UIImage.SymbolConfiguration(textStyle: .title3)
  private static let off = UIImage(systemName: "circle", withConfiguration: configuration)
  private static let on = UIImage(systemName: "largecircle.fill.circle", withConfiguration: configuration)

  public override init(frame: CGRect) {
    super.init(frame: frame)
    contentMode = .center
    isUserInteractionEnabled = false
    isAccessibilityElement = true
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public func configure(_ value: Bool, label: String, hint: String, disabled: Bool, tint: UIColor?) {
    image = value ? Self.on : Self.off
    tintColor = disabled ? .tertiaryLabel : value ? tint : .secondaryLabel
    accessibilityLabel = label
    accessibilityHint = hint.isEmpty ? nil : hint
    // the words PeachAccessibility gives a radio the page draws
    accessibilityValue = [
      NSLocalizedString("radio button", comment: ""),
      value ? NSLocalizedString("checked", comment: "") : NSLocalizedString("unchecked", comment: ""),
    ].joined(separator: ", ")
    accessibilityTraits = disabled ? .notEnabled : []
  }

  public func directSizeThatFits(_ size: CGSize) -> CGSize? { image?.size }
}
