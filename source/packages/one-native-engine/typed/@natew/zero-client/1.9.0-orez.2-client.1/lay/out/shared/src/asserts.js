// adapted from ../shared/src/asserts.ts embedded in the published sourcemap
function assert(b: unknown, msg: string | (() => string)): asserts b {
	if (!b) throw new Error(typeof msg === "string" ? msg : msg());
}
function assertString(v: unknown): asserts v is string {
	assertType(v, "string");
}
function assertNumber(v: unknown): asserts v is number {
	assertType(v, "number");
}
function assertBoolean(v: unknown): asserts v is boolean {
	assertType(v, "boolean");
}
function assertType(v: unknown, t: string) {
	if (typeof v !== t) throwInvalidType(v, t);
}
function assertObject(v: unknown): asserts v is Record<string, unknown> {
	if (v === null) throwInvalidType(v, "object");
	assertType(v, "object");
}
function assertArray(v: unknown): asserts v is unknown[] {
	if (!Array.isArray(v)) throwInvalidType(v, "array");
}
function invalidType(v: unknown, t: string): string {
	let s = "Invalid type: ";
	if (v === null || v === void 0) s += v;
	else s += `${typeof v} \`${v}\``;
	return s + `, expected ${t}`;
}
function throwInvalidType(v: unknown, t: string): never {
	throw new Error(invalidType(v, t));
}
function assertNotNull<T>(v: T | null): asserts v is T {
	if (v === null) throw new Error("Expected non-null value");
}
function assertNotUndefined<T>(v: T | undefined, msg = "Expected non undefined value"): asserts v is T {
	if (v === void 0) throw new Error(msg);
}
function unreachable(): never;
function unreachable(v: never): never;
function unreachable(_?: never): never {
	throw new Error("Unreachable");
}
export { assert, assertArray, assertBoolean, assertNotNull, assertNotUndefined, assertNumber, assertObject, assertString, throwInvalidType, unreachable };
