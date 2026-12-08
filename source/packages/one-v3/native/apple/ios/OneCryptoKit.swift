import CryptoKit
import Foundation

@objc(OneCryptoKit)
final class OneCryptoKit: NSObject {
  @objc(perform:inputs:outputLength:error:)
  static func perform(_ operation: String, inputs: [Data], outputLength: Int) throws -> Data {
    switch operation {
    case "hmac" where inputs.count == 2:
      let key = inputs[0].isEmpty ? Data([0]) : inputs[0]
      return Data(HMAC<SHA256>.authenticationCode(for: inputs[1], using: SymmetricKey(data: key)))
    case "hkdf" where inputs.count == 3 && (1...8160).contains(outputLength):
      let key = HKDF<SHA256>.deriveKey(
        inputKeyMaterial: SymmetricKey(data: inputs[0]),
        salt: inputs[1], info: inputs[2], outputByteCount: outputLength
      )
      return key.withUnsafeBytes { Data($0) }
    case "x25519PublicKey" where inputs.count == 1:
      return try Curve25519.KeyAgreement.PrivateKey(rawRepresentation: inputs[0]).publicKey.rawRepresentation
    case "x25519SharedSecret" where inputs.count == 2:
      let privateKey = try Curve25519.KeyAgreement.PrivateKey(rawRepresentation: inputs[0])
      let publicKey = try Curve25519.KeyAgreement.PublicKey(rawRepresentation: inputs[1])
      let secret = try privateKey.sharedSecretFromKeyAgreement(with: publicKey)
      return try secret.withUnsafeBytes {
        // older CryptoKit versions can return zero for a low-order peer key.
        guard $0.reduce(0, |) != 0 else { throw CryptoKitError.authenticationFailure }
        return Data($0)
      }
    case "ed25519PublicKey" where inputs.count == 1:
      return try Curve25519.Signing.PrivateKey(rawRepresentation: inputs[0]).publicKey.rawRepresentation
    case "ed25519Sign" where inputs.count == 2:
      return try Curve25519.Signing.PrivateKey(rawRepresentation: inputs[0]).signature(for: inputs[1])
    case "ed25519Verify" where inputs.count == 3:
      let key = try Curve25519.Signing.PublicKey(rawRepresentation: inputs[0])
      return Data([key.isValidSignature(inputs[2], for: inputs[1]) ? 1 : 0])
    case "chachaSeal" where inputs.count == 4, "chachaOpen" where inputs.count == 4:
      return try chacha(sealing: operation == "chachaSeal", inputs: inputs)
    default:
      throw CryptoKitError.incorrectParameterSize
    }
  }

  private static func chacha(sealing: Bool, inputs: [Data]) throws -> Data {
    let rawKey = inputs[0]
    let rawNonce = inputs[1]
    let message = inputs[2]
    let aad = inputs[3]
    guard rawKey.count == 32 else { throw CryptoKitError.incorrectKeySize }
    let key: SymmetricKey
    let nonce: ChaChaPoly.Nonce
    if rawNonce.count == 24 {
      key = SymmetricKey(data: hChaCha20(key: rawKey, noncePrefix: rawNonce.prefix(16)))
      nonce = try ChaChaPoly.Nonce(data: Data(repeating: 0, count: 4) + rawNonce.suffix(8))
    } else {
      key = SymmetricKey(data: rawKey)
      nonce = try ChaChaPoly.Nonce(data: rawNonce)
    }
    if sealing {
      let box = try ChaChaPoly.seal(message, using: key, nonce: nonce, authenticating: aad)
      return box.ciphertext + box.tag
    }
    guard message.count >= 16 else { throw CryptoKitError.authenticationFailure }
    let box = try ChaChaPoly.SealedBox(
      nonce: nonce, ciphertext: message.dropLast(16), tag: message.suffix(16)
    )
    return try ChaChaPoly.open(box, using: key, authenticating: aad)
  }

  // draft-irtf-cfrg-xchacha-03 §2.2 uses the outer words before feed-forward.
  private static func hChaCha20(key: Data, noncePrefix: Data) -> Data {
    var state: [UInt32] = [0x61707865, 0x3320646e, 0x79622d32, 0x6b206574]
    for bytes in [key, noncePrefix] {
      bytes.withUnsafeBytes { (raw: UnsafeRawBufferPointer) in
        for offset in stride(from: 0, to: raw.count, by: 4) {
          state.append(UInt32(littleEndian: raw.loadUnaligned(fromByteOffset: offset, as: UInt32.self)))
        }
      }
    }
    func rotate(_ value: UInt32, _ shift: Int) -> UInt32 {
      (value << shift) | (value >> (32 - shift))
    }
    func quarterRound(_ a: Int, _ b: Int, _ c: Int, _ d: Int) {
      state[a] = state[a] &+ state[b]
      state[d] = rotate(state[d] ^ state[a], 16)
      state[c] = state[c] &+ state[d]
      state[b] = rotate(state[b] ^ state[c], 12)
      state[a] = state[a] &+ state[b]
      state[d] = rotate(state[d] ^ state[a], 8)
      state[c] = state[c] &+ state[d]
      state[b] = rotate(state[b] ^ state[c], 7)
    }
    for _ in 0..<10 {
      quarterRound(0, 4, 8, 12)
      quarterRound(1, 5, 9, 13)
      quarterRound(2, 6, 10, 14)
      quarterRound(3, 7, 11, 15)
      quarterRound(0, 5, 10, 15)
      quarterRound(1, 6, 11, 12)
      quarterRound(2, 7, 8, 13)
      quarterRound(3, 4, 9, 14)
    }
    let subkey = (state.prefix(4) + state.suffix(4)).map(\.littleEndian)
    return subkey.withUnsafeBytes { Data($0) }
  }
}
