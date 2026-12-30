import SwiftUI
import UIKit

// a composed control renders inside its parent's hosting controller instead of owning
// one, so it never joins the view hierarchy and never gets a window. it activates on
// publication instead. the parent measures from SwiftUI, so a model change reaches the
// parent's height through SwiftUI's own update pass and needs no notification here.
public protocol OneNativeCompositionParent: AnyObject {
  // root-propagated visibility: a composed child is active exactly when its parent
  // is, so a subtree mounted before root attachment stays silent until the root
  // attaches, and detach/reinsertion walks the whole subtree exactly once.
  var compositionActive: Bool { get }
  func refreshRow(for child: UIView)
}

extension OneNativeCompositionParent {
  public func refreshRow(for child: UIView) {}
}

public protocol OneNativeComposable: AnyObject {
  func compositionContent() -> AnyView
  func composeInto(_ parent: OneNativeCompositionParent)
  func decompose()
  func propagateActive(_ active: Bool)
  // the id swiftStyle gives the view, which its container uses as the row's identity
  var rowID: String? { get }
}

// controls that measure themselves avoid allocating another host inside PeachLeafMeasure.
public protocol OneNativeDirectMeasure: AnyObject {
  func directSizeThatFits(_ size: CGSize) -> CGSize?
}

extension OneNativeComposable {
  public var rowID: String? { nil }

  // containers override this to recurse; controls keep publication-time activation
  // until the emitter wires their models to propagation.
  public func propagateActive(_ active: Bool) {}
}

// composed controls render in their parent's host, so their own uiview cannot
// resign the rendered field. this receipt identifies the subtree being removed.
protocol OneNativeFocusedContent: AnyObject {
  var containsComposedFocus: Bool { get }
}

private final class OneNativeFirstResponderBox: NSObject {
  weak var view: UIView?
}

private extension UIResponder {
  @objc func oneNativeReportFirstResponder(_ sender: Any?) {
    guard let box = sender as? OneNativeFirstResponderBox else { return }
    if let view = self as? UIView {
      box.view = view
    }
  }
}

func oneNativeFirstResponderView() -> UIView? {
  let box = OneNativeFirstResponderBox()
  UIApplication.shared.sendAction(#selector(UIResponder.oneNativeReportFirstResponder(_:)), to: nil, from: box, for: nil)
  return box.view
}

// standalone, a control fills the Fabric view it was given. composed, it must take its
// ideal size so the host can measure a stack of them, so the fill lives here rather than
// inside the generated content.
struct OneNativeStandalone<Content: View>: View {
  let content: Content
  var body: some View {
    content.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
  }
}

// a standalone control fills the width Yoga proposed and takes its own ideal height, then
// reports it so Yoga can size the row. that is why no control carries a hardcoded height:
// SwiftUI already knows how tall a Stepper or a wrapped Text is, per style and per type size.
struct OneNativeMeasuredStandalone<Content: View>: View {
  let content: Content
  let onHeight: ((CGFloat) -> Void)?
  var body: some View {
    content
      .frame(maxWidth: .infinity, alignment: .leading)
      .oneNativeMeasured(true, onHeight)
  }
}

// a standalone container takes its ideal height whatever Yoga proposed and reports it
// back. measuring from SwiftUI means every content change is caught by SwiftUI's own
// update pass; a UIKit-side measurement would need explicit scheduling. composed, the
// parent measures it instead.
extension View {
  // composed, no measuring wrapper at all: any modifier outside the row's own style
  // hides its list tag from the enclosing List, so a tagged row would never select.
  @ViewBuilder func oneNativeMeasured(
    _ standalone: Bool, _ onHeight: ((CGFloat) -> Void)?
  ) -> some View {
    if standalone {
      self
        .fixedSize(horizontal: false, vertical: true)
        .onGeometryChange(for: CGFloat.self) { proxy in
          proxy.size.height
        } action: { height in
          onHeight?(height)
        }
    } else {
      self
    }
  }

  @ViewBuilder func oneNativeMeasureScrollContent(
    _ standalone: Bool, _ onHeight: ((CGFloat) -> Void)?
  ) -> some View {
    if standalone {
      // a form needs a nonzero viewport before it can size its rows.
      if #available(iOS 18, *) {
        self.modifier(OneNativeScrollContentMeasurement(onHeight: onHeight)).frame(minHeight: 1)
      } else {
        self.frame(minHeight: 1).background(OneNativeScrollContentHeight(onHeight: onHeight))
      }
    } else {
      self
    }
  }

  @ViewBuilder func oneNativeScheme(_ standalone: Bool, _ scheme: ColorScheme) -> some View {
    if standalone {
      self.environment(\.colorScheme, scheme)
    } else {
      self
    }
  }
}

@available(iOS 18, *)
private struct OneNativeScrollContentMeasurement: ViewModifier {
  @Environment(\.displayScale) private var displayScale
  let onHeight: ((CGFloat) -> Void)?

  func body(content: Content) -> some View {
    let scale = CGFloat(displayScale)
    return content.onScrollGeometryChange(for: CGFloat.self) { geometry in
      (geometry.contentSize.height * scale).rounded(.up) / scale
    } action: { _, height in
      onHeight?(height)
    }
  }
}

