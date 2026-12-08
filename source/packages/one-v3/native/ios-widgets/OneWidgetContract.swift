import Foundation
import ActivityKit
import WidgetKit

enum OneWidgetContract {
  static let appGroup = OneWidgetConfiguration.appGroup
  static let kind = OneWidgetConfiguration.kind
  static let displayName = OneWidgetConfiguration.displayName
  static let description = OneWidgetConfiguration.description
  static let families = OneWidgetConfiguration.families
  static let dataKey = "one.widget.data"
  static let actionKeyPrefix = "one.widget.action."

  struct Data: Codable {
    let title: String
    let value: String
    let subtitle: String
    let layout: String?
  }

  struct Action: Codable {
    let id: String
    let action: String
    let value: String?
    let timestampMs: Double
  }

  enum JSONValue: Codable, Hashable {
    case string(String)
    case number(Double)
    case bool(Bool)
    case array([JSONValue])
    case object([String: JSONValue])
    case null

    init(from decoder: Decoder) throws {
      let single = try decoder.singleValueContainer()
      if single.decodeNil() {
        self = .null
      } else if let value = try? single.decode(Bool.self) {
        self = .bool(value)
      } else if let value = try? single.decode(Double.self) {
        self = .number(value)
      } else if let value = try? single.decode(String.self) {
        self = .string(value)
      } else if let value = try? single.decode([JSONValue].self) {
        self = .array(value)
      } else {
        self = .object(try single.decode([String: JSONValue].self))
      }
    }

    func encode(to encoder: Encoder) throws {
      var single = encoder.singleValueContainer()
      switch self {
      case .string(let value): try single.encode(value)
      case .number(let value): try single.encode(value)
      case .bool(let value): try single.encode(value)
      case .array(let value): try single.encode(value)
      case .object(let value): try single.encode(value)
      case .null: try single.encodeNil()
      }
    }
  }

  struct Attributes: ActivityAttributes {
    struct ContentState: Codable, Hashable {
      let status: String
      let value: String
      let layout: String?

      init(status: String, value: String, layout: String?) {
        self.status = status
        self.value = value
        self.layout = layout
      }

      enum CodingKeys: String, CodingKey {
        case status, value, layout
      }

      // local bridge passes layout as a JSON string while APNs content-state sends an inline object
      init(from decoder: Decoder) throws {
        let container = try decoder.container(keyedBy: CodingKeys.self)
        status = try container.decode(String.self, forKey: .status)
        value = try container.decode(String.self, forKey: .value)
        if let raw = try? container.decodeIfPresent(String.self, forKey: .layout) {
          layout = raw
        } else if let object = try? container.decodeIfPresent(JSONValue.self, forKey: .layout),
                  object != .null,
                  let data = try? JSONEncoder().encode(object),
                  let text = String(data: data, encoding: .utf8) {
          layout = text
        } else {
          layout = nil
        }
      }
    }
    let title: String
    let url: String?

    init(title: String, url: String? = nil) {
      self.title = title
      self.url = url
    }
  }
}
