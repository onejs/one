// adapted from ../shared/src/must.ts embedded in the published sourcemap
function must<T>(v: T | undefined | null, msg?: string): T {
	if (v == null) throw new Error(msg ?? `Unexpected ${v} value`);
	return v;
}
export { must };