private struct OneNativeScrollContentHeight: UIViewRepresentable {
  @Environment(\.oneNativeSlotLayoutHost) private var layoutHost
  let onHeight: ((CGFloat) -> Void)?

  func makeUIView(context: Context) -> Probe {
    let probe = Probe()
    probe.isUserInteractionEnabled = false
    return probe
  }

  func updateUIView(_ probe: Probe, context: Context) {
    probe.host = layoutHost?.view
    probe.onHeight = onHeight
  }

  final class Probe: UIView {
    weak var host: UIView?
    var onHeight: ((CGFloat) -> Void)?
    private weak var scrollView: UIScrollView?
    private var observation: NSKeyValueObservation?
    private var reportedHeight: CGFloat?

    override func didMoveToWindow() {
      super.didMoveToWindow()
      if window == nil {
        observation = nil
        scrollView = nil
        reportedHeight = nil
      }
    }

    override func layoutSubviews() {
      super.layoutSubviews()
      guard window != nil, let host, scrollView?.isDescendant(of: host) != true,
        let scroll = firstScroll(in: host) else { return }
      scrollView = scroll
      observation = scroll.observe(\.contentSize, options: [.initial, .new]) { [weak self] scroll, _ in
        DispatchQueue.main.async { [weak self, weak scroll] in
          guard let self, let scroll, self.scrollView === scroll, let window = self.window
          else { return }
          let scale = window.screen.scale
          let height = ceil(scroll.contentSize.height * scale) / scale
          guard height != self.reportedHeight else { return }
          self.reportedHeight = height
          self.onHeight?(height)
        }
      }
    }

    private func firstScroll(in view: UIView) -> UIScrollView? {
      if let scroll = view as? UIScrollView { return scroll }
      for child in view.subviews {
        if let scroll = firstScroll(in: child) { return scroll }
      }
      return nil
    }
  }
}

// Fabric gives insertion order, not keys, so identity is the child view itself: a
// reorder keeps it and a remount replaces it, which is what SwiftUI wants.
struct OneNativeComposedChild: Identifiable {
  let id: String
  let sourceID: ObjectIdentifier
  let content: AnyView
  var deferredRow: OneNativeDeferredRow? = nil
}

@MainActor
private final class OneNativeRowIdentity: NSObject {
  private static var nextToken: UInt64 = 0
  let token: UInt64
  var revision = 0
  override init() {
    Self.nextToken &+= 1
    self.token = Self.nextToken
    super.init()
  }
  var id: String { "r\(token):\(revision)" }
}

// a container publishes its children into its own SwiftUI tree, so the tree observes
// this rather than the container view.
final class OneNativeChildren: ObservableObject {
  @Published var items: [OneNativeComposedChild] = []

  var listRows: some View {
    ForEach(items) { item in
      if let row = item.deferredRow {
        OneNativeDeferredListRow(row: row)
      } else {
        item.content
      }
    }
  }
}

@objcMembers public final class OneNativeDeferredRow: NSObject, ObservableObject, OneNativeComposable, OneNativeFocusedContent {
  private let createView: () -> UIView?
  private let releaseView: (UIView) -> Void
  private weak var parent: OneNativeCompositionParent?
  private weak var view: UIView?
  private var realizations = 0
  private var modifiers: String?
  private var contentModifiers: String?
  @Published @nonobjc fileprivate var listRowModifiers: [[String]] = []

  public init(createView: @escaping () -> UIView?, releaseView: @escaping (UIView) -> Void) {
    self.createView = createView
    self.releaseView = releaseView
  }

  public func configureListRowModifiers(_ modifiers: String?, contentModifiers: String?) {
    guard modifiers != self.modifiers || contentModifiers != self.contentModifiers else { return }
    self.modifiers = modifiers
    self.contentModifiers = contentModifiers
    let next = [contentModifiers, modifiers].compactMap { $0 }.flatMap {
      OneNativeStyle(dictionary: ["sdkModifiers": $0]).sdkModifiers
    }.filter { OneNativeStyle.isListRowModifier($0[0]) }
    if listRowModifiers != next { listRowModifiers = next }
  }

  @nonobjc var containsComposedFocus: Bool {
    (view as? OneNativeFocusedContent)?.containsComposedFocus == true
  }

  public func composeInto(_ parent: OneNativeCompositionParent) {
    self.parent = parent
    (view as? OneNativeComposable)?.composeInto(parent)
  }

  public func decompose() {
    parent = nil
    (view as? OneNativeComposable)?.decompose()
  }

  public func propagateActive(_ active: Bool) {
    (view as? OneNativeComposable)?.propagateActive(active)
  }

  public func compositionContent() -> AnyView { AnyView(OneNativeDeferredRowBody(self)) }

  fileprivate func realize() -> UIView? {
    if let view {
      realizations += 1
      return view
    }
    guard let view = createView() else { return nil }
    self.view = view
    realizations = 1
    if let parent { (view as? OneNativeComposable)?.composeInto(parent) }
    return view
  }

