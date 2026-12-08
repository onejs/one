import SwiftUI
import WidgetKit
import ActivityKit
import AppIntents

struct OneWidgetNode: Decodable {
  let type: String
  let text: String?
  let style: Style?
  let children: [OneWidgetNode]?
  let systemName: String?
  let value: Value?
  let total: Double?
  let fill: String?
  let cornerRadius: Double?
  let url: String?
  let action: String?

  enum Value: Decodable {
    case number(Double)
    case string(String)

    var number: Double? {
      if case .number(let value) = self { return value }
      return nil
    }

    var string: String? {
      if case .string(let value) = self { return value }
      return nil
    }

    init(from decoder: Decoder) throws {
      let container = try decoder.singleValueContainer()
      if let number = try? container.decode(Double.self) {
        self = .number(number)
      } else {
        self = .string(try container.decode(String.self))
      }
    }
  }

  struct Style: Decodable {
    let color: String?
    let backgroundColor: String?
    let fontSize: Double?
    let fontWeight: String?
    let fontDesign: String?
    let padding: Double?
    let borderRadius: Double?
    let spacing: Double?
    let width: Double?
    let height: Double?
    let opacity: Double?
    let lineLimit: Int?
    let alignment: String?
  }
}

struct OneWidgetButtonIntent: AppIntent {
  static var title: LocalizedStringResource = "Widget Action"

  @Parameter(title: "Action") var action: String
  @Parameter(title: "Value") var value: String?

  init() {}

  init(action: String, value: String?) {
    self.action = action
    self.value = value
  }

  func perform() async throws -> some IntentResult {
    if let defaults = UserDefaults(suiteName: OneWidgetContract.appGroup) {
      let item = OneWidgetContract.Action(
        id: UUID().uuidString,
        action: action,
        value: value,
        timestampMs: Date().timeIntervalSince1970 * 1000
      )
      if let encoded = try? JSONEncoder().encode(item) {
        defaults.set(encoded, forKey: OneWidgetContract.actionKeyPrefix + item.id)
      }
      CFNotificationCenterPostNotification(
        CFNotificationCenterGetDarwinNotifyCenter(),
        CFNotificationName("dev.onejs.widget.action" as CFString),
        nil,
        nil,
        true
      )
    }
    WidgetCenter.shared.reloadTimelines(ofKind: OneWidgetContract.kind)
    return .result()
  }
}

struct OneActivityView: Decodable {
  let lockScreen: OneWidgetNode
  let compactLeading: OneWidgetNode?
  let compactTrailing: OneWidgetNode?
  let minimal: OneWidgetNode?
  let expandedLeading: OneWidgetNode?
  let expandedTrailing: OneWidgetNode?
  let expandedBottom: OneWidgetNode?
}

private func oneDecode<T: Decodable>(_ value: String?, as type: T.Type) -> T? {
  guard let value, let data = value.data(using: .utf8) else { return nil }
  return try? JSONDecoder().decode(type, from: data)
}

private func oneColor(_ hex: String?) -> Color? {
  guard let hex, hex.count == 7, hex.first == "#",
        let rgb = Int(hex.dropFirst(), radix: 16) else { return nil }
  return Color(red: Double((rgb >> 16) & 255) / 255,
               green: Double((rgb >> 8) & 255) / 255,
               blue: Double(rgb & 255) / 255)
}

struct OneWidgetRendered: View {
  let node: OneWidgetNode

  private var alignment: Alignment {
    switch node.style?.alignment {
    case "leading": .leading
    case "trailing": .trailing
    default: .center
    }
  }

  private var horizontalAlignment: HorizontalAlignment {
    switch node.style?.alignment {
    case "center": .center
    case "trailing": .trailing
    default: .leading
    }
  }

  private var weight: Font.Weight {
    switch node.style?.fontWeight {
    case "medium": .medium
    case "semibold": .semibold
    case "bold": .bold
    default: .regular
    }
  }

