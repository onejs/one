import ArgumentParser
import FBControlCore
import FBSimulatorControl
import Foundation

struct OneTestInput: AsyncParsableCommand {
    static let configuration = CommandConfiguration(
        commandName: "one-test-input",
        shouldDisplay: false
    )

    @Option(name: .customLong("udid"))
    var simulatorUDID: String

    private struct Contact: Decodable {
        enum Phase: String, Decodable { case down, move, up, cancel }
        let phase: Phase
        let x: Double
        let y: Double
        let atMs: Double
    }

    private struct Reply: Encodable {
        var ready: Bool? = nil
        var ok: Bool? = nil
        var error: String? = nil
    }

    @MainActor
    func run() async throws {
        let logger = AxeLogger()
        try await setup(logger: logger)
        try await performGlobalSetup(logger: logger)
        let boot = try HIDBroker.currentBootIdentity(simulatorUDID: simulatorUDID)
        let session = try await HIDInteractor.makeSession(for: simulatorUDID, logger: logger)
        try reply(Reply(ready: true))

        var pendingRelease = false
        while let line = readLine() {
            do {
                let contacts = try JSONDecoder().decode([Contact].self, from: Data(line.utf8))
                let events = try eventSequence(contacts, pendingRelease: pendingRelease)
                guard try HIDBroker.currentBootIdentity(simulatorUDID: simulatorUDID) == boot else {
                    throw ValidationError("The test simulator restarted.")
                }
                // ios 27 can acknowledge a legacy indigo touch without delivering it, and a second
                // connection competes with the broker's, so the broker plays the whole timed path
                var timed: [FBSimulatorHIDEvent] = []
                var last = 0.0
                for (contact, event) in zip(contacts, events) {
                    if contact.atMs > last { timed.append(.delay((contact.atMs - last) / 1000)) }
                    timed.append(event)
                    last = contact.atMs
                }
                try await HIDInteractor.performHIDEvent(.composite(timed), in: session, logger: logger)
                pendingRelease = contacts.last?.phase == .cancel
                try reply(Reply(ok: true))
            } catch {
                try reply(Reply(error: error.localizedDescription))
                return
            }
        }
    }

    private func eventSequence(_ contacts: [Contact], pendingRelease: Bool) throws -> [FBSimulatorHIDEvent] {
        guard contacts.first?.atMs == 0 else {
            throw ValidationError("A touch sequence must start at zero.")
        }
        if pendingRelease {
            guard contacts.count == 1, contacts.first?.phase == .up else {
                throw ValidationError("The cancelled contact must be released first.")
            }
        } else if contacts.first?.phase != .down ||
            (contacts.last?.phase != .up && contacts.last?.phase != .cancel) {
            throw ValidationError("A touch sequence must start with down and end with up or cancel.")
        }
        var lastTime = 0.0
        var down = pendingRelease
        return try contacts.enumerated().map { index, contact in
            guard contact.atMs.isFinite, contact.atMs >= lastTime,
                contact.x.isFinite, contact.x >= 0, contact.y.isFinite, contact.y >= 0 else {
                throw ValidationError("Invalid touch time or coordinates.")
            }
            lastTime = contact.atMs
            if (contact.phase == .down) == down || (!down && contact.phase == .move) {
                throw ValidationError("Invalid touch phase.")
            }
            if contact.phase == .cancel && index != contacts.count - 1 {
                throw ValidationError("A cancellation must end its touch sequence.")
            }
            down = contact.phase != .up
            // a second down at a new position is a move
            return .touch(direction: down ? .down : .up, x: contact.x, y: contact.y)
        }
    }

    private func reply(_ reply: Reply) throws {
        try FileHandle.standardOutput.write(contentsOf: JSONEncoder().encode(reply) + Data([0x0a]))
    }
}
