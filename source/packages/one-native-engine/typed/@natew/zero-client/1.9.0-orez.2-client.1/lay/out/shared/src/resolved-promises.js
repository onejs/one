// adapted from ../shared/src/resolved-promises.ts embedded in the published sourcemap
var promiseTrue = Promise.resolve<true>(true);
var promiseFalse = Promise.resolve<false>(false);
Promise.resolve(void 0);
var promiseVoid = Promise.resolve();
new Promise<never>(() => {});
export { promiseFalse, promiseTrue, promiseVoid };
