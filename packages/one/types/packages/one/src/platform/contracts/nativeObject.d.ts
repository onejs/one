export interface NativeObject {
    readonly __type?: string;
    readonly name: string;
    toString(): string;
    equals(other: NativeObject): boolean;
    dispose(): void;
}
