// adapted from ../shared/src/sentinels.ts embedded in the published sourcemap
function emptyFunction() {}
var emptyObject = Object.freeze({});
var emptyArray = Object.freeze([]);
function identity<T>(x: T): T {
	return x;
}
export { emptyArray, emptyFunction, emptyObject, identity };