  fileprivate func release(_ view: UIView) {
    guard view === self.view else { return }
    realizations -= 1
    if realizations == 0 {
      self.view = nil
      releaseView(view)
    }
  }
}

private struct OneNativeDeferredListRow: View {
  @ObservedObject var row: OneNativeDeferredRow

  var body: some View {
    // swiftui counts the stack without realizing the row, and reads traits outside it.
    AnyView(VStack(spacing: 0) { OneNativeDeferredRowBody(row) }).oneNativeSDKStyle(row.listRowModifiers)
  }
}

private struct OneNativeDeferredRowBody: View {
  private final class Realized: ObservableObject {
    let row: OneNativeDeferredRow
    let view: UIView?
    let content: AnyView

    init(_ row: OneNativeDeferredRow) {
      self.row = row
      self.view = row.realize()
      self.content = (view as? OneNativeComposable)?.compositionContent() ?? AnyView(EmptyView())
    }

    deinit {
      guard let view else { return }
      if Thread.isMainThread {
        row.release(view)
      } else {
        DispatchQueue.main.async { [row, view] in row.release(view) }
      }
    }
  }

  @StateObject private var realized: Realized

  init(_ row: OneNativeDeferredRow) {
    _realized = StateObject(wrappedValue: Realized(row))
  }

  var body: some View { realized.content }
}

// a hosting controller inherits its traits from the view controller it attaches to,
// which can disagree with the window the react tree renders in. a standalone
// container therefore carries its own view's scheme into its swiftui tree so content
// matches the app; composed, the parent's environment wins and the bridge idles.
final class OneNativeSchemeBridge: ObservableObject {
  @Published var scheme: ColorScheme =
    UITraitCollection.current.userInterfaceStyle == .dark ? .dark : .light
  private var pendingScheme: ColorScheme?
  func sync(_ traits: UITraitCollection) {
    let next: ColorScheme = traits.userInterfaceStyle == .dark ? .dark : .light
    guard scheme != next, pendingScheme != next else { return }
    pendingScheme = next
    // didMoveToWindow can fire inside QuartzCore/AttributeGraph layout; publish on the next turn.
    DispatchQueue.main.async { [weak self] in
      guard let self, let pending = self.pendingScheme else { return }
      self.pendingScheme = nil
      if self.scheme != pending { self.scheme = pending }
    }
  }
}

// every One Native view takes swiftStyle the way SwiftUI lets every view take a modifier.
// a view owns one of these, applies it with oneNativeContainerStyle where its own content
// ends, and the container base or the composed leaf feeds it from Fabric.
final class OneNativeContainerStyle: ObservableObject {
  @Published private(set) var swiftStyle = OneNativeStyle()
  var active = false
  var onSDKEvent: ((String, String) -> Void)?

  func emit(_ name: String, _ value: String) {
    if active { onSDKEvent?(name, value) }
  }

  // SwiftUI's lazy containers find an id only on a row they have loaded unless it is the
  // row's own identity, so a ScrollViewReader could not reach a row scrolled far away.
  var rowID: String? { swiftStyle.sdkModifiers.last { $0.first == "id" }?.last }

  // true when the id or a modifier that must be read when SwiftUI creates the row
  // changed, so the parent has to republish the row under a new identity.
  @discardableResult
  func update(_ dictionary: [String: Any], isRowModifier: (String) -> Bool) -> Bool {
    if dictionary.isEmpty && !swiftStyle.hasBaseStyle && swiftStyle.sdkModifiers.isEmpty {
      return false
    }
    let next = OneNativeStyle(dictionary: dictionary)
    guard swiftStyle != next else { return false }
    if swiftStyle.sdkModifiers.isEmpty && next.sdkModifiers.isEmpty {
      swiftStyle = next
      return false
    }
    let previousID = rowID
    let changed = swiftStyle.sdkModifiers.filter { $0.first.map(isRowModifier) == true }
      != next.sdkModifiers.filter { $0.first.map(isRowModifier) == true }
    swiftStyle = next
    return changed || rowID != previousID
  }

  func reset() {
    if swiftStyle != OneNativeStyle() { swiftStyle = OneNativeStyle() }
  }
}

// the style chain is always applied, so toggling swiftStyle at runtime keeps the identity of the
// content under it (scroll position, focus, @State). transparent containers opt out of unused
// style branches because SwiftUI enumerates them when counting list sections and rows.
struct OneNativeContainerStyled<Content: View>: View {
  @ObservedObject var style: OneNativeContainerStyle
  let content: Content
  let skipWhenEmpty: Bool

  var body: some View {
    let swiftStyle = style.swiftStyle
    if !skipWhenEmpty || swiftStyle.hasBaseStyle {
      content.oneNativeStyle(swiftStyle, emit: style.emit)
    } else if swiftStyle.sdkModifiers.isEmpty {
      content
    } else {
      AnyView(content).oneNativeSDKStyle(swiftStyle.sdkModifiers, emit: style.emit)
    }
  }
}

