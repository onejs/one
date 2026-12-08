// adapted from ../zql/src/query/escape-like.ts embedded in the published sourcemap
function escapeLike(val: string) {
	return val.replace(/[%_]/g, "\\$&");
}
export { escapeLike };
