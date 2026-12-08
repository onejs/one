import Foundation
import NitroModules

final class HybridOneShareTarget: HybridOneShareTargetSpec {
  func getDrafts(appGroup: String) throws -> Promise<[NativeShareTargetDraft]> {
    Promise.async {
      do {
        let store = try OneShareTargetDraftStore(appGroupIdentifier: appGroup)
        return try await store.allDrafts().map(Self.draft)
      } catch {
        throw oneNativeError("E_SHARE_TARGET_READ", error.localizedDescription)
      }
    }
  }

  func discardDraft(appGroup: String, submissionId: String) throws -> Promise<Void> {
    Promise.async {
      do {
        let store = try OneShareTargetDraftStore(appGroupIdentifier: appGroup)
        try await store.discard(submissionId: submissionId)
      } catch {
        throw oneNativeError("E_SHARE_TARGET_DISCARD", error.localizedDescription)
      }
    }
  }

  private static func draft(_ draft: OneShareTargetDraft) -> NativeShareTargetDraft {
    .init(
      id: draft.id,
      destinationId: draft.destinationId,
      text: draft.text,
      createdAt: draft.createdAt.timeIntervalSince1970 * 1000,
      pendingDelivery: draft.pendingDelivery,
      items: draft.items.map(Self.item)
    )
  }

  private static func item(_ item: OneSharedItem) -> NativeShareTargetItem {
    switch item {
    case .text(let text):
      return .init(text: text, url: nil, file: nil)
    case .url(let url):
      return .init(text: nil, url: url.absoluteString, file: nil)
    case .file(let file):
      return .init(text: nil, url: nil, file: .init(
        url: file.url.absoluteString, name: file.name, mimeType: file.mimeType,
        byteCount: Double(file.byteCount)
      ))
    }
  }
}
