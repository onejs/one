// adapted from ../shared/src/string-compare.ts embedded in the published sourcemap
function stringCompare(a: string, b: string): number {
	if (a === b) return 0;
	if (a < b) return -1;
	return 1;
}
export { stringCompare };
