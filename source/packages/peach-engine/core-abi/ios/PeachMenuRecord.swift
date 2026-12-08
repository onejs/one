import UIKit

@MainActor
@objcMembers public final class PeachMenuRecord: NSObject {
  private let title: String
  private let image: UIImage?
  private let identifier: String?
  private let subtitle: String?
  private let discoverabilityTitle: String?

  @objc(initWithTitle:image:identifier:subtitle:discoverabilityTitle:)
  public init(
    title: String = "", image: UIImage? = nil, identifier: String? = nil,
    subtitle: String? = nil, discoverabilityTitle: String? = nil
  ) {
    self.title = title
    self.image = image
    self.identifier = identifier
    self.subtitle = subtitle
    self.discoverabilityTitle = discoverabilityTitle
  }

  @objc(makeMenuWithOptions:children:preferredSize:)
  public func makeMenu(
    options: UIMenu.Options = [], children: [UIMenuElement],
    preferredSize: UIMenu.ElementSize = .automatic
  ) -> UIMenu {
    let menu = UIMenu(
      title: title, image: image, identifier: identifier.map { UIMenu.Identifier($0) },
      options: options, children: children
    )
    menu.subtitle = subtitle
    if preferredSize != .automatic { menu.preferredElementSize = preferredSize }
    return menu
  }

  @objc(makeActionWithAttributes:state:handler:)
  public func makeAction(
    attributes: UIMenuElement.Attributes = [], state: UIMenuElement.State = .off,
    handler: @escaping () -> Void
  ) -> UIAction {
    let action = UIAction(
      title: title, image: image, identifier: identifier.map { UIAction.Identifier($0) },
      discoverabilityTitle: discoverabilityTitle, attributes: attributes, state: state
    ) { _ in handler() }
    action.subtitle = subtitle
    return action
  }

  @objc(deferred:)
  public static func deferred(_ children: @escaping () -> [UIMenuElement]) -> UIDeferredMenuElement {
    UIDeferredMenuElement.uncached { completion in completion(children()) }
  }
}