extension View {
  func oneNativeContainerStyle(
    _ style: OneNativeContainerStyle, skipWhenEmpty: Bool = false
  ) -> some View {
    OneNativeContainerStyled(style: style, content: self, skipWhenEmpty: skipWhenEmpty)
  }
}

extension OneNativeStyle {
  @MainActor func applyingBaseStyle<V: View>(to content: V) -> AnyView {
    var view: AnyView? = nil
    if let font = resolveFont() { view = AnyView(content.font(font)) }
    if let foregroundStyle {
      let color = Color(uiColor: foregroundStyle)
      view = view.map { AnyView($0.foregroundStyle(color)) } ?? AnyView(content.foregroundStyle(color))
    }
    if let tint {
      let color = Color(uiColor: tint)
      view = view.map { AnyView($0.tint(color)) } ?? AnyView(content.tint(color))
    }

    if let padding {
      if padding < 0 { preconditionFailure("invalid padding: \(padding)") }
      view = view.map { AnyView($0.padding(padding)) } ?? AnyView(content.padding(padding))
    } else {
      let top = paddingTop
      let leading = paddingLeading
      let bottom = paddingBottom
      let trailing = paddingTrailing
      if top != nil || leading != nil || bottom != nil || trailing != nil {
        let insets = EdgeInsets(top: top ?? 0, leading: leading ?? 0,
                               bottom: bottom ?? 0, trailing: trailing ?? 0)
        if insets.top < 0 || insets.leading < 0 || insets.bottom < 0 || insets.trailing < 0 {
          preconditionFailure("invalid padding insets: (\(insets.top), \(insets.leading), \(insets.bottom), \(insets.trailing))")
        }
        view = view.map { AnyView($0.padding(insets)) } ?? AnyView(content.padding(insets))
      }
    }
    let minW = minWidth
    let idealW = idealWidth
    let maxW = maxWidth
    let minH = minHeight
    let idealH = idealHeight
    let maxH = maxHeight
    if minW != nil || idealW != nil || maxW != nil ||
        minH != nil || idealH != nil || maxH != nil {
      view = view.map {
        AnyView($0.frame(minWidth: minW, idealWidth: idealW, maxWidth: maxW,
                         minHeight: minH, idealHeight: idealH, maxHeight: maxH))
      } ?? AnyView(content.frame(minWidth: minW, idealWidth: idealW, maxWidth: maxW,
                                 minHeight: minH, idealHeight: idealH, maxHeight: maxH))
    }
    let w = width
    let h = height
    if w != nil || h != nil {
      view = view.map { AnyView($0.frame(width: w, height: h)) } ?? AnyView(content.frame(width: w, height: h))
    }
    if let background {
      let color = Color(uiColor: background)
      view = view.map { AnyView($0.background(color)) } ?? AnyView(content.background(color))
    }
    if glassEffect != nil || material != nil {
      let mod = OneNativeGlassEffect(style: self)
      view = view.map { AnyView($0.modifier(mod)) } ?? AnyView(content.modifier(mod))
    }
    if let cornerRadius {
      if cornerRadius < 0 { preconditionFailure("invalid cornerRadius: \(cornerRadius)") }
      let shape = RoundedRectangle(cornerRadius: cornerRadius)
      view = view.map { AnyView($0.clipShape(shape)) } ?? AnyView(content.clipShape(shape))
    }
    if let opacity {
      if opacity < 0 || opacity > 1 { preconditionFailure("invalid opacity: \(opacity)") }
      let value = Double(opacity)
      view = view.map { AnyView($0.opacity(value)) } ?? AnyView(content.opacity(value))
    }
    if let borderWidth, borderWidth < 0 {
      preconditionFailure("invalid borderWidth: \(borderWidth)")
    }
    if let borderColor {
      let stroke = borderWidth ?? 1
      let color = Color(uiColor: borderColor)
      view = view.map { AnyView($0.border(color, width: stroke)) } ?? AnyView(content.border(color, width: stroke))
    }
    return view ?? AnyView(content)
  }

  // list row modifiers are read when SwiftUI creates the row.
  static func isListRowModifier(_ name: String) -> Bool { name.hasPrefix("listRow") }
}

@objcMembers public class OneNativeStyledLeafView: UIView, OneNativeComposable, OneNativeDirectMeasure {
  private let content: (OneNativeContainerStyle) -> AnyView
  private weak var compositionParent: OneNativeCompositionParent?
  private var styleDictionary: [String: Any] = [:]
  private var leafStyle: OneNativeContainerStyle?
  private var controller: OneNativeHostingController<AnyView>?
  var isComposed: Bool { compositionParent != nil }

