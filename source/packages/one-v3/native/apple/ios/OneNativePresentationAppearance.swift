import UIKit

@MainActor
public func oneNativeApplyPresentationAppearance(
  _ controller: UIViewController, style: UIUserInterfaceStyle, anchor: UIView? = nil
) {
  let resolved = style == .unspecified ? anchor?.traitCollection.userInterfaceStyle ?? .unspecified : style
  if controller.overrideUserInterfaceStyle != resolved {
    controller.overrideUserInterfaceStyle = resolved
  }
}
