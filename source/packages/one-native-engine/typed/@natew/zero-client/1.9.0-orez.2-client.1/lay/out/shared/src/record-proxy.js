// adapted from ../shared/src/record-proxy.ts embedded in the published sourcemap
var missing = Symbol();
/**
* A proxy handler that lazily transforms and caches record values.
*
* When a property is accessed, the handler transforms the source value using
* the provided `toValue` function and caches the result. Subsequent accesses
* return the cached value without re-transforming.
*
* @template Source - The type of values in the source record
* @template Dest - The type of transformed values
*/
var RecordProxyHandler = class<Source, Dest> implements ProxyHandler<Record<string, Source>> {
	readonly #toValue: (source: Source, prop: string) => Dest;
	readonly #onMissing: ((prop: string) => void) | undefined;
	readonly #cache: Map<string, Dest> = /* @__PURE__ */ new Map();
	/**
	* @param toValue - Function to transform source values to destination values
	* @param onMissing - Optional function called when accessing a non-existent
	*   property. Can throw an error if desired.
	*/
	constructor(toValue: (source: Source, prop: string) => Dest, onMissing?: (prop: string) => void) {
		this.#toValue = toValue;
		this.#onMissing = onMissing;
	}
	#getOwnValue(target: Record<string, Source>, prop: string) {
		const v = this.#cache.get(prop);
		if (v !== void 0) return v;
		if (Object.hasOwn(target, prop)) {
			const value = this.#toValue(target[prop], prop);
			this.#cache.set(prop, value);
			return value;
		}
		return missing;
	}
	get(target: Record<string, Source>, prop: string | symbol) {
		if (typeof prop !== "string") return;
		const ownValue = this.#getOwnValue(target, prop);
		if (ownValue !== missing) return ownValue;
		this.#onMissing?.(prop);
		return target[prop];
	}
	getOwnPropertyDescriptor(target: Record<string, Source>, p: string | symbol): PropertyDescriptor | undefined {
		if (typeof p !== "string") return;
		const value = this.#getOwnValue(target, p);
		if (value === missing) return;
		return {
			...Reflect.getOwnPropertyDescriptor(target, p),
			value
		};
	}
};
/**
* Creates a proxy that lazily transforms and caches record values.
*
* @template Source - The type of values in the source record
* @template Dest - The type of transformed values
* @param target - The source record to proxy
* @param toValue - Function to transform source values to destination values
* @param onMissing - Optional function called when accessing a non-existent
*   property. Can throw an error if desired.
* @returns A proxy that presents transformed values
*/
function recordProxy<Source, Dest>(
	target: Record<string, Source>,
	toValue: (source: Source, prop: string) => Dest,
	onMissing?: (prop: string) => void,
): Record<string, Source | Dest> {
	return new Proxy(target, new RecordProxyHandler(toValue, onMissing));
}
export { recordProxy };