  @nonobjc init(styled content: @escaping (OneNativeContainerStyle) -> AnyView) {
    self.content = content
    super.init(frame: .zero)
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public var onSwiftStyleEvent: ((String, String) -> Void)? {
    didSet { leafStyle?.onSDKEvent = onSwiftStyleEvent }
  }

  public func configureSwiftStyle(_ dictionary: [String: Any]) {
    styleDictionary = dictionary
    if leafStyle?.update(dictionary, isRowModifier: OneNativeStyle.isListRowModifier) == true {
      compositionParent?.refreshRow(for: self)
    }
  }

  private func resolvedStyle() -> OneNativeContainerStyle {
    if let leafStyle { return leafStyle }
    let style = OneNativeContainerStyle()
    style.update(styleDictionary, isRowModifier: OneNativeStyle.isListRowModifier)
    style.onSDKEvent = onSwiftStyleEvent
    leafStyle = style
    return style
  }

  public func compositionContent() -> AnyView { content(resolvedStyle()) }

  private func hostingController() -> OneNativeHostingController<AnyView> {
    if let controller { return controller }
    let host = OneNativeHostingController(rootView: compositionContent())
    controller = host
    return host
  }

  // the shared leaf measure answers an unbounded axis with the ideal size
  public func directSizeThatFits(_ size: CGSize) -> CGSize? {
    guard !isComposed, size.width < .greatestFiniteMagnitude, size.height < .greatestFiniteMagnitude
    else { return nil }
    return hostingController().sizeThatFits(in: size)
  }

  public override func didMoveToWindow() {
    super.didMoveToWindow()
    updateHost()
  }

  public override func layoutSubviews() {
    super.layoutSubviews()
    updateHost()
  }

  private func updateHost() {
    guard compositionParent == nil else { return }
    guard window != nil else {
      controller?.hostLeftWindow(self)
      propagateActive(false)
      return
    }
    let host = hostingController()
    host.attach(to: self)
    propagateActive(host.isAttached)
  }

  public var rowID: String? { leafStyle?.rowID }

  public func composeInto(_ parent: OneNativeCompositionParent) {
    controller?.detach()
    controller = nil
    compositionParent = parent
    resolvedStyle().active = parent.compositionActive
    setNeedsLayout()
  }

  public func decompose() {
    compositionParent = nil
    leafStyle?.active = false
    setNeedsLayout()
  }

  public func propagateActive(_ active: Bool) { leafStyle?.active = active }

  public func reset() {
    controller?.detach()
    controller = nil
    decompose()
    leafStyle?.reset()
    leafStyle = nil
    styleDictionary = [:]
  }
}

// a standalone host ignores the screen's safe area, so a scroll container in a presented
// sheet, whose content runs under the home indicator, gets that overlap as a bottom
// content margin: its last row scrolls clear of the indicator while the box stays
// edge to edge.
final class OneNativeHostInsets: ObservableObject {
  @Published var bottom: CGFloat = 0
}

private struct OneNativeHostRoot: View {
  @ObservedObject var insets: OneNativeHostInsets
  @Environment(\.oneNativeSheetContent) private var sheetContent
  let content: AnyView
  let layoutHost: OneNativeSlotLayoutHost