  private var design: Font.Design {
    switch node.style?.fontDesign {
    case "rounded": .rounded
    case "serif": .serif
    case "monospaced": .monospaced
    default: .default
    }
  }

  var body: some View {
    Group {
      switch node.type {
      case "text":
        Text(node.text ?? "")
          .font(.system(size: CGFloat(node.style?.fontSize ?? 16), weight: weight, design: design))
      case "vstack":
        VStack(alignment: horizontalAlignment, spacing: CGFloat(node.style?.spacing ?? 8)) {
          ForEach(Array((node.children ?? []).enumerated()), id: \.offset) { _, child in
            OneWidgetRendered(node: child)
          }
        }
      case "hstack":
        HStack(spacing: CGFloat(node.style?.spacing ?? 8)) {
          ForEach(Array((node.children ?? []).enumerated()), id: \.offset) { _, child in
            OneWidgetRendered(node: child)
          }
        }
      case "zstack":
        ZStack(alignment: alignment) {
          ForEach(Array((node.children ?? []).enumerated()), id: \.offset) { _, child in
            OneWidgetRendered(node: child)
          }
        }
      case "spacer": Spacer(minLength: 0)
      case "divider": Divider()
      case "image":
        if let systemName = node.systemName {
          Image(systemName: systemName)
            .font(.system(size: CGFloat(node.style?.fontSize ?? 20), weight: weight))
        }
      case "progress":
        ProgressView(value: node.value?.number ?? 0, total: node.total ?? 1)
          .tint(oneColor(node.style?.color))
      case "gauge":
        Gauge(value: node.value?.number ?? 0, in: 0...(node.total ?? 1)) { EmptyView() }
          .gaugeStyle(.accessoryCircular)
          .tint(oneColor(node.style?.color))
      case "circle":
        Circle().fill(oneColor(node.fill) ?? .primary)
      case "rectangle":
        Rectangle().fill(oneColor(node.fill) ?? .primary)
      case "rounded-rectangle":
        RoundedRectangle(cornerRadius: CGFloat(node.cornerRadius ?? 8))
          .fill(oneColor(node.fill) ?? .primary)
      case "link":
        if let url = node.url.flatMap(URL.init(string:)) {
          Link(destination: url) {
            ForEach(Array((node.children ?? []).enumerated()), id: \.offset) { _, child in
              OneWidgetRendered(node: child)
            }
          }
        }
      case "button":
        if let action = node.action {
          Button(intent: OneWidgetButtonIntent(action: action, value: node.value?.string)) {
            ForEach(Array((node.children ?? []).enumerated()), id: \.offset) { _, child in
              OneWidgetRendered(node: child)
            }
          }
          .buttonStyle(.plain)
        }
      default: EmptyView()
      }
    }
    .foregroundColor(oneColor(node.style?.color))
    .lineLimit(node.style?.lineLimit)
    .frame(width: node.style?.width.map { CGFloat($0) },
           height: node.style?.height.map { CGFloat($0) },
           alignment: alignment)
    .opacity(node.style?.opacity ?? 1)
    .padding(CGFloat(node.style?.padding ?? 0))
    .background { if let fill = oneColor(node.style?.backgroundColor) { fill } }
    .clipShape(RoundedRectangle(cornerRadius: CGFloat(node.style?.borderRadius ?? 0)))
  }
}

struct OneWidgetEntry: TimelineEntry {
  let date: Date
  let data: OneWidgetContract.Data
}

struct OneWidgetProvider: TimelineProvider {
  func placeholder(in context: Context) -> OneWidgetEntry {
    OneWidgetEntry(date: .now, data: .init(title: OneWidgetContract.displayName, value: "", subtitle: "", layout: nil))
  }

  func getSnapshot(in context: Context, completion: @escaping (OneWidgetEntry) -> Void) {
    completion(entry())
  }

  func getTimeline(in context: Context, completion: @escaping (Timeline<OneWidgetEntry>) -> Void) {
    completion(Timeline(entries: [entry()], policy: .never))
  }

