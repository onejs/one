export type DigestAlgorithm = 'MD5' | 'SHA-1' | 'SHA-256' | 'SHA-384' | 'SHA-512';
export type DigestEncoding = 'hex' | 'base64';
export interface DigestStringOptions {
    encoding?: DigestEncoding;
}
export type BinaryInput = string | Uint8Array | ArrayBuffer;
export type AESKeySize = 128 | 192 | 256;
export type GCMNonceParam = {
    length?: number;
} | {
    bytes: BinaryInput;
};
export interface AESEncryptOptions {
    additionalData?: BinaryInput;
    nonce?: GCMNonceParam;
    tagLength?: number;
}
export interface AESDecryptOptions {
    additionalData?: BinaryInput;
    output?: 'base64' | 'bytes';
}
export interface AESSealedDataConfig {
    ivLength?: number;
    tagLength?: number;
}
export type CryptoInput = Uint8Array | ArrayBuffer;
type CryptoOutput = Promise<Uint8Array<ArrayBuffer>>;
interface ChaCha20Poly1305 {
    seal(key: CryptoInput, nonce: CryptoInput, plaintext: CryptoInput, additionalData?: CryptoInput): CryptoOutput;
    open(key: CryptoInput, nonce: CryptoInput, ciphertext: CryptoInput, additionalData?: CryptoInput): CryptoOutput;
}
export interface CryptoPrimitives {
    hmac(key: CryptoInput, data: CryptoInput): CryptoOutput;
    hkdf(key: CryptoInput, salt: CryptoInput | undefined, info: CryptoInput | undefined, length: number): CryptoOutput;
    readonly x25519: {
        getPublicKey(privateKey: CryptoInput): CryptoOutput;
        getSharedSecret(privateKey: CryptoInput, publicKey: CryptoInput): CryptoOutput;
    };
    readonly ed25519: {
        getPublicKey(privateKey: CryptoInput): CryptoOutput;
        sign(message: CryptoInput, privateKey: CryptoInput): CryptoOutput;
        verify(signature: CryptoInput, message: CryptoInput, publicKey: CryptoInput): Promise<boolean>;
    };
    readonly chacha20Poly1305: ChaCha20Poly1305;
    readonly xchacha20Poly1305: ChaCha20Poly1305;
}
export interface Crypto extends CryptoPrimitives {
    digest(algorithm: DigestAlgorithm, data: ArrayBuffer | ArrayBufferView<ArrayBuffer>): Promise<ArrayBuffer>;
    digestString(algorithm: DigestAlgorithm, data: string, options?: DigestStringOptions): Promise<string>;
    aesEncrypt(plaintext: BinaryInput, key: import("./aes.js").AESEncryptionKey, options?: AESEncryptOptions): Promise<import("./aes.js").AESSealedData>;
    aesDecrypt(sealedData: import("./aes.js").AESSealedData, key: import("./aes.js").AESEncryptionKey, options: AESDecryptOptions & {
        output: 'base64';
    }): Promise<string>;
    aesDecrypt(sealedData: import("./aes.js").AESSealedData, key: import("./aes.js").AESEncryptionKey, options?: AESDecryptOptions): Promise<Uint8Array<ArrayBuffer>>;
}
export type CryptoApi = Crypto;
export {};