  var body: some View {
    content.contentMargins(.bottom, insets.bottom > 0 ? insets.bottom : nil, for: .scrollContent)
      .oneNativeSheetContentBackground(sheetContent)
      .environment(\.oneNativeSlotLayoutHost, layoutHost)
  }
}

// every container composes children the same way and differs only in the SwiftUI
// container it wraps them in, which it supplies at init. a container is composable
// itself, so containers nest.
@objcMembers public class OneNativeContainerView: UIView, OneNativeComposable,
  OneNativeCompositionParent, OneNativeFocusedContent
{
  private let wrap: (OneNativeChildren, Bool) -> AnyView
  @nonobjc let style: OneNativeContainerStyle
  private let published = OneNativeChildren()
  private typealias ComposableChild = NSObject & OneNativeComposable
  private var childViews: [ComposableChild] = []
  private let rowIdentities = NSMapTable<NSObject, OneNativeRowIdentity>.weakToStrongObjects()
  private var controller: OneNativeHostingController<AnyView>?
  private weak var compositionParent: OneNativeCompositionParent?
  private var active = false
  private let hostInsets = OneNativeHostInsets()
  private let slotLayoutHost = OneNativeSlotLayoutHost()

  public var compositionActive: Bool { active }
  @nonobjc var hasComposedChildren: Bool { !childViews.isEmpty }
  @nonobjc var onlyComposedChild: NSObject? { childViews.count == 1 ? childViews.first : nil }
  @nonobjc var isComposedInParent: Bool { compositionParent != nil }
  @nonobjc func detachHostController() {
    controller?.detach()
    controller = nil
  }

  // a list whose box is its screen's whole view is that screen's content, as a list in a
  // hosting controller pushed on a navigation controller is: it keeps the screen insets, so
  // its rows start below the bars and scroll beneath them, and the bars follow it. other
  // containers, and a list in a smaller box, lay out in their box and inset themselves.
  @nonobjc var hostingScreenInsets: Bool { showsList && fillsScreen }

  // a list, or a container decorating one (an overlay wrapping it in a view slot).
  @nonobjc private var showsList: Bool {
    self is OneNativeListView || (childViews.first as? OneNativeContainerView)?.showsList == true
  }

  @nonobjc private var fillsScreen: Bool {
    var responder: UIResponder? = next
    while responder != nil && !(responder is UIViewController) { responder = responder?.next }
    guard let window, let screen = (responder as? UIViewController)?.view else { return false }
    let box = convert(bounds, to: window)
    let whole = screen.convert(screen.bounds, to: window)
    return abs(box.minY - whole.minY) < 1 && abs(box.maxY - whole.maxY) < 1
      && abs(box.minX - whole.minX) < 1 && abs(box.maxX - whole.maxX) < 1
  }

  @nonobjc var containsComposedFocus: Bool {
    childViews.contains { ($0 as? OneNativeFocusedContent)?.containsComposedFocus == true }
  }

  @nonobjc private var compositionHost: UIView? {
    if let parent = compositionParent as? OneNativeContainerView { return parent.compositionHost }
    return (compositionParent as? UIView) ?? controller?.viewIfLoaded
  }

  @nonobjc private func resignComposedFocus(in child: NSObject) {
    guard let host = compositionHost, host.window != nil,
      let responder = oneNativeFirstResponderView(), responder.isDescendant(of: host)
    else { return }
    guard (child as? OneNativeFocusedContent)?.containsComposedFocus == true else { return }
    // keyboard layout must run while the focused row still belongs to the host.
    host.endEditing(true)
  }

  @nonobjc init(wrap: @escaping (OneNativeChildren, _ standalone: Bool) -> AnyView) {
    self.wrap = wrap
    self.style = OneNativeContainerStyle()
    super.init(frame: .zero)
  }

  // a styled container hands its content the style it applies with oneNativeContainerStyle,
  // so swiftStyle reaches the SwiftUI view it wraps and nothing outside it.
  @nonobjc init(
    styled wrap: @escaping (OneNativeChildren, OneNativeContainerStyle, _ standalone: Bool) -> AnyView
  ) {
    let style = OneNativeContainerStyle()
    self.style = style
    self.wrap = { children, standalone in wrap(children, style, standalone) }
    super.init(frame: .zero)
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public var onSwiftStyleEvent: ((String, String) -> Void)? {
    get { style.onSDKEvent }
    set { style.onSDKEvent = newValue }
  }

  public func configureSwiftStyle(_ dictionary: [String: Any]) {
    if style.update(dictionary, isRowModifier: isRowModifier) { refreshComposedIdentity() }
  }

  // modifiers that SwiftUI reads when it creates the row this container publishes as.
  @nonobjc func isRowModifier(_ name: String) -> Bool { OneNativeStyle.isListRowModifier(name) }

  // a container that presents something tells React about it, and must not while it is
  // detached. composed it inherits its parent's state, standalone it is active once
  // its hosting controller has a parent, which is the rule a composed control follows.
  public func setActive(_ active: Bool) {}

  public func propagateActive(_ active: Bool) {
    guard self.active != active else { return }
    self.active = active
    style.active = active
    setActive(active)
    for child in childViews {
      child.propagateActive(active)
    }
  }

  // fabric mounts children one at a time, so publication is incremental: rebuilding the
  // whole array per insertion would ask every sibling for its content again, N times over.
  public func insertChild(_ child: UIView, at index: Int) {
    let composable = composedChild(child)
    let at = min(index, childViews.count)
    childViews.insert(composable, at: at)
    composable.composeInto(self)
    published.items.insert(
      OneNativeComposedChild(
        id: composedID(for: composable), sourceID: ObjectIdentifier(child), content: composable.compositionContent()),
      at: at)
  }

  @objc(reconcileComposedChildren:)
  public func reconcileComposedChildren(_ next: [NSObject]) {
    let nextIDs = next.map(ObjectIdentifier.init)
    guard nextIDs != published.items.map(\.sourceID) else { return }
    let retained = Set(nextIDs)
    let previous = Dictionary(uniqueKeysWithValues: zip(childViews, published.items).map { child, item in
      (item.sourceID, (child, item))
    })
    for child in childViews where !retained.contains(ObjectIdentifier(child)) {
      resignComposedFocus(in: child)
      child.decompose()
    }
    var children: [ComposableChild] = []
    children.reserveCapacity(next.count)
    let items = next.map { view in
      let id = ObjectIdentifier(view)
      if let (child, item) = previous[id] {
        children.append(child)
        return item
      }
      let child = composedChild(view)
      children.append(child)
      (child as? UIView)?.removeFromSuperview()
      child.composeInto(self)
      return OneNativeComposedChild(
        id: composedID(for: child), sourceID: id, content: child.compositionContent(),
        deferredRow: child as? OneNativeDeferredRow)
    }
    childViews = children
    published.items = items
  }

  @nonobjc private func composedChild(_ child: NSObject) -> ComposableChild {
    guard let child = child as? ComposableChild else {
      preconditionFailure(
        "One Native containers only accept One Native controls; wrap React Native content in iOS.Slot")
    }
    return child
  }

  @nonobjc private func composedID(for child: ComposableChild) -> String {
    child.rowID ?? rowIdentity(for: child).id
  }

  public var rowID: String? { style.rowID }

  private func rowIdentity(for child: NSObject) -> OneNativeRowIdentity {
    if let existing = rowIdentities.object(forKey: child) { return existing }
    let identity = OneNativeRowIdentity()
    rowIdentities.setObject(identity, forKey: child)
    return identity
  }

  public func refreshRow(for child: UIView) {
    guard let index = childViews.firstIndex(where: { $0 === child }) else { return }
    let composable = childViews[index]
    resignComposedFocus(in: child)
    rowIdentity(for: child).revision += 1
    published.items[index] = OneNativeComposedChild(
      id: composedID(for: composable), sourceID: ObjectIdentifier(child), content: composable.compositionContent())
  }

  public func refreshComposedIdentity() {
    compositionParent?.refreshRow(for: self)
  }

  public func removeChild(_ child: UIView) {
    guard let index = childViews.firstIndex(where: { $0 === child }) else { return }
    resignComposedFocus(in: child)
    childViews.remove(at: index).decompose()
    let id = ObjectIdentifier(child)
    published.items.removeAll { $0.sourceID == id }
  }

  public func refreshSlotLayout() {
    for child in childViews {
      if let slot = child as? OneNativeContainerSlotView {
        slot.content?.superview?.setNeedsLayout()
      } else if let container = child as? OneNativeContainerView {
        container.refreshSlotLayout()
      }
    }
  }

  public func compositionContent() -> AnyView { wrap(published, false) }

  public func composeInto(_ parent: OneNativeCompositionParent) {
    controller?.detach()
    controller = nil
    compositionParent = parent
    propagateActive(parent.compositionActive)
  }

  public func decompose() {
    compositionParent = nil
    propagateActive(false)
  }

  public override func didMoveToWindow() { super.didMoveToWindow(); updateHost() }
  public override func layoutSubviews() { super.layoutSubviews(); updateHost() }

  public func layoutHostedContent() {
    guard let hosted = controller?.viewIfLoaded, bounds.width > 0, window != nil else { return }
    hosted.setNeedsLayout()
    hosted.layoutIfNeeded()
  }

  public func measureHostedHeight() -> CGFloat {
    let host = hostingController()
    return host.sizeThatFits(in: CGSize(width: bounds.width, height: 0)).height
  }

  @nonobjc private func hostingController() -> OneNativeHostingController<AnyView> {
    if let controller { return controller }
    let screenInsets = hostingScreenInsets
    slotLayoutHost.view = self
    let host = OneNativeHostingController(
      rootView: AnyView(OneNativeHostRoot(insets: hostInsets, content: wrap(published, true), layoutHost: slotLayoutHost)),
      screenInsets: screenInsets,
      screenNavigation: showsList
    )
    host.safeAreaRegions = screenInsets ? .all : []
    controller = host
    return host
  }

  // the sheet this host is presented in: the nearest controller up the parent chain that
  // its presenter actually presents, when that presentation is a sheet. a controller only
  // configured as a sheet is not presented, and an unpresented child reports the presenter
  // it inherits from a presented ancestor, so the presenter must present this very controller.
  @nonobjc private var presentingSheet: UISheetPresentationController? {
    var responder: UIResponder? = next
    while responder != nil && !(responder is UIViewController) { responder = responder?.next }
    return Self.presentedSheet(of: responder as? UIViewController)
  }

  @nonobjc static func presentedSheet(of start: UIViewController?) -> UISheetPresentationController? {
    var controller = start
    while let current = controller {
      if current.presentingViewController?.presentedViewController === current {
        return current.presentationController as? UISheetPresentationController
      }
      controller = current.parent
    }
    return nil
  }

  // how far the box reaches into the home indicator's safe area, for a host in a sheet. a sheet
  // moves and scales in the window as it opens, so only its own view measures the same throughout.
  @nonobjc private func presentedSheetBottomOverlap() -> CGFloat {
    guard !hostingScreenInsets, window != nil,
      let sheet = presentingSheet?.presentedViewController.viewIfLoaded
    else { return 0 }
    let inset = sheet.safeAreaInsets.bottom
    let reach = convert(bounds, to: sheet).maxY - (sheet.bounds.maxY - inset)
    return min(inset, max(0, reach))
  }

  private var pendingHostInsetBottom: CGFloat?

  @nonobjc func updateHost() {
    guard compositionParent == nil else { return }
    guard window != nil else { controller?.hostLeftWindow(self); propagateActive(false); return }
    // wait for first layout before creating a list host so fillsScreen and safeAreaRegions
    // settle on first attach instead of flipping asynchronously on the next run-loop turn.
    if controller == nil, showsList, bounds.isEmpty { return }
    let overlap = presentedSheetBottomOverlap()
    if controller == nil {
      pendingHostInsetBottom = nil
      if hostInsets.bottom != overlap { hostInsets.bottom = overlap }
    } else if hostInsets.bottom == overlap {
      // a resize first measures the old box in the new sheet. drop what that asked for.
      pendingHostInsetBottom = nil
    } else if pendingHostInsetBottom != overlap {
      pendingHostInsetBottom = overlap
      // avoid mutating @Published state synchronously inside layoutSubviews/AttributeGraph.
      DispatchQueue.main.async { [weak self] in
        guard let self, let pending = self.pendingHostInsetBottom else { return }
        self.pendingHostInsetBottom = nil
        if self.hostInsets.bottom != pending { self.hostInsets.bottom = pending }
      }
    }
    // a container that came to decorate a list after its host was built needs a host that
    // records its navigation item from the start.
    if showsList, controller?.recordsScreenNavigation == false { detachHostController() }
    let controller = hostingController()
    let regions: SafeAreaRegions = hostingScreenInsets ? .all : []
    if controller.safeAreaRegions != regions {
      if !controller.isAttached {
        controller.safeAreaRegions = regions
      } else {
        DispatchQueue.main.async { [weak controller] in
          guard let controller, controller.safeAreaRegions != regions else { return }
          controller.safeAreaRegions = regions
        }
      }
    }
    controller.forwardsScreenNavigation = hostingScreenInsets
    controller.attach(to: self)
    propagateActive(controller.isAttached)
  }

  public func reset() {
    if let host = compositionHost, host.window != nil,
      let responder = oneNativeFirstResponderView(), responder.isDescendant(of: host),
      compositionParent == nil || containsComposedFocus
    {
      host.endEditing(true)
    }
    compositionParent = nil
    propagateActive(false)
    for child in childViews { child.decompose() }
    childViews.removeAll()
    published.items = []
    style.reset()
    if let controller, let presented = controller.presentedViewController,
      presented.presentingViewController === controller
        || presented.popoverPresentationController?.sourceView?.isDescendant(of: self) == true
    {
      presented.dismiss(animated: false)
    }
    detachHostController()
  }
}

// a destination can stay visible after swiftui removes its presenting root from the window.
@objcMembers public class OneNativeMarkerView: OneNativeContainerView {
  private var appearances = 0
  private var lifetime = 0

  // swiftui consumes menu actions without ever mounting their declaring views.
  private var parentActive = false

  public override func propagateActive(_ active: Bool) {
    parentActive = active
    super.propagateActive(active || appearances > 0)
  }

  private func changeAppearances(_ delta: Int, lifetime: Int) {
    guard lifetime == self.lifetime else { return }
    appearances = max(0, appearances + delta)
    super.propagateActive(parentActive || appearances > 0)
  }

  private func clearVisibility() {
    lifetime += 1
    parentActive = false
    appearances = 0
    super.propagateActive(false)
  }

  public override func compositionContent() -> AnyView {
    let lifetime = self.lifetime
    return AnyView(super.compositionContent()
      .onAppear { [weak self] in self?.changeAppearances(1, lifetime: lifetime) }
      .onDisappear { [weak self] in self?.changeAppearances(-1, lifetime: lifetime) })
  }

  public override func decompose() {
    clearVisibility()
    super.decompose()
  }

  public override func reset() {
    clearVisibility()
    super.reset()
  }
}

// a concrete modifier keeps swiftc from expanding the glass branches into the style chain
struct OneNativeGlassEffect: ViewModifier {
  let style: OneNativeStyle

  // liquid glass on iOS 26, and a material surface below it. glass wins when both are set:
  // it is the newer surface, and a caller that named one asked for the glass.
  @ViewBuilder func body(content: Content) -> some View {
    #if os(iOS)
    if #available(iOS 26.0, *), let name = style.glassEffect {
      let glass = OneNativeStyle.resolveGlassEffect(name)
        .interactive(style.glassEffectInteractive ?? false)
        .tint(style.glassEffectTint.map { Color(uiColor: $0) })
      switch style.glassEffectShape?.lowercased() {
      case "capsule": content.glassEffect(glass, in: Capsule())
      case "circle": content.glassEffect(glass, in: Circle())
      case "containerrelativeshape": content.glassEffect(glass, in: ContainerRelativeShape())
      case "ellipse": content.glassEffect(glass, in: Ellipse())
      case "rectangle": content.glassEffect(glass, in: Rectangle())
      case "roundedrectangle":
        content.glassEffect(glass, in: RoundedRectangle(cornerRadius: style.cornerRadius ?? 0))
      case nil:
        if let radius = style.cornerRadius {
          content.glassEffect(glass, in: RoundedRectangle(cornerRadius: radius))
        } else {
          content.glassEffect(glass)
        }
      default:
        let _ = preconditionFailure("invalid GlassEffectShape: \(style.glassEffectShape ?? "")")
        content
      }
    } else if let material = style.material {
      content.background(OneNativeStyle.resolveMaterial(material))
    } else {
      content
    }
    #else
    content
    #endif
  }
}

extension OneNativeStyle {
  @available(iOS 26.0, *)
  static func resolveGlassEffect(_ string: String) -> SwiftUI.Glass {
    switch string.lowercased() {
    case "regular": return .regular
    case "clear": return .clear
    case "identity": return .identity
    default: preconditionFailure("invalid GlassEffect: \(string)")
    }
  }

  static func resolveMaterial(_ string: String) -> SwiftUI.Material {
    switch string.lowercased() {
    case "ultrathin": return .ultraThin
    case "thin": return .thin
    case "regular": return .regular
    case "thick": return .thick
    case "ultrathick": return .ultraThick
    default: preconditionFailure("invalid Material: \(string)")
    }
  }
}