  private func entry() -> OneWidgetEntry {
    let stored = UserDefaults(suiteName: OneWidgetContract.appGroup)?.data(forKey: OneWidgetContract.dataKey)
    let data = stored.flatMap { try? JSONDecoder().decode(OneWidgetContract.Data.self, from: $0) }
      ?? .init(title: OneWidgetContract.displayName, value: "", subtitle: "", layout: nil)
    return OneWidgetEntry(date: .now, data: data)
  }
}

struct OneWidget: Widget {
  var body: some WidgetConfiguration {
    StaticConfiguration(kind: OneWidgetContract.kind, provider: OneWidgetProvider()) { entry in
      Group {
        if let layout = oneDecode(entry.data.layout, as: OneWidgetNode.self) {
          OneWidgetRendered(node: layout)
        } else {
          VStack(alignment: .leading, spacing: 8) {
            Text(entry.data.title).font(.headline)
            Text(entry.data.value).font(.title2).bold()
            Text(entry.data.subtitle).font(.caption)
          }
        }
      }
      .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
      .containerBackground(.fill.tertiary, for: .widget)
    }
    .configurationDisplayName(OneWidgetContract.displayName)
    .description(OneWidgetContract.description)
    .supportedFamilies(OneWidgetContract.families)
  }
}

struct OneLiveActivity: Widget {
  var body: some WidgetConfiguration {
    ActivityConfiguration(for: OneWidgetContract.Attributes.self) { context in
      Group {
        if let layout = oneDecode(context.state.layout, as: OneActivityView.self) {
          OneWidgetRendered(node: layout.lockScreen)
        } else {
          HStack {
            VStack(alignment: .leading) {
              Text(context.attributes.title).font(.headline)
              Text(context.state.status)
            }
            Spacer()
            Text(context.state.value).bold()
          }
        }
      }
      .padding()
      .activityBackgroundTint(.blue.opacity(0.2))
      .widgetURL(context.attributes.url.flatMap(URL.init(string:)))
    } dynamicIsland: { context in
      DynamicIsland {
        DynamicIslandExpandedRegion(.leading) {
          if let layout = oneDecode(context.state.layout, as: OneActivityView.self),
             let leading = layout.expandedLeading {
            OneWidgetRendered(node: leading)
          } else {
            Text(context.attributes.title)
          }
        }
        DynamicIslandExpandedRegion(.trailing) {
          if let layout = oneDecode(context.state.layout, as: OneActivityView.self),
             let trailing = layout.expandedTrailing {
            OneWidgetRendered(node: trailing)
          } else {
            Text(context.state.value)
          }
        }
        DynamicIslandExpandedRegion(.bottom) {
          if let layout = oneDecode(context.state.layout, as: OneActivityView.self) {
            OneWidgetRendered(node: layout.expandedBottom ?? layout.lockScreen)
          } else {
            Text(context.state.status)
          }
        }
      } compactLeading: {
        if let layout = oneDecode(context.state.layout, as: OneActivityView.self),
           let leading = layout.compactLeading {
          OneWidgetRendered(node: leading)
        } else {
          Text(context.attributes.title)
        }
      } compactTrailing: {
        if let layout = oneDecode(context.state.layout, as: OneActivityView.self),
           let trailing = layout.compactTrailing {
          OneWidgetRendered(node: trailing)
        } else {
          Text(context.state.value)
        }
      } minimal: {
        if let layout = oneDecode(context.state.layout, as: OneActivityView.self),
           let minimal = layout.minimal {
          OneWidgetRendered(node: minimal)
        } else {
          Text(context.state.value)
        }
      }
      .widgetURL(context.attributes.url.flatMap(URL.init(string:)))
    }
  }
}

@main
struct OneWidgetsBundle: WidgetBundle {
  var body: some Widget {
    #if ONE_TIMELINE_WIDGET
    OneWidget()
    #endif
    OneLiveActivity()
  }
}
